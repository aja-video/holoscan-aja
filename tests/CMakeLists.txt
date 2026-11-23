# SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
# SPDX-License-Identifier: Apache-2.0

add_subdirectory(cpp)

add_test(
    NAME AJAVideoCaptureCMake.SingleAppConfigure
    COMMAND ${CMAKE_COMMAND}
        -DSOURCE_DIR=${PROJECT_SOURCE_DIR}
        -DBINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}/single-app-probe
        -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
        -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
        -DHOLOSCAN_DIR=${HOLOSCAN_AJA_HOLOSCAN_DIR}
        -DTL_EXPECTED_DIR=${HOLOSCAN_AJA_TL_EXPECTED_DIR}
        -DAJANTV2_SOURCE_DIR=${CMAKE_BINARY_DIR}/_deps/ajantv2-src
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/test_single_app_configure.cmake)
set_tests_properties(AJAVideoCaptureCMake.SingleAppConfigure
    PROPERTIES LABELS "cmake;unit")

if(NOT Python_Interpreter_FOUND)
    find_package(Python 3.12 QUIET COMPONENTS Interpreter)
endif()
if(Python_Interpreter_FOUND)
    add_subdirectory(python)
endif()
