# SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
# SPDX-License-Identifier: Apache-2.0

# Python bindings: a nanobind extension that registers this Module's C++ operators with the
# Holoscan SDK operator registry, wrapped in the holoscan_aja package.
# Python reaches the operators through the SDK's typed registry proxies.

include(GNUInstallDirs)

# Holoscan SDK 5.0 does not ship nanobind; use the version its own bindings are built with.
find_package(nanobind 3.0.1 CONFIG QUIET)
if(NOT nanobind_FOUND)
    include(FetchContent)
    FetchContent_Declare(nanobind
        GIT_REPOSITORY https://github.com/wjakob/nanobind.git
        GIT_TAG db4827f06f6f1680e5d4004c95fc8d69299dba8b  # v3.0.1
    )
    FetchContent_MakeAvailable(nanobind)
endif()

set(_package holoscan_aja)
set(_python_root "${CMAKE_CURRENT_BINARY_DIR}/lib")
set(_package_dir "${_python_root}/${_package}")
set(AJA_PYTHON_BUILD_DIR "${_python_root}" PARENT_SCOPE)
set(AJA_PYTHON_INSTALL_DIR
    "${CMAKE_INSTALL_LIBDIR}/python${Python_VERSION_MAJOR}.${Python_VERSION_MINOR}/site-packages"
    CACHE PATH "Install directory of the holoscan_aja Python package")
set(_python_install_var AJA_PYTHON_INSTALL_DIR)
set(_package_install "${${_python_install_var}}/${_package}")

foreach(package_file IN ITEMS __init__.py py.typed operators/__init__.py)
    configure_file("${_package}/${package_file}" "${_package_dir}/${package_file}" COPYONLY)
endforeach()

nanobind_add_module(aja_python NB_STATIC STABLE_ABI
    _aja.cpp)
target_link_libraries(aja_python PRIVATE
    holoscan::aja_source
    holoscan::core)
add_custom_target(holoscan_aja_python DEPENDS aja_python)
if(TARGET aja_video_capture_python)
    add_dependencies(holoscan_aja_python aja_video_capture_python)
endif()
file(RELATIVE_PATH _install_lib_relative "/${_package_install}" "/${CMAKE_INSTALL_LIBDIR}")
set_target_properties(aja_python PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY "${_package_dir}"
    OUTPUT_NAME _aja
    INSTALL_RPATH "\$ORIGIN/${_install_lib_relative}"
    INSTALL_RPATH_USE_LINK_PATH TRUE)

set(_stub_files)
if(HOLOSCAN_PYTHON_STUBS)
    # Typed proxy stubs (operators/__init__.pyi) generated from the registry.
    holoscan_add_operator_stubs(
        TARGET aja_python_stubs
        ALL
        OUTPUT "${_package_dir}/operators/__init__.pyi"
        PROVIDER_MODULES ${_package}
        REGISTRY_PREFIX holoscan.aja.
        MODULE_DOC "Registered aja operator proxies."
        PYTHON_EXECUTABLE "${Python_EXECUTABLE}"
        PYTHON_PATH "${_python_root}"
        EXTENSION_TARGETS aja_python)
    list(APPEND _stub_files "${_package_dir}/operators/__init__.pyi")
endif()

# A separate component, excluded from the default install and the Debian package:
#   cmake --install <build> --component holoscan-aja-python
set(_component holoscan-aja-python)
install(TARGETS aja_python
    LIBRARY DESTINATION "${_package_install}" COMPONENT ${_component} EXCLUDE_FROM_ALL)
install(FILES "${_package_dir}/__init__.py" "${_package_dir}/py.typed"
    DESTINATION "${_package_install}" COMPONENT ${_component} EXCLUDE_FROM_ALL)
install(FILES "${_package_dir}/operators/__init__.py" ${_stub_files}
    DESTINATION "${_package_install}/operators" COMPONENT ${_component} EXCLUDE_FROM_ALL)
