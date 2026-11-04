# SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
# SPDX-License-Identifier: Apache-2.0

set(_application aja_video_capture.py)
configure_file("${_application}" "${CMAKE_CURRENT_BINARY_DIR}/${_application}" COPYONLY)

add_custom_target(aja_video_capture_python
    DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/${_application}"
    SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/${_application}")

install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/${_application}"
    DESTINATION "${CMAKE_INSTALL_BINDIR}"
    COMPONENT holoscan-aja-python
    EXCLUDE_FROM_ALL)
