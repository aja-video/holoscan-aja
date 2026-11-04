# SPDX-FileCopyrightText: Copyright (c) 2023-2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
# SPDX-License-Identifier: Apache-2.0

include(FetchContent)
FetchContent_Declare(ajantv2
    GIT_REPOSITORY https://github.com/nvidia-holoscan/libajantv2.git
    GIT_TAG f74a9cab77a3bdb9f448b3eacc493fe63d363e9f)

set(ENV{NTV2_VERSION_BUILD} 1)
set(AJANTV2_DISABLE_DEMOS ON CACHE BOOL "" FORCE)
set(AJANTV2_DISABLE_DRIVER ON CACHE BOOL "" FORCE)
set(AJANTV2_DISABLE_PLUGIN_LOAD ON CACHE BOOL "" FORCE)
set(AJANTV2_DISABLE_PLUGINS ON CACHE BOOL "" FORCE)
set(AJANTV2_DISABLE_TESTS ON CACHE BOOL "" FORCE)
set(AJANTV2_DISABLE_TOOLS ON CACHE BOOL "" FORCE)
set(AJA_INSTALL_HEADERS OFF CACHE BOOL "" FORCE)
set(AJA_INSTALL_SOURCES OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(ajantv2)
target_compile_options(ajantv2 PRIVATE -w)
add_library(AJA::ajantv2 ALIAS ajantv2)

add_library(aja_source
    aja_backend.cpp
    aja_backend.hpp
    aja_configuration.cpp
    aja_configuration.hpp
    aja_source.cpp
    aja_source.hpp
    ntv2channel.hpp)
add_library(holoscan::aja_source ALIAS aja_source)

target_include_directories(aja_source PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/operators>
    $<INSTALL_INTERFACE:include>)

target_link_libraries(aja_source
    PUBLIC
        holoscan::core
        holoscan::sensor_io
        AJA::ajantv2
        CUDA::cuda_driver
    PRIVATE
        CUDA::cudart)
target_link_libraries(holoscan_aja INTERFACE
    holoscan::aja_source)

install(FILES
    aja_backend.hpp
    aja_configuration.hpp
    aja_source.hpp
    ntv2channel.hpp
    DESTINATION include/aja_source)

# Add the operator to an export set. The package layer installs the set and
# generates the CMake config — see holohub_configure_deb(... EXPORT_NAME ...) in
# pkg/holoscan-aja/CMakeLists.txt — so downstream projects
# can find_package(holoscan-aja) and link
# holoscan::aja_source.
install(TARGETS aja_source
    EXPORT holoscan_aja_targets)
