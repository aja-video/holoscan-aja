# SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
# SPDX-License-Identifier: Apache-2.0

file(REMOVE_RECURSE "${BINARY_DIR}")

execute_process(
    COMMAND "${CMAKE_COMMAND}"
        -S "${SOURCE_DIR}"
        -B "${BINARY_DIR}"
        -DBUILD_ALL=OFF
        -DAPP_aja_video_capture=ON
        -DAJA_BUILD_TESTING=OFF
        -DHOLOSCAN_AJA_BUILD_PYTHON=OFF
        "-Dholoscan_DIR=${HOLOSCAN_DIR}"
        "-Dtl-expected_DIR=${TL_EXPECTED_DIR}"
        "-DFETCHCONTENT_SOURCE_DIR_AJANTV2=${AJANTV2_SOURCE_DIR}"
        "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}"
        "-DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
    RESULT_VARIABLE configure_result
    OUTPUT_VARIABLE configure_stdout
    ERROR_VARIABLE configure_stderr)

set(configure_output "${configure_stdout}\n${configure_stderr}")
file(READ "${BINARY_DIR}/CMakeCache.txt" configure_cache)
if(NOT configure_cache MATCHES "OP_aja_source:BOOL=ON")
    message(FATAL_ERROR
        "single-app configure did not enable aja_source before application generation\n"
        "${configure_output}")
endif()
if(configure_output MATCHES "dependency ordering error")
    message(FATAL_ERROR "single-app configure reached the application before aja_source")
endif()

if(configure_result EQUAL 0)
    execute_process(
        COMMAND "${CMAKE_COMMAND}" --build "${BINARY_DIR}" --target help
        RESULT_VARIABLE help_result
        OUTPUT_VARIABLE target_help
        ERROR_VARIABLE target_help_error)
    if(NOT help_result EQUAL 0 OR NOT target_help MATCHES "aja_video_capture")
        message(FATAL_ERROR
            "visualization was available but aja_video_capture target was not generated\n"
            "${target_help}\n${target_help_error}")
    endif()
elseif(NOT configure_output MATCHES
       "APP_aja_video_capture=ON requires the HSDK 5 visualization component")
    message(FATAL_ERROR
        "single-app configure failed for an unexpected reason\n${configure_output}")
endif()
