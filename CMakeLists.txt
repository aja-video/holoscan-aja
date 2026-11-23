# SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 4.0)

project(holoscan_aja
    VERSION 1.0
    DESCRIPTION "AJA capture card support for Holoscan"
    LANGUAGES CXX
)

# Holoscan SDK 5.0 headers require C++20.
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ---------------------------------------------------------------------------
# Dependencies
# ---------------------------------------------------------------------------
set(_holoscan_aja_requested_tl_expected_dir "${tl-expected_DIR}")
find_package(holoscan 5.0 REQUIRED CONFIG COMPONENTS core)
# Preserve the dependency locations used by Core before an optional component lookup can update
# package-search cache entries. The nested single-app configure probe reuses these exact packages.
set(HOLOSCAN_AJA_HOLOSCAN_DIR "${holoscan_DIR}")
if(_holoscan_aja_requested_tl_expected_dir)
    set(HOLOSCAN_AJA_TL_EXPECTED_DIR "${_holoscan_aja_requested_tl_expected_dir}")
else()
    set(HOLOSCAN_AJA_TL_EXPECTED_DIR "${tl-expected_DIR}")
endif()
unset(_holoscan_aja_requested_tl_expected_dir)
find_package(CUDAToolkit 13 REQUIRED)

# ---------------------------------------------------------------------------
# Build options
# ---------------------------------------------------------------------------
# BUILD_ALL toggles every operator/application/package on by default. It
# matches the HoloHub-monorepo convention: each subproject is a CMake option
# (e.g. APP_<name>, OP_<name>, PKG_<name>) defined via add_holohub_application
# / add_holohub_operator / add_holohub_package, defaulting to ${BUILD_ALL}.
# To build a single subproject, configure with -DBUILD_ALL=OFF -DAPP_<name>=ON.
#
# Default to ON only when this is the top-level CMake project (standalone
# build). When nested under another project (e.g. consumed as a HoloHub
# external dependency via add_subdirectory), defer to whatever the parent
# build has decided — otherwise this module's BUILD_ALL=ON would leak into
# the parent's variable scope and force-enable unrelated subprojects there.

if(NOT DEFINED BUILD_ALL)
    if(PROJECT_IS_TOP_LEVEL)
        set(BUILD_ALL ON CACHE BOOL "Build all operators, applications, and packages by default")
    else()
        set(BUILD_ALL OFF)
    endif()
endif()

# Module tests live behind a module-namespaced flag rather than the standard
# CMake BUILD_TESTING variable. This lets a parent project (HoloHub, another
# module) keep its own BUILD_TESTING setting independent of whether *this*
# module's tests are built. Defaults ON when standalone, OFF when nested.
if(NOT DEFINED AJA_BUILD_TESTING)
    if(PROJECT_IS_TOP_LEVEL)
        set(AJA_BUILD_TESTING ON
            CACHE BOOL "Build the aja module's CTest suite")
    else()
        set(AJA_BUILD_TESTING OFF
            CACHE BOOL "Build the aja module's CTest suite")
    endif()
endif()

# Python is AUTO when standalone: an SDK installation without its optional Python package remains
# a valid Core-only development environment. Explicit ON is strict and reports missing Python
# build/runtime dependencies instead of silently disabling a requested artifact.
if(NOT DEFINED HOLOSCAN_AJA_BUILD_PYTHON)
    if(PROJECT_IS_TOP_LEVEL AND NOT PKG_holoscan_aja)
        set(HOLOSCAN_AJA_BUILD_PYTHON AUTO
            CACHE STRING "Build the holoscan_aja Python bindings (AUTO, ON, or OFF)")
    else()
        set(HOLOSCAN_AJA_BUILD_PYTHON OFF
            CACHE STRING "Build the holoscan_aja Python bindings (AUTO, ON, or OFF)")
    endif()
endif()
set_property(CACHE HOLOSCAN_AJA_BUILD_PYTHON PROPERTY STRINGS AUTO ON OFF)
if(NOT HOLOSCAN_AJA_BUILD_PYTHON MATCHES "^(AUTO|ON|OFF)$")
    message(FATAL_ERROR "HOLOSCAN_AJA_BUILD_PYTHON must be AUTO, ON, or OFF")
endif()

