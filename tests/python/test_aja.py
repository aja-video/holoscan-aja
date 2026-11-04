# SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
# SPDX-License-Identifier: Apache-2.0

"""Check the AJASourceOp registry proxy and Python capture application."""

import subprocess
import sys
from pathlib import Path

import pytest

REGISTRY_NAME = "holoscan.aja.AJASourceOp"
APPLICATION = (
    Path(__file__).resolve().parents[2]
    / "applications"
    / "aja_video_capture"
    / "python"
    / "aja_video_capture.py"
)


def test_extension_uses_the_stable_abi():
    pytest.importorskip("holoscan")
    import holoscan_aja

    assert holoscan_aja._aja.__file__.endswith(".abi3.so")


def test_operator_is_registered():
    hs = pytest.importorskip("holoscan")
    pytest.importorskip("holoscan_aja")

    assert REGISTRY_NAME in {operator.name for operator in hs.registry.operators()}


def test_proxy_has_legacy_port_names():
    hs = pytest.importorskip("holoscan")
    pytest.importorskip("holoscan_aja")
    from holoscan_aja.operators import AJASourceOp

    graph = hs.Graph("test_proxy")
    handle = AJASourceOp(graph, "aja")
    assert handle.type_name == REGISTRY_NAME
    assert handle["video_buffer_output"] is not None
    assert handle["overlay_buffer_input"] is not None
    assert handle["overlay_buffer_output"] is not None


def test_python_application_help_does_not_require_hardware():
    result = subprocess.run(
        [sys.executable, str(APPLICATION), "--help"],
        capture_output=True,
        text=True,
        timeout=60,
        check=False,
    )
    assert result.returncode == 0, result.stdout + result.stderr
    assert "--frames" in result.stdout
    assert "--enable-overlay" in result.stdout


def test_python_application_help_must_be_used_by_itself():
    result = subprocess.run(
        [sys.executable, str(APPLICATION), "--help", "--rdma"],
        capture_output=True,
        text=True,
        timeout=60,
        check=False,
    )
    assert result.returncode != 0
    assert "--help must be used by itself" in result.stderr


def test_overlay_option_requires_overlay_enablement_before_imports():
    result = subprocess.run(
        [sys.executable, str(APPLICATION), "--overlay-channel", "NTV2_CHANNEL2"],
        capture_output=True,
        text=True,
        timeout=60,
        check=False,
    )
    assert result.returncode != 0
    assert "--overlay-channel and --overlay-rdma require --enable-overlay" in result.stderr


@pytest.mark.parametrize(
    ("option", "value", "message"),
    [
        ("--device", "", "--device requires a nonempty value"),
        ("--frames", str(2**64), "--frames requires a nonnegative 64-bit integer"),
        ("--cuda-device", str(2**31), "--cuda-device requires a nonnegative device ordinal"),
    ],
)
def test_invalid_cpp_compatible_values_fail_before_imports(option, value, message):
    result = subprocess.run(
        [sys.executable, str(APPLICATION), option, value],
        capture_output=True,
        text=True,
        timeout=60,
        check=False,
    )
    assert result.returncode != 0
    assert message in result.stderr
