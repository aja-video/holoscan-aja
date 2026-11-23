// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0
//
#include <gtest/gtest.h>

#include <aja_source/aja_backend.hpp>
#include <aja_source/aja_source.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <holoscan/core/compile.hpp>
#include <holoscan/core/execution_context.hpp>
#include <holoscan/core/execution_plan.hpp>
#include <holoscan/core/graph.hpp>
#include <holoscan/core/operator.hpp>
#include <holoscan/core/operator_spec.hpp>
#include <holoscan/core/run.hpp>
#include <holoscan/core/run_session.hpp>
#include <holoscan/core/tensor_contract.hpp>
#include <holoscan/sensor_io/sensor_schema_package.hpp>
#include <holoscan/time/synthetic_clock.hpp>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace mm = holoscan::aja;

namespace {

class FakeAJABackend final : public mm::IAJABackend {
 public:
  explicit FakeAJABackend(std::string start_error = {}) : start_error_(std::move(start_error)) {}

  [[nodiscard]] holoscan::expected<void, holoscan::Error> start(
      const mm::AJASourceConfig& config) override {
    config_ = config;
    ++start_calls_;
    if (!start_error_.empty()) {
      return holoscan::make_unexpected(
          holoscan::Error{holoscan::ErrorCode::kFailure, start_error_});
    }
    return {};
  }

  [[nodiscard]] holoscan::expected<void, holoscan::Error> capture(
      mm::AJABuffer destination) override {
    ++capture_calls_;
    auto bytes = std::span{static_cast<std::uint8_t*>(destination.data), destination.size};
    for (std::size_t index = 0U; index < bytes.size(); ++index) {
      bytes[index] = kPattern[index % kPattern.size()];
    }
    return {};
  }

  [[nodiscard]] holoscan::expected<void, holoscan::Error> present_overlay(
      const holoscan::schema::ImageT&) override {
    {
      const std::lock_guard lock(overlay_mutex_);
      ++overlay_calls_;
    }
    overlay_ready_.notify_all();
    return {};
  }

  void stop() noexcept override { ++stop_calls_; }

  [[nodiscard]] std::size_t start_calls() const noexcept { return start_calls_; }
  [[nodiscard]] std::size_t capture_calls() const noexcept { return capture_calls_; }
  [[nodiscard]] std::size_t overlay_calls() const noexcept { return overlay_calls_; }
  [[nodiscard]] std::size_t stop_calls() const noexcept { return stop_calls_; }
  [[nodiscard]] const mm::AJASourceConfig& config() const noexcept { return config_; }
  [[nodiscard]] bool wait_for_overlay() {
    std::unique_lock lock(overlay_mutex_);
    return overlay_ready_.wait_for(lock, std::chrono::seconds{10},
                                   [this] { return overlay_calls_ != 0U; });
  }

  inline static constexpr std::array<std::uint8_t, 4> kPattern{0x11, 0x22, 0x33, 0x44};

 private:
  std::string start_error_;
  mm::AJASourceConfig config_{};
  std::size_t start_calls_{};
  std::size_t capture_calls_{};
  std::size_t overlay_calls_{};
  std::size_t stop_calls_{};
  std::mutex overlay_mutex_;
  std::condition_variable overlay_ready_;
};

struct CapturedImage {
  std::int32_t width{};
  std::int32_t height{};
  holoscan::schema::ImageEncoding encoding{};
  std::vector<std::int64_t> shape;
  std::vector<std::uint8_t> bytes;
};

class ImageSinkTestOp final : public holoscan::Operator<> {
 public:
  holoscan::Input<holoscan::schema::ImageT> input;

  void setup(holoscan::OperatorSpec& spec) override {
    spec.input(input, "input")
        .expects_tensor(
            holoscan::TensorInputSpec{.representation = {.memory_kind = holoscan::MemoryKind::kHost,
                                                         .dtype = DLDataType{kDLUInt, 8U, 1U},
                                                         .rank = 3U,
                                                         .strides = {}},
                                      .bounds = holoscan::tensor_bounds(4096U * 2160U * 4U),
                                      .memory_conversion = {}});
  }

