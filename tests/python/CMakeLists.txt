# SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
# SPDX-License-Identifier: Apache-2.0

set(_application
    "${PROJECT_SOURCE_DIR}/applications/aja_video_capture/python/aja_video_capture.py")

add_test(NAME python.aja_video_capture.syntax
    COMMAND "${CMAKE_COMMAND}" -E env
        "PYTHONPYCACHEPREFIX=${CMAKE_CURRENT_BINARY_DIR}/pycache"
        "${Python_EXECUTABLE}" -m py_compile "${_application}")
set_tests_properties(python.aja_video_capture.syntax PROPERTIES
    LABELS "python;unit")

add_test(NAME python.aja_video_capture.help
    COMMAND "${Python_EXECUTABLE}" "${_application}" --help)
set_tests_properties(python.aja_video_capture.help PROPERTIES
    PASS_REGULAR_EXPRESSION "--frames"
    LABELS "python;unit")

add_test(NAME python.aja_video_capture.help_must_be_alone
    COMMAND "${Python_EXECUTABLE}" "${_application}" --help --rdma)
set_tests_properties(python.aja_video_capture.help_must_be_alone PROPERTIES
    WILL_FAIL TRUE
    LABELS "python;unit")

if(HOLOSCAN_AJA_PYTHON_ENABLED)
    set(_python_build_var AJA_PYTHON_BUILD_DIR)
    add_test(NAME python.aja
        COMMAND "${Python_EXECUTABLE}" -m pytest -q "${CMAKE_CURRENT_SOURCE_DIR}")
    set_tests_properties(python.aja PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PYTHONPATH=path_list_prepend:${${_python_build_var}}"
        ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1"
        LABELS "python;unit")
endif()
