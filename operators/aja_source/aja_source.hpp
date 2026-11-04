// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <memory>

#include <holoscan/core/errors.hpp>
#include <holoscan/core/execution_context.hpp>
#include <holoscan/core/expected.hpp>
#include <holoscan/core/operator.hpp>
#include <holoscan/core/operator_spec.hpp>
#include <holoscan/core/port.hpp>
#include <holoscan/core/temporal_contract.hpp>
#include <holoscan/sensor_io/sensor_schema_package.hpp>

#include "aja_source/aja_backend.hpp"
#include "aja_source/aja_configuration.hpp"

namespace holoscan::aja {

class AJASourceOp final : public holoscan::Operator<AJASourceConfig> {
 public:
  explicit AJASourceOp(std::shared_ptr<IAJABackend> backend = make_aja_backend());

  holoscan::Output<holoscan::schema::ImageT> video_buffer_output;
  holoscan::Input<holoscan::schema::ImageT> overlay_buffer_input;
  holoscan::Output<holoscan::schema::ImageT> overlay_buffer_output;

  void setup(holoscan::OperatorSpec& spec) override;
  [[nodiscard]] holoscan::Contract contract() const override;
  void start() override;

  [[nodiscard]] holoscan::expected<void, holoscan::Error> compute(
      holoscan::ExecutionContext& context) override;
  void stop() override;

 private:
  std::shared_ptr<IAJABackend> backend_;
};

}  // namespace holoscan::aja