  [[nodiscard]] holoscan::expected<void, holoscan::Error> compute(
      holoscan::ExecutionContext&) override {
    auto sample = input.receive();
    if (!sample) {
      return holoscan::make_unexpected(std::move(sample).error());
    }
    const auto& image = sample->data;
    CapturedImage captured{.width = image.width,
                           .height = image.height,
                           .encoding = image.encoding,
                           .shape = image.data->shape(),
                           .bytes = {}};
    captured.bytes.resize(image.data->nbytes());
    if (auto copied = image.data->copy_to_host(captured.bytes.data(), captured.bytes.size());
        !copied) {
      return copied;
    }

    {
      const std::lock_guard lock(mutex);
      received = std::move(captured);
    }
    ready.notify_all();
    return {};
  }

  [[nodiscard]] static bool wait() {
    std::unique_lock lock(mutex);
    return ready.wait_for(lock, std::chrono::seconds{10}, [] { return received.has_value(); });
  }

  [[nodiscard]] static std::optional<CapturedImage> snapshot() {
    const std::lock_guard lock(mutex);
    return received;
  }

  static void reset() {
    const std::lock_guard lock(mutex);
    received.reset();
  }

 private:
  static inline std::mutex mutex;
  static inline std::condition_variable ready;
  static inline std::optional<CapturedImage> received;
};

class OverlayImageSourceTestOp final : public holoscan::Operator<> {
 public:
  static constexpr std::uint32_t kWidth = 1280U;
  static constexpr std::uint32_t kHeight = 720U;
  static constexpr std::size_t kImageBytes = kWidth * kHeight * 4U;

  holoscan::Output<holoscan::schema::ImageT> output;

  void setup(holoscan::OperatorSpec& spec) override {
    spec.output(output, "output")
        .produces_tensor(holoscan::TensorOutputSpec{
            .representation = {.memory_kind = holoscan::MemoryKind::kHost,
                               .dtype = DLDataType{kDLUInt, 8U, 1U},
                               .rank = 3U,
                               .strides = {}},
            .bounds = holoscan::tensor_bounds(kImageBytes),
            .storage = holoscan::TensorOutputStorage::kRuntimePool,
            .transfer = {}});
  }

  [[nodiscard]] holoscan::Contract contract() const override {
    holoscan::Contract result;
    result.trigger(holoscan::OnClock{
        .period = mm::frame_period(mm::AJASourceConfig{.width = kWidth, .height = kHeight})});
    return result;
  }

  [[nodiscard]] holoscan::expected<void, holoscan::Error> compute(
      holoscan::ExecutionContext& context) override {
    constexpr std::array<std::int64_t, 3> kShape{kHeight, kWidth, 4};
    auto loan = output.allocate_tensor(
        holoscan::TensorLoanRequest{.shape = kShape, .dtype = DLDataType{kDLUInt, 8U, 1U}});
    if (!loan) {
      return holoscan::make_unexpected(std::move(loan).error());
    }
    auto committed = loan->write_host_and_commit([](const auto& writer) {
      std::fill_n(static_cast<std::uint8_t*>(writer.data()), writer.byte_size(), 0x7fU);
    });
    if (!committed) {
      return committed;
    }
    holoscan::schema::ImageT descriptor{};
    descriptor.width = static_cast<std::int32_t>(kWidth);
    descriptor.height = static_cast<std::int32_t>(kHeight);
    descriptor.encoding = holoscan::schema::ImageEncoding_RGBA8;
    descriptor.color_space = holoscan::schema::ColorSpace_UNSPECIFIED;
    const auto activation_time = context.activation_time();
    const auto period = mm::frame_period(mm::AJASourceConfig{.width = kWidth, .height = kHeight});
    return output.emit_tensor(
        std::move(*loan), descriptor,
        holoscan::EmitOptions{.capture_time = holoscan::TimePoint{
                                  .timestamp_ns = activation_time.timestamp_ns + period.count(),
                                  .clock_id = activation_time.clock_id}});
  }
};

class ImageCountSinkTestOp final : public holoscan::Operator<> {
 public:
  holoscan::Input<holoscan::schema::ImageT> input;

  void setup(holoscan::OperatorSpec& spec) override {
    spec.input(input, "input")
        .expects_tensor(
            holoscan::TensorInputSpec{.representation = {.memory_kind = holoscan::MemoryKind::kHost,
                                                         .dtype = DLDataType{kDLUInt, 8U, 1U},
                                                         .rank = 3U,
                                                         .strides = {}},
                                      .bounds = holoscan::tensor_bounds(4096U * 2160U * 4U),
                                      .memory_conversion = {}});
  }

