// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

// Python extension that registers this Module's C++ operators with the Holoscan SDK operator
// registry. Importing holoscan_aja loads it; Python then reaches each
// operator through a typed registry proxy, so no per-operator bindings are needed.

#include <nanobind/nanobind.h>

#include <holoscan/authoring/register_operator.hpp>
#include <holoscan/core/errors.hpp>

#include <aja_source/aja_source.hpp>

// Register each operator once under its preserved public "holoscan.aja." name.
HOLOSCAN_REGISTER_OPERATOR(holoscan::aja::AJASourceOp,
                           "holoscan.aja.AJASourceOp");

NB_MODULE(_aja, module) {
  auto registered = holoscan::authoring::authoring_registry().registration_status();
  if (!registered) {
    throw holoscan::RuntimeError{registered.error()};
  }
  module.doc() = "aja operator-registry initializer.";
}
