# SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
# SPDX-License-Identifier: Apache-2.0

if(HOLOSCAN_AJA_BUILD_CPP)
    add_subdirectory(cpp)
endif()

if(HOLOSCAN_AJA_PYTHON_ENABLED)
    add_subdirectory(python)
endif()