  [[nodiscard]] holoscan::expected<void, holoscan::Error> compute(
      holoscan::ExecutionContext&) override {
    auto sample = input.receive();
    if (!sample) {
      return holoscan::make_unexpected(std::move(sample).error());
    }
    {
      const std::lock_guard lock(mutex);
      ++count;
    }
    ready.notify_all();
    return {};
  }

  static void reset() {
    const std::lock_guard lock(mutex);
    count = 0U;
  }

  [[nodiscard]] static bool wait_for(std::size_t expected) {
    std::unique_lock lock(mutex);
    return ready.wait_for(lock, std::chrono::seconds{10}, [expected] { return count >= expected; });
  }

  [[nodiscard]] static std::size_t snapshot() {
    const std::lock_guard lock(mutex);
    return count;
  }

 private:
  static inline std::mutex mutex;
  static inline std::condition_variable ready;
  static inline std::size_t count{};
};

struct StoredFeedbackImage {
  std::int32_t width{};
  std::int32_t height{};
  holoscan::schema::ImageEncoding encoding{};
  std::vector<std::int64_t> shape;
  std::vector<std::uint8_t> bytes;
};

class OverlayFeedbackState {
 public:
  static void reset() {
    const std::lock_guard lock(mutex);
    image.reset();
    emitted = 0U;
  }

  static void store(StoredFeedbackImage value) {
    {
      const std::lock_guard lock(mutex);
      image = std::move(value);
    }
    ready.notify_all();
  }

  [[nodiscard]] static std::optional<StoredFeedbackImage> snapshot() {
    const std::lock_guard lock(mutex);
    return image;
  }

  static void record_emit() {
    {
      const std::lock_guard lock(mutex);
      ++emitted;
    }
    ready.notify_all();
  }

  [[nodiscard]] static bool wait_for_image() {
    std::unique_lock lock(mutex);
    return ready.wait_for(lock, std::chrono::seconds{10}, [] { return image.has_value(); });
  }

  [[nodiscard]] static bool wait_for_emit() {
    std::unique_lock lock(mutex);
    return ready.wait_for(lock, std::chrono::seconds{10}, [] { return emitted != 0U; });
  }

 private:
  static inline std::mutex mutex;
  static inline std::condition_variable ready;
  static inline std::optional<StoredFeedbackImage> image;
  static inline std::size_t emitted{};
};

class OverlayFeedbackCaptureTestOp final : public holoscan::Operator<> {
 public:
  holoscan::Input<holoscan::schema::ImageT> input;

  void setup(holoscan::OperatorSpec& spec) override {
    spec.input(input, "input")
        .expects_tensor(
            holoscan::TensorInputSpec{.representation = {.memory_kind = holoscan::MemoryKind::kHost,
                                                         .dtype = DLDataType{kDLUInt, 8U, 1U},
                                                         .rank = 3U,
                                                         .strides = {}},
                                      .bounds = holoscan::tensor_bounds(4096U * 2160U * 4U),
                                      .memory_conversion = {}});
  }

  [[nodiscard]] holoscan::expected<void, holoscan::Error> compute(
      holoscan::ExecutionContext&) override {
    auto sample = input.receive();
    if (!sample) {
      return holoscan::make_unexpected(std::move(sample).error());
    }
    const auto& image = sample->data;
    StoredFeedbackImage stored{
        .width = image.width,
        .height = image.height,
        .encoding = image.encoding,
        .shape = image.data->shape(),
        .bytes = std::vector<std::uint8_t>(static_cast<std::size_t>(image.data->nbytes()))};
    if (auto copied = image.data->copy_to_host(stored.bytes.data(), stored.bytes.size()); !copied) {
      return copied;
    }
    OverlayFeedbackState::store(std::move(stored));
    return {};
  }
};

class OverlayFeedbackSourceTestOp final : public holoscan::Operator<> {
 public:
  holoscan::Output<holoscan::schema::ImageT> output;

  void setup(holoscan::OperatorSpec& spec) override {
    const auto tensor_spec =
        holoscan::TensorOutputSpec{.representation = {.memory_kind = holoscan::MemoryKind::kHost,
                                                      .dtype = DLDataType{kDLUInt, 8U, 1U},
                                                      .rank = 3U,
                                                      .strides = {}},
                                   .bounds = holoscan::tensor_bounds(4096U * 2160U * 4U),
                                   .storage = holoscan::TensorOutputStorage::kRuntimePool,
                                   .transfer = {}};
    spec.output(output, "output").produces_tensor(tensor_spec);
  }