set(HOLOSCAN_AJA_PYTHON_ENABLED OFF)
if(NOT HOLOSCAN_AJA_BUILD_PYTHON STREQUAL "OFF")
    # The operator libraries are linked into the Python extension module.
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    # Found at the root so python/ and tests/python/ see the same interpreter.
    if(Python3_EXECUTABLE AND NOT Python_EXECUTABLE)
        set(Python_EXECUTABLE "${Python3_EXECUTABLE}")
    endif()
    if(HOLOSCAN_AJA_BUILD_PYTHON STREQUAL "ON")
        find_package(Python 3.12 REQUIRED
            COMPONENTS Interpreter Development.Module Development.SABIModule)
    else()
        find_package(Python 3.12 QUIET
            COMPONENTS Interpreter Development.Module Development.SABIModule)
    endif()

    if(Python_FOUND)
        execute_process(
            COMMAND "${Python_EXECUTABLE}" -c "import holoscan"
            RESULT_VARIABLE _holoscan_python_import_result
            OUTPUT_QUIET ERROR_QUIET)
    else()
        set(_holoscan_python_import_result 1)
    endif()

    if(Python_FOUND AND _holoscan_python_import_result EQUAL 0)
        set(HOLOSCAN_AJA_PYTHON_ENABLED ON)
    elseif(HOLOSCAN_AJA_BUILD_PYTHON STREQUAL "ON")
        message(FATAL_ERROR
            "HOLOSCAN_AJA_BUILD_PYTHON=ON requires the HSDK 5 Python package to be importable "
            "by ${Python_EXECUTABLE}")
    else()
        message(STATUS
            "Skipping holoscan_aja Python bindings: optional HSDK 5 Python package is unavailable")
    endif()
    unset(_holoscan_python_import_result)
endif()

# Application languages. The Holoscan CLI sets these from --language or the
# application's metadata.json; a plain CMake build includes every language.
option(HOLOSCAN_AJA_BUILD_CPP "Build C++ applications" ON)

# ---------------------------------------------------------------------------
# CMake helpers
# ---------------------------------------------------------------------------
# HoloHubConfigHelpers.cmake provides add_holohub_application/operator/package
# which gate each subproject on its own option (APP_/OP_/PKG_<name>). The
# helpers are bundled directly in this generated repository so it builds
# without a HoloHub clone.
list(PREPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(HoloHubConfigHelpers)

add_library(holoscan_aja INTERFACE)
add_library(holoscan::aja ALIAS holoscan_aja)
set_target_properties(holoscan_aja PROPERTIES
    EXPORT_NAME aja)
install(TARGETS holoscan_aja
    EXPORT holoscan_aja_targets)

# Every install and package carries the license and third-party notices.
include(GNUInstallDirs)
install(FILES LICENSE NOTICE
    DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/doc/holoscan-aja")

# ---------------------------------------------------------------------------
# Subprojects
# ---------------------------------------------------------------------------
# pkg/ must come *before* operators/ and applications/: add_holohub_package()
# inside pkg/ uses set(... CACHE BOOL "" FORCE) to flip OP_<x>=ON / APP_<x>=ON
# when its PKG_<name> option is ON, and the operator/application macros that
# read those values run their `option(OP_<x> ... ${BUILD_ALL})` calls when
# their subdirectories are processed — those bind the cache value the FIRST
# time option() is encountered, so the FORCE has to happen before then.

add_subdirectory(pkg)

# Resolve application dependencies before operators/ is entered. The application helper normally
# enables dependencies while adding the application, but that is too late once operators/ has
# already skipped a dependency in a BUILD_ALL=OFF single-app configuration.
option(APP_aja_video_capture "Build the aja_video_capture application" ${BUILD_ALL})
if(APP_aja_video_capture)
    set(OP_aja_source ON CACHE BOOL "Build the aja_source operator" FORCE)
endif()

add_subdirectory(operators)
add_subdirectory(applications)

if(HOLOSCAN_AJA_PYTHON_ENABLED)
    add_subdirectory(python)
endif()

if(AJA_BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests)
endif()

# ---------------------------------------------------------------------------
# Packaging
# ---------------------------------------------------------------------------
# Debian packaging lives under pkg/. pkg/CMakeLists.txt calls
# add_holohub_package(holoscan-aja OPERATORS aja_source
# APPLICATIONS aja_video_capture), which defines the
# PKG_holoscan_aja option, FORCEs the OP_/APP_ deps to ON when the
# package is enabled, and enters pkg/holoscan-aja/CMakeLists.txt
# for the holohub_configure_deb() call.
