// SPDX-FileCopyrightText: Copyright (c) 2022-2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <memory>

#include <holoscan/core/errors.hpp>
#include <holoscan/core/expected.hpp>
#include <holoscan/core/memory_kind.hpp>
#include <holoscan/sensor_io/sensor_schema_package.hpp>

#include "aja_source/aja_configuration.hpp"

namespace holoscan::aja {

struct AJABuffer {
  void* data{};
  std::size_t size{};
  holoscan::MemoryKind memory_kind{holoscan::MemoryKind::kHost};
};

class IAJABackend {
 public:
  virtual ~IAJABackend() = default;

  [[nodiscard]] virtual holoscan::expected<void, holoscan::Error> start(
      const AJASourceConfig& config) = 0;
  [[nodiscard]] virtual holoscan::expected<void, holoscan::Error> capture(
      AJABuffer destination) = 0;
  [[nodiscard]] virtual holoscan::expected<void, holoscan::Error> present_overlay(
      const holoscan::schema::ImageT& image) = 0;
  virtual void stop() noexcept = 0;
};

[[nodiscard]] std::shared_ptr<IAJABackend> make_aja_backend();

}  // namespace holoscan::aja