  [[nodiscard]] holoscan::Contract contract() const override {
    holoscan::Contract result;
    result.trigger(holoscan::OnClock{
        .period = mm::frame_period(mm::AJASourceConfig{.width = 1280U, .height = 720U})});
    return result;
  }

  [[nodiscard]] holoscan::expected<void, holoscan::Error> compute(
      holoscan::ExecutionContext& context) override {
    const auto stored = OverlayFeedbackState::snapshot();
    if (!stored) {
      return {};
    }
    auto loan = output.allocate_tensor(
        holoscan::TensorLoanRequest{.shape = stored->shape, .dtype = DLDataType{kDLUInt, 8U, 1U}});
    if (!loan) {
      return holoscan::make_unexpected(std::move(loan).error());
    }
    auto copied = loan->write_host_and_commit([&stored](const auto& writer) {
      std::copy(stored->bytes.begin(), stored->bytes.end(),
                static_cast<std::uint8_t*>(writer.data()));
    });
    if (!copied) {
      return copied;
    }
    const auto activation_time = context.activation_time();
    const auto period =
        mm::frame_period(mm::AJASourceConfig{.width = static_cast<std::uint32_t>(stored->width),
                                             .height = static_cast<std::uint32_t>(stored->height)});
    holoscan::schema::ImageT descriptor{};
    descriptor.width = stored->width;
    descriptor.height = stored->height;
    descriptor.encoding = stored->encoding;
    auto emitted = output.emit_tensor(
        std::move(*loan), descriptor,
        holoscan::EmitOptions{.capture_time = holoscan::TimePoint{
                                  .timestamp_ns = activation_time.timestamp_ns + period.count(),
                                  .clock_id = activation_time.clock_id}});
    if (emitted) {
      OverlayFeedbackState::record_emit();
    }
    return emitted;
  }
};

}  // namespace

TEST(AJASourceOpTest, GraphCompilesWithoutOverlay) {
  holoscan::Graph graph{"aja-source"};
  const auto backend = std::make_shared<FakeAJABackend>();
  auto source = graph.op<mm::AJASourceOp>("aja", backend);
  source.set_params(mm::AJASourceConfig{.width = 2U, .height = 1U});
  const auto sink = graph.op<ImageSinkTestOp>("sink");
  graph.add_flow(source->video_buffer_output, sink->input);
  graph.set_default_clock(
      graph.bind_shared_clock("clock", std::make_shared<holoscan::SyntheticClock>(0)));

  const auto plan = holoscan::compile(graph);
  EXPECT_TRUE(plan.ok()) << plan.json();
}

TEST(AJASourceOpTest, EmitsCapturedRgbaImage) {
  ImageSinkTestOp::reset();
  auto test_clock = std::make_shared<holoscan::SyntheticClock>(0);
  auto backend = std::make_shared<FakeAJABackend>();

  holoscan::Graph graph{"aja-source-runtime"};
  auto source = graph.op<mm::AJASourceOp>("aja", backend);
  const mm::AJASourceConfig config{.width = 1280U, .height = 720U, .framerate = 60U};
  source.set_params(config);
  const auto sink = graph.op<ImageSinkTestOp>("sink");
  graph.add_flow(source->video_buffer_output, sink->input);
  graph.set_default_clock(graph.bind_shared_clock("test", test_clock));

  const auto plan = holoscan::compile(graph);
  ASSERT_TRUE(plan.ok()) << plan.json();

  auto session = holoscan::run_async(plan);
  test_clock->advance_by(mm::frame_period(config));
  EXPECT_TRUE(ImageSinkTestOp::wait());
  session.request_stop();
  session.wait();

  EXPECT_EQ(session.termination(), holoscan::RunTermination::kStopped);
  EXPECT_TRUE(session.diagnostics().empty());
  EXPECT_EQ(backend->start_calls(), 1U);
  EXPECT_EQ(backend->capture_calls(), 1U);

  const auto image = ImageSinkTestOp::snapshot();
  ASSERT_TRUE(image.has_value());
  EXPECT_EQ(image->width, 1280);
  EXPECT_EQ(image->height, 720);
  EXPECT_EQ(image->encoding, holoscan::schema::ImageEncoding_RGBA8);
  EXPECT_EQ(image->shape, (std::vector<std::int64_t>{720, 1280, 4}));
  ASSERT_GE(image->bytes.size(), FakeAJABackend::kPattern.size());
  EXPECT_TRUE(std::equal(FakeAJABackend::kPattern.begin(), FakeAJABackend::kPattern.end(),
                         image->bytes.begin()));
}

