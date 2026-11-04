# SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
# SPDX-License-Identifier: Apache-2.0

find_package(GTest 1.14 CONFIG QUIET)
if(NOT GTest_FOUND)
    include(FetchContent)
    FetchContent_Declare(googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.17.0
        GIT_SHALLOW TRUE)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
endif()

add_executable(test_operators test_operators.cpp)
add_executable(test_aja_configuration test_aja_configuration.cpp)
add_executable(test_aja_video_capture_arguments test_aja_video_capture_arguments.cpp)
add_executable(test_aja_video_capture_frame_limit test_aja_video_capture_frame_limit.cpp)

target_link_libraries(test_operators PRIVATE
    holoscan::aja_source
    holoscan::core
    GTest::gtest_main)
target_link_libraries(test_aja_configuration PRIVATE
    holoscan::aja_source
    GTest::gtest_main)
target_link_libraries(test_aja_video_capture_arguments PRIVATE
    holoscan::aja_source
    GTest::gtest_main)
target_link_libraries(test_aja_video_capture_frame_limit PRIVATE
    holoscan::core
    GTest::gtest_main)

target_include_directories(test_operators PRIVATE
    ${PROJECT_SOURCE_DIR}/operators)
target_include_directories(test_aja_configuration PRIVATE
    ${PROJECT_SOURCE_DIR}/operators)
target_include_directories(test_aja_video_capture_arguments PRIVATE
    ${PROJECT_SOURCE_DIR}/applications/aja_video_capture/cpp
    ${PROJECT_SOURCE_DIR}/operators)
target_include_directories(test_aja_video_capture_frame_limit PRIVATE
    ${PROJECT_SOURCE_DIR}/applications/aja_video_capture/cpp)

include(GoogleTest)
gtest_discover_tests(test_operators PROPERTIES LABELS "unit")
gtest_discover_tests(test_aja_configuration PROPERTIES LABELS "unit")
gtest_discover_tests(test_aja_video_capture_arguments
    TEST_PREFIX "AJAVideoCaptureArguments."
    PROPERTIES LABELS "unit")
gtest_discover_tests(test_aja_video_capture_frame_limit
    TEST_PREFIX "AJAVideoCaptureFrameLimit."
    PROPERTIES LABELS "unit")
