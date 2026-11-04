// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#include <chrono>
#include <cstdint>

#include <gtest/gtest.h>

#include <holoscan/core/compile.hpp>
#include <holoscan/core/execution_context.hpp>
#include <holoscan/core/graph.hpp>
#include <holoscan/core/operator.hpp>
#include <holoscan/core/operator_spec.hpp>
#include <holoscan/core/run.hpp>
#include <holoscan/core/temporal_contract.hpp>
#include <holoscan/time/realtime_clock.hpp>

#include "aja_video_capture_frame_limit.hpp"

namespace {

class IntegerSourceOp final : public holoscan::Operator<> {
 public:
  holoscan::Output<std::uint32_t> frame;

  void setup(holoscan::OperatorSpec& spec) override { spec.output(frame, "frame"); }

  [[nodiscard]] holoscan::Contract contract() const override {
    holoscan::Contract result;
    result.trigger(holoscan::OnClock{.period = std::chrono::microseconds{100}})
        .complete_after(holoscan::ComputeCalls{.limit = 20U});
    return result;
  }

  [[nodiscard]] holoscan::expected<void, holoscan::Error> compute(
      holoscan::ExecutionContext&) override {
    return frame.emit(++next_);
  }

 private:
  std::uint32_t next_{};
};

TEST(AJAVideoCaptureFrameLimit, CompletesExactlyOnConfiguredCount) {
  holoscan::aja::app::FrameLimitCounter counter{3U};

  EXPECT_FALSE(counter.observe());
  EXPECT_FALSE(counter.observe());
  EXPECT_TRUE(counter.observe());
  EXPECT_FALSE(counter.observe());
  EXPECT_EQ(counter.count(), 4U);
}

TEST(AJAVideoCaptureFrameLimit, RequestsImmediateCompletionAfterExactInputCount) {
  holoscan::Graph graph{"frame-limit-test"};
  const auto source = graph.op<IntegerSourceOp>("source");
  const auto limiter =
      graph.op<holoscan::aja::app::FrameLimitOp<std::uint32_t>>("frame_limit", 3U);
  graph.add_flow(source->frame, limiter->frame,
                 holoscan::ConnectionOptions{.queue_depth = 1U,
                                            .topic_name = {},
                                            .memory_conversion = {},
                                            .max_inflight_samples = {}});
  graph.set_default_clock(graph.add_clock<holoscan::RealtimeClock>("clock"));

  const auto plan = holoscan::compile(graph);
  ASSERT_TRUE(plan.ok()) << plan.json();
  auto session = holoscan::run_async(plan);
  ASSERT_TRUE(session.wait_for(std::chrono::seconds{2}));
  session.wait();
  EXPECT_EQ(session.termination(), holoscan::RunTermination::kRequestedCompleted);
  EXPECT_TRUE(session.diagnostics().empty());
}

}  // namespace
