// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#include <iostream>
#include <ostream>
#include <string_view>
#include <utility>
#include <vector>

#include <holoscan/core/compile.hpp>
#include <holoscan/core/connection_options.hpp>
#include <holoscan/core/execution_plan.hpp>
#include <holoscan/core/graph.hpp>
#include <holoscan/core/run.hpp>
#include <holoscan/time/realtime_clock.hpp>
#include <holoscan/visualization/holoviz_op.hpp>

#include <aja_source/aja_source.hpp>

#include "aja_video_capture_arguments.hpp"
#include "aja_video_capture_frame_limit.hpp"

namespace {

void print_usage(std::ostream& output) {
  output << "usage: aja_video_capture [--device VALUE] [--channel NTV2_CHANNEL1..8]\n"
            "  [--width N] [--height N] [--framerate N] [--interlaced] [--rdma]\n"
            "  [--enable-overlay] [--overlay-channel NTV2_CHANNEL1..8] [--overlay-rdma]\n"
            "  [--frames N] [--window-width N] [--window-height N] [--cuda-device N]\n"
            "  [--help]\n"
            "\n"
            "--frames N requests immediate completion after N captured frames; queued display\n"
            "frames are not drained, so this does not guarantee that N frames are displayed.\n";
}

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::string_view> command_line;
  command_line.reserve(static_cast<std::size_t>(argc > 0 ? argc - 1 : 0));
  for (int index = 1; index < argc; ++index) {
    command_line.emplace_back(argv[index]);
  }
  const auto arguments = holoscan::aja::app::parse_arguments(command_line);
  if (!arguments) {
    std::cerr << "error: " << arguments.error() << '\n';
    print_usage(std::cerr);
    return 1;
  }
  if (arguments->help) {
    print_usage(std::cout);
    return 0;
  }

  holoscan::Graph graph{"aja_video_capture"};
  auto source = graph.op<holoscan::aja::AJASourceOp>("aja");
  source.set_params(arguments->source);

  holoscan::visualization::LayerStack layers;
  layers.add_image_layer(
      "video",
      holoscan::visualization::ImageLayerDesc{
          .format = holoscan::visualization::ImageFormat::kR8G8B8A8Unorm,
          .max_width = arguments->source.width,
          .max_height = arguments->source.height,
          .yuv_model = {},
          .yuv_range = {},
          .view = {}});
  const auto visualizer = graph.op<holoscan::visualization::HolovizOp>(
      "holoviz", std::move(layers),
      holoscan::visualization::WindowSinkDesc{.title = "AJA Video Capture",
                                             .width = arguments->window_width,
                                             .height = arguments->window_height,
                                             .display_name = {}});
  const holoscan::ConnectionOptions latest{.queue_policy = holoscan::QueuePolicy::kDropOldest,
                                           .queue_depth = 1U,
                                           .topic_name = {},
                                           .memory_conversion = {},
                                           .max_inflight_samples = {}};
  graph.add_flow(source->video_buffer_output, visualizer->image_layer_input(0), latest);

  if (arguments->frames != 0U) {
    const auto frame_limit =
        graph.op<holoscan::aja::app::FrameLimitOp<holoscan::schema::ImageT>>(
            "frame_limit", arguments->frames);
    graph.add_flow(source->video_buffer_output, frame_limit->frame,
                   holoscan::ConnectionOptions{.queue_depth = 1U,
                                              .topic_name = {},
                                              .memory_conversion = {},
                                              .max_inflight_samples = {}});
  }

  graph.set_default_clock(graph.add_clock<holoscan::RealtimeClock>("clock"));

  holoscan::CompileOptions options;
  if (arguments->source.rdma) {
    options.deployment.bind_tensor_output_device(
        holoscan::TensorOutputDevicePlacement{.operator_path = "aja",
                                              .output_port = "video_buffer_output",
                                              .device =
                                                  holoscan::DeviceId{arguments->cuda_device}});
  }

  const holoscan::ExecutionPlan plan = holoscan::compile(graph, std::move(options));
  if (!plan.ok()) {
    std::cerr << plan.json() << '\n';
    return 1;
  }
  return holoscan::run(plan);
}