TEST(AJASourceOpTest, StopsBackendAfterRun) {
  ImageSinkTestOp::reset();
  auto test_clock = std::make_shared<holoscan::SyntheticClock>(0);
  auto backend = std::make_shared<FakeAJABackend>();

  holoscan::Graph graph{"aja-source-lifecycle"};
  auto source = graph.op<mm::AJASourceOp>("aja", backend);
  const mm::AJASourceConfig config{.width = 1280U, .height = 720U};
  source.set_params(config);
  const auto sink = graph.op<ImageSinkTestOp>("sink");
  graph.add_flow(source->video_buffer_output, sink->input);
  graph.set_default_clock(graph.bind_shared_clock("test", test_clock));

  const auto plan = holoscan::compile(graph);
  ASSERT_TRUE(plan.ok()) << plan.json();

  auto session = holoscan::run_async(plan);
  test_clock->advance_by(mm::frame_period(config));
  ASSERT_TRUE(ImageSinkTestOp::wait());
  session.request_stop();
  session.wait();

  EXPECT_EQ(backend->start_calls(), 1U);
  EXPECT_EQ(backend->capture_calls(), 1U);
  EXPECT_EQ(backend->stop_calls(), 1U);
}

TEST(AJASourceOpTest, PresentsOverlayWhenOptionalInputIsAvailable) {
  ImageSinkTestOp::reset();
  auto test_clock = std::make_shared<holoscan::SyntheticClock>(0);
  auto backend = std::make_shared<FakeAJABackend>();

  holoscan::Graph graph{"aja-source-overlay"};
  auto overlay = graph.op<OverlayImageSourceTestOp>("aaa-overlay");
  auto source = graph.op<mm::AJASourceOp>("aja", backend);
  const mm::AJASourceConfig config{.width = OverlayImageSourceTestOp::kWidth,
                                   .height = OverlayImageSourceTestOp::kHeight,
                                   .enable_overlay = true,
                                   .overlay_rdma = false};
  source.set_params(config);
  const auto sink = graph.op<ImageSinkTestOp>("sink");
  const auto overlay_sink = graph.op<ImageSinkTestOp>("overlay-sink");
  graph.add_flow(overlay->output, source->overlay_buffer_input);
  graph.add_flow(source->video_buffer_output, sink->input);
  graph.add_flow(source->overlay_buffer_output, overlay_sink->input);
  graph.set_default_clock(graph.bind_shared_clock("test", test_clock));

  const auto plan = holoscan::compile(graph);
  ASSERT_TRUE(plan.ok()) << plan.json();

  auto session = holoscan::run_async(plan);
  test_clock->advance_by(mm::frame_period(config));
  ASSERT_TRUE(ImageSinkTestOp::wait());
  test_clock->advance_by(mm::frame_period(config));
  ASSERT_TRUE(backend->wait_for_overlay());
  session.request_stop();
  session.wait();

  EXPECT_EQ(session.termination(), holoscan::RunTermination::kStopped);
  EXPECT_EQ(backend->overlay_calls(), 1U);
}

TEST(AJASourceOpTest, EmitsFirstOverlayOutputWithoutOverlayInput) {
  ImageCountSinkTestOp::reset();
  auto test_clock = std::make_shared<holoscan::SyntheticClock>(0);
  auto backend = std::make_shared<FakeAJABackend>();

  holoscan::Graph graph{"aja-overlay-bootstrap"};
  auto source = graph.op<mm::AJASourceOp>("aja", backend);
  const mm::AJASourceConfig config{.width = 1280U, .height = 720U, .enable_overlay = true};
  source.set_params(config);
  const auto video_sink = graph.op<ImageSinkTestOp>("video-sink");
  const auto overlay_sink = graph.op<ImageCountSinkTestOp>("overlay-sink");
  graph.add_flow(source->video_buffer_output, video_sink->input);
  graph.add_flow(source->overlay_buffer_output, overlay_sink->input);
  graph.set_default_clock(graph.bind_shared_clock("test", test_clock));

  const auto plan = holoscan::compile(graph);
  ASSERT_TRUE(plan.ok()) << plan.json();

  auto session = holoscan::run_async(plan);
  test_clock->advance_by(mm::frame_period(config));
  ASSERT_TRUE(ImageCountSinkTestOp::wait_for(1U));
  session.request_stop();
  session.wait();

  EXPECT_EQ(session.termination(), holoscan::RunTermination::kStopped);
  EXPECT_EQ(ImageCountSinkTestOp::snapshot(), 1U);
  EXPECT_EQ(backend->overlay_calls(), 0U);
}

