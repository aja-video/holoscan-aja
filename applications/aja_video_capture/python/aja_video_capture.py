# SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
# SPDX-License-Identifier: Apache-2.0

"""Capture video from an AJA device and display it with Holoviz."""

import argparse
import sys
from dataclasses import dataclass

CHANNELS = tuple(f"NTV2_CHANNEL{index}" for index in range(1, 9))


@dataclass(frozen=True)
class Arguments:
    """Validated command-line arguments."""

    device: str
    channel: str
    width: int
    height: int
    framerate: int
    interlaced: bool
    rdma: bool
    enable_overlay: bool
    overlay_channel: str
    overlay_rdma: bool
    frames: int
    window_width: int
    window_height: int
    cuda_device: int


def _positive(text: str) -> int:
    if not text.isdigit():
        raise argparse.ArgumentTypeError("expected a positive integer")
    value = int(text)
    if value <= 0:
        raise argparse.ArgumentTypeError("expected a positive integer")
    return value


def _nonnegative(text: str) -> int:
    if not text.isdigit():
        raise argparse.ArgumentTypeError("expected a nonnegative integer")
    value = int(text)
    return value


def _device(text: str) -> str:
    if not text:
        raise argparse.ArgumentTypeError("--device requires a nonempty value")
    return text


def _frames(text: str) -> int:
    value = _nonnegative(text)
    if value > 2**64 - 1:
        raise argparse.ArgumentTypeError("--frames requires a nonnegative 64-bit integer")
    return value


def _cuda_device(text: str) -> int:
    value = _nonnegative(text)
    if value > 2**31 - 1:
        raise argparse.ArgumentTypeError("--cuda-device requires a nonnegative device ordinal")
    return value


def parse_arguments(argv: list[str] | None = None) -> Arguments:
    """Parse the same public options and defaults as the C++ application."""
    parser = argparse.ArgumentParser(
        description=__doc__,
        allow_abbrev=False,
        add_help=False,
        epilog=(
            "--frames N requests immediate completion after N captured frames; queued display "
            "frames are not drained, so this does not guarantee that N frames are displayed."
        ),
    )
    parser.add_argument("--help", action="help", help="show this help message and exit")
    parser.add_argument("--device", type=_device, default="0")
    parser.add_argument("--channel", choices=CHANNELS, default="NTV2_CHANNEL1")
    parser.add_argument("--width", type=_positive, default=1920)
    parser.add_argument("--height", type=_positive, default=1080)
    parser.add_argument("--framerate", type=_positive, default=60)
    parser.add_argument("--interlaced", action="store_true")
    parser.add_argument("--rdma", action="store_true")
    parser.add_argument("--enable-overlay", action="store_true")
    parser.add_argument("--overlay-channel", choices=CHANNELS)
    parser.add_argument("--overlay-rdma", action="store_true")
    parser.add_argument("--frames", type=_frames, default=0)
    parser.add_argument("--window-width", type=_positive, default=1920)
    parser.add_argument("--window-height", type=_positive, default=1080)
    parser.add_argument("--cuda-device", type=_cuda_device, default=0)
    effective_argv = sys.argv[1:] if argv is None else argv
    if "--help" in effective_argv and effective_argv != ["--help"]:
        parser.error("--help must be used by itself")
    parsed = parser.parse_args(effective_argv)

    if (parsed.overlay_channel is not None or parsed.overlay_rdma) and not parsed.enable_overlay:
        parser.error("--overlay-channel and --overlay-rdma require --enable-overlay")
    if parsed.width > 4096:
        parser.error("--width must not exceed 4096")
    if parsed.height > 2160:
        parser.error("--height must not exceed 2160")
    if parsed.framerate > 60:
        parser.error("--framerate must not exceed 60")
    if parsed.overlay_channel is None:
        parsed.overlay_channel = "NTV2_CHANNEL2"
    return Arguments(**vars(parsed))


def _frame_limit_operator(hs):
    """Create the hosted sink used for application-level whole-run completion."""

    class FrameLimitOp(hs.Operator):
        frame = hs.Input("frame", hs.payload.resolve("holoscan.schema.Image"))
        limit = hs.Param(0)

        def start(self):
            self._count = 0

        def setup(self, spec):
            spec.input(self.frame)

        def contract(self):
            return hs.Contract().trigger(hs.OnEach(self.frame))

        def compute(self, context):
            self.frame.selected_sample()
            self._count += 1
            if self._count == self.limit:
                context.request_completion()

    return FrameLimitOp


def build_graph(arguments: Arguments, hs, AJASourceOp, visualization):
    """Build the capture-to-Holoviz graph without an unsupported overlay feedback cycle."""
    graph = hs.Graph("aja_video_capture", default_clock=hs.RealtimeClock)
    source = AJASourceOp(
        graph,
        "aja",
        device=arguments.device,
        channel=arguments.channel,
        width=arguments.width,
        height=arguments.height,
        framerate=arguments.framerate,
        interlaced=arguments.interlaced,
        rdma=arguments.rdma,
        enable_overlay=arguments.enable_overlay,
        overlay_channel=arguments.overlay_channel,
        overlay_rdma=arguments.overlay_rdma,
    )
    visualizer = visualization.HolovizOp(
        graph,
        "holoviz",
        layers=[
            visualization.ImageLayer(
                port_name="video",
                format=visualization.ImageFormat.RGBA8_UNORM,
                max_width=arguments.width,
                max_height=arguments.height,
            )
        ],
        sink=visualization.WindowSink(
            title="AJA Video Capture",
            width=arguments.window_width,
            height=arguments.window_height,
        ),
    )
    graph.add_flow(
        source["video_buffer_output"],
        visualizer["video"],
        queue_policy=hs.QueuePolicy.DROP_OLDEST,
        queue_depth=1,
    )

    if arguments.frames:
        limiter = graph.op(_frame_limit_operator(hs), "frame_limit", limit=arguments.frames)
        graph.add_flow(source["video_buffer_output"], limiter["frame"], queue_depth=1)
    return graph


def compile_options(arguments: Arguments, hs):
    """Apply the C++ application's CUDA output placement when RDMA is enabled."""
    if not arguments.rdma:
        return None
    deployment = hs.execution.DeploymentBinding()
    deployment.bind_tensor_output_device(
        operator_path="aja",
        output_port="video_buffer_output",
        device=hs.execution.DeviceId(arguments.cuda_device),
    )
    return hs.CompileOptions(deployment=deployment)


def main(argv: list[str] | None = None) -> int:
    """Parse, compile, and run the application."""
    arguments = parse_arguments(argv)

    import holoscan_visualization.operators as visualization
    from holoscan_aja.operators import AJASourceOp

    import holoscan as hs

    plan = hs.compile(
        build_graph(arguments, hs, AJASourceOp, visualization), compile_options(arguments, hs)
    )
    if not plan:
        print(plan.summary(), file=sys.stderr)
        return 1
    session = hs.run(plan)
    if session.diagnostics:
        print(session.summary(), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
