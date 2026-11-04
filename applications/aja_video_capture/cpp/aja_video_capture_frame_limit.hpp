// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <utility>

#include <holoscan/core/execution_context.hpp>
#include <holoscan/core/operator.hpp>
#include <holoscan/core/operator_spec.hpp>
#include <holoscan/core/temporal_contract.hpp>

namespace holoscan::aja::app {

class FrameLimitCounter {
 public:
  explicit FrameLimitCounter(std::uint64_t limit) : limit_(limit) {}

  [[nodiscard]] bool observe() noexcept { return ++count_ == limit_; }
  [[nodiscard]] std::uint64_t count() const noexcept { return count_; }

 private:
  std::uint64_t limit_;
  std::uint64_t count_{};
};

/// Counts every admitted input sample and requests immediate whole-run completion on sample N.
/// Immediate completion does not drain downstream queues, so N captured frames does not imply
/// that N frames were displayed.
template <holoscan::PublishedPayload Frame>
class FrameLimitOp final : public holoscan::Operator<> {
 public:
  explicit FrameLimitOp(std::uint64_t limit) : counter_(limit) {}

  holoscan::Input<Frame> frame;

  void setup(holoscan::OperatorSpec& spec) override { spec.input(frame, "frame"); }

  [[nodiscard]] holoscan::Contract contract() const override {
    holoscan::Contract result;
    result.trigger(holoscan::OnEach{frame});
    return result;
  }

  [[nodiscard]] holoscan::expected<void, holoscan::Error> compute(
      holoscan::ExecutionContext& context) override {
    // Borrow only to verify the exact selected sample is available; counting does not need an
    // owning ImageT copy or a read claim.
    auto selected = frame.selected_sample();
    if (!selected) {
      return holoscan::make_unexpected(std::move(selected).error());
    }
    if (counter_.observe()) {
      context.request_completion();
    }
    return {};
  }

 private:
  FrameLimitCounter counter_;
};

}  // namespace holoscan::aja::app