TEST(AJASourceOpTest, BootstrapsOverlayFeedbackThenPresentsIt) {
  ImageSinkTestOp::reset();
  ImageCountSinkTestOp::reset();
  OverlayFeedbackState::reset();
  auto test_clock = std::make_shared<holoscan::SyntheticClock>(0);
  auto backend = std::make_shared<FakeAJABackend>();

  holoscan::Graph graph{"aja-overlay-feedback"};
  auto source = graph.op<mm::AJASourceOp>("aja", backend);
  const mm::AJASourceConfig config{.width = 1280U, .height = 720U, .enable_overlay = true};
  source.set_params(config);
  const auto feedback_capture = graph.op<OverlayFeedbackCaptureTestOp>("feedback-capture");
  const auto feedback_source = graph.op<OverlayFeedbackSourceTestOp>("feedback-source");
  const auto video_sink = graph.op<ImageSinkTestOp>("video-sink");
  const auto overlay_sink = graph.op<ImageCountSinkTestOp>("overlay-sink");
  graph.add_flow(source->overlay_buffer_output, feedback_capture->input);
  graph.add_flow(source->overlay_buffer_output, overlay_sink->input);
  graph.add_flow(feedback_source->output, source->overlay_buffer_input);
  graph.add_flow(source->video_buffer_output, video_sink->input);
  graph.set_default_clock(graph.bind_shared_clock("test", test_clock));

  const auto plan = holoscan::compile(graph);
  ASSERT_TRUE(plan.ok()) << plan.json();

  auto session = holoscan::run_async(plan);
  test_clock->advance_by(mm::frame_period(config));
  ASSERT_TRUE(ImageCountSinkTestOp::wait_for(1U));
  ASSERT_TRUE(OverlayFeedbackState::wait_for_image());
  EXPECT_EQ(backend->overlay_calls(), 0U);
  test_clock->advance_by(mm::frame_period(config));
  ASSERT_TRUE(OverlayFeedbackState::wait_for_emit());
  EXPECT_EQ(backend->overlay_calls(), 0U);
  test_clock->advance_by(mm::frame_period(config));
  ASSERT_TRUE(backend->wait_for_overlay());
  ASSERT_TRUE(ImageCountSinkTestOp::wait_for(2U));
  session.request_stop();
  session.wait();

  EXPECT_EQ(session.termination(), holoscan::RunTermination::kStopped);
  EXPECT_FALSE(backend->config().overlay_rdma);
  EXPECT_EQ(backend->overlay_calls(), 1U);
  EXPECT_GE(ImageCountSinkTestOp::snapshot(), 2U);
}

TEST(AJASourceOpTest, ReportsBackendStartFailure) {
  constexpr char kDeviceError[] = "AJA device '0': device is not ready";
  auto backend = std::make_shared<FakeAJABackend>(kDeviceError);

  holoscan::Graph graph{"aja-source-start-failure"};
  auto source = graph.op<mm::AJASourceOp>("aja", backend);
  source.set_params(mm::AJASourceConfig{.width = 1280U, .height = 720U});
  const auto sink = graph.op<ImageSinkTestOp>("sink");
  graph.add_flow(source->video_buffer_output, sink->input);
  graph.set_default_clock(
      graph.bind_shared_clock("clock", std::make_shared<holoscan::SyntheticClock>(0)));

  const auto plan = holoscan::compile(graph);
  ASSERT_TRUE(plan.ok()) << plan.json();

  auto session = holoscan::run_async(plan);
  session.wait();

  EXPECT_EQ(session.termination(), holoscan::RunTermination::kFailed);
  EXPECT_EQ(backend->start_calls(), 1U);
  EXPECT_EQ(backend->capture_calls(), 0U);
  EXPECT_EQ(backend->stop_calls(), 0U);
  EXPECT_TRUE(std::ranges::any_of(session.diagnostics(), [kDeviceError](const auto& diagnostic) {
    return diagnostic.detail.has_value() &&
           diagnostic.detail->error.code == holoscan::ErrorCode::kFailure &&
           diagnostic.detail->error.message.find(kDeviceError) != std::string::npos;
  }));
}
