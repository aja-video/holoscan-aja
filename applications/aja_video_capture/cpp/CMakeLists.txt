# SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
# SPDX-License-Identifier: Apache-2.0

# The parser is header-only and deliberately independent of Visualization so its unit tests remain
# buildable in Core-only HSDK installations.
add_library(aja_video_capture_arguments INTERFACE)
target_include_directories(aja_video_capture_arguments INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/operators)
target_link_libraries(aja_video_capture_arguments INTERFACE holoscan::aja_source)

if(NOT TARGET holoscan::aja_source)
    message(FATAL_ERROR
        "aja_video_capture dependency ordering error: holoscan::aja_source was not added")
endif()

# Visualization is an independently installed HSDK 5 component. Its config file ships beside
# holoscan-config.cmake under lib/cmake/holoscan/, so the lookup has to start from holoscan_DIR.
# A default search only checks lib/cmake/holoscan-visualization/ and misses that layout.
# A Core-only developer install must still configure and build the parser tests.
find_package(holoscan-visualization 5 QUIET CONFIG HINTS "${holoscan_DIR}")
# A failed optional component lookup must not poison the Core dependency cache used by subsequent
# automatic CMake regeneration in a Core-only build tree.
if(HOLOSCAN_AJA_TL_EXPECTED_DIR)
    set(tl-expected_DIR "${HOLOSCAN_AJA_TL_EXPECTED_DIR}" CACHE PATH "" FORCE)
endif()
if(NOT TARGET holoscan::visualization::op_holoviz)
    if(NOT BUILD_ALL)
        message(FATAL_ERROR
            "APP_aja_video_capture=ON requires the HSDK 5 visualization component "
            "(holoscan::visualization::op_holoviz)")
    endif()
    message(STATUS
        "Skipping aja_video_capture executable: HSDK visualization component is unavailable")
    return()
endif()

add_executable(aja_video_capture aja_video_capture.cpp)
target_link_libraries(aja_video_capture PRIVATE
    aja_video_capture_arguments
    holoscan::aja
    holoscan::core
    holoscan::visualization::op_holoviz)
