# SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
# SPDX-License-Identifier: Apache-2.0

# This file is entered via add_holohub_package(holoscan-aja ...) in
# pkg/CMakeLists.txt, which only fires when PKG_holoscan_aja is ON.
include(holohub_configure_deb)

holohub_configure_deb(
    NAME        "holoscan-aja"
    DESCRIPTION "${PROJECT_DESCRIPTION}"
    VERSION     "${PROJECT_VERSION}"
    VENDOR      "NVIDIA"
    CONTACT     "Holoscan Team"
    # "holoscan" is the Debian alias of holoscan-cuda-13 on SDK 5.0 platforms.
    DEPENDS     "holoscan (>= 5.0.0)"
    EXPORT_NAME "holoscan_aja_targets")
