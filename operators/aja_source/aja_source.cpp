// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#include "aja_source/aja_source.hpp"

#include <cuda_runtime_api.h>
#include <fmt/format.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <holoscan/core/payload_options.hpp>
#include <holoscan/core/schema_identity.hpp>
#include <holoscan/core/tensor_contract.hpp>
#include <holoscan/core/tensor_output_loan.hpp>
#include <utility>

namespace holoscan::aja {

namespace {

constexpr DLDataType kRgba8Dtype{kDLUInt, 8U, 1U};
constexpr std::size_t kMaximumImageBytes = 4096U * 2160U * 4U;

[[nodiscard]] holoscan::TensorOutputSpec image_output_spec() {
  return holoscan::TensorOutputSpec{
      .representation = {.memory_kind = {}, .dtype = kRgba8Dtype, .rank = 3U, .strides = {}},
      .bounds = holoscan::tensor_bounds(kMaximumImageBytes),
      .storage = holoscan::TensorOutputStorage::kRuntimePool,
      .transfer = {}};
}

[[nodiscard]] holoscan::PayloadOptions image_payload_options() {
  return holoscan::PayloadOptions{.schema = holoscan::schema_identity<holoscan::schema::ImageT>(),
                                  .max_inline_bytes = {},
                                  .max_tensor_byte_span = {}};
}

[[nodiscard]] holoscan::expected<void, holoscan::Error> synchronize_dma_stream(
    holoscan::ExecutionContext& context, const char* operation) {
  const auto stream = context.cuda_stream();
  if (stream.get() == nullptr) {
    return holoscan::make_unexpected(
        holoscan::Error{holoscan::ErrorCode::kNotReady,
                        fmt::format("CUDA stream is unavailable for AJA {} DMA", operation)});
  }
  const cudaError_t result = cudaStreamSynchronize(stream.get());
  if (result != cudaSuccess) {
    return holoscan::make_unexpected(
        holoscan::Error{holoscan::ErrorCode::kFailure,
                        fmt::format("failed to synchronize CUDA stream before AJA {} DMA: {}",
                                    operation, cudaGetErrorString(result))});
  }
  return {};
}

}  // namespace

AJASourceOp::AJASourceOp(std::shared_ptr<IAJABackend> backend) : backend_(std::move(backend)) {}

void AJASourceOp::setup(holoscan::OperatorSpec& spec) {
  auto& video_output = spec.output(video_buffer_output, "video_buffer_output");
  video_output.tensor_field(holoscan::schema::ImageTensorFields::data)
      .produces_tensor(
          image_output_spec(),
          holoscan::TensorOutputDerivations{
              .max_byte_span = {},
              .memory_kind = holoscan::parameter_memory_kind(
                  holoscan::param_ref<&AJASourceConfig::rdma>(),
                  {holoscan::memory_kind_case(false, holoscan::MemoryKind::kHost),
                   holoscan::memory_kind_case(true, holoscan::MemoryKind::kCudaDevice)})});
  // HSDK 5 supports parameter-derived memory kind only for output pool allocations. Keep the
  // optional input otherwise constrained and let AJABackend reject a storage/config mismatch
  // before registration or DMA.
  spec.input(overlay_buffer_input, "overlay_buffer_input")
      .optional()
      .expects_tensor(
          holoscan::TensorInputSpec{
              .representation = {.memory_kind = {}, .dtype = kRgba8Dtype, .rank = 3U, .strides = {}},
              .bounds = holoscan::tensor_bounds(kMaximumImageBytes),
              .memory_conversion = {}})
      .payload_options(image_payload_options());
  auto overlay_spec = image_output_spec();
  // This output intentionally remains host-backed: it bootstraps a CPU renderer feedback loop
  // even when no overlay input exists. It is renderer workspace, not the buffer registered for
  // AJA DMA; overlay_rdma applies only to the returned overlay input.
  overlay_spec.representation.memory_kind = holoscan::MemoryKind::kHost;
  spec.output(overlay_buffer_output, "overlay_buffer_output")
      .produces_tensor(overlay_spec)
      .payload_options(image_payload_options());
}

holoscan::Contract AJASourceOp::contract() const {
  holoscan::Contract result;
  result.trigger(holoscan::OnClock{.period = frame_period(params())})
      .input(overlay_buffer_input, holoscan::Exact{})
      .on_missing(overlay_buffer_input, holoscan::SafeDefault{});
  if (params().frame_limit != 0U) {
    result.complete_after(holoscan::ComputeCalls{.limit = params().frame_limit});
  }
  return result;
}

void AJASourceOp::start() {
  if (!backend_) {
    throw holoscan::RuntimeError{holoscan::ErrorCode::kInvalidArgument,
                                 "AJASourceOp backend is null"};
  }
  if (auto valid = validate_config(params()); !valid) {
    throw holoscan::RuntimeError{valid.error()};
  }
  if (auto started = backend_->start(params()); !started) {
    throw holoscan::RuntimeError{started.error()};
  }
}

holoscan::expected<void, holoscan::Error> AJASourceOp::compute(
    holoscan::ExecutionContext& context) {
  const auto& config = context.params<AJASourceConfig>();
  const std::array<std::int64_t, 3> shape{static_cast<std::int64_t>(config.height),
                                          static_cast<std::int64_t>(config.width), 4};

  if (config.enable_overlay) {
    // This host-backed loan is the feedback bootstrap. It is emitted every tick even when the
    // optional input is missing, allowing a downstream renderer to return the next overlay frame.
    auto overlay_loan = overlay_buffer_output.allocate_tensor(
        holoscan::TensorLoanRequest{.shape = shape, .dtype = kRgba8Dtype});
    if (!overlay_loan) {
      return holoscan::make_unexpected(std::move(overlay_loan).error());
    }
    auto cleared = overlay_loan->write_host_and_commit(
        [](const auto& writer) { std::memset(writer.data(), 0, writer.byte_size()); });
    if (!cleared) {
      return cleared;
    }
    holoscan::schema::ImageT overlay_descriptor{};
    overlay_descriptor.width = static_cast<std::int32_t>(config.width);
    overlay_descriptor.height = static_cast<std::int32_t>(config.height);
    overlay_descriptor.encoding = holoscan::schema::ImageEncoding_RGBA8;
    overlay_descriptor.color_space = holoscan::schema::ColorSpace_UNSPECIFIED;
    if (auto emitted = overlay_buffer_output.emit_tensor(
            std::move(*overlay_loan), overlay_descriptor,
            holoscan::EmitOptions{.capture_time = context.activation_time()});
        !emitted) {
      return emitted;
    }

    if (!overlay_buffer_input.is_missing()) {
      auto overlay = overlay_buffer_input.receive();
      if (!overlay) {
        return holoscan::make_unexpected(std::move(overlay).error());
      }
      if (config.overlay_rdma) {
        if (auto synchronized = synchronize_dma_stream(context, "overlay"); !synchronized) {
          return synchronized;
        }
      }
      if (auto presented = backend_->present_overlay(overlay->data); !presented) {
        return presented;
      }
    }
  }

  auto loan = video_buffer_output.allocate_tensor(
      holoscan::TensorLoanRequest{.shape = shape, .dtype = kRgba8Dtype});
  if (!loan) {
    return holoscan::make_unexpected(std::move(loan).error());
  }
  const holoscan::MemoryKind memory_kind = loan->memory_kind();
  auto writer = config.rdma ? loan->write(context.cuda_stream()) : loan->write_host();
  if (!writer) {
    return holoscan::make_unexpected(std::move(writer).error());
  }
  if (config.rdma) {
    if (auto synchronized = synchronize_dma_stream(context, "capture"); !synchronized) {
      return synchronized;
    }
  }
  if (auto captured = backend_->capture(AJABuffer{
          .data = writer->data(), .size = writer->byte_size(), .memory_kind = memory_kind});
      !captured) {
    return captured;
  }
  // DMAReadFrame is host-synchronous. Committing only after it returns orders publication after
  // the device write; the checked pre-sync ensures earlier work on this allocation has completed.
  if (auto committed = std::move(*writer).commit(); !committed) {
    return committed;
  }

  holoscan::schema::ImageT descriptor{};
  descriptor.width = static_cast<std::int32_t>(config.width);
  descriptor.height = static_cast<std::int32_t>(config.height);
  descriptor.encoding = holoscan::schema::ImageEncoding_RGBA8;
  descriptor.color_space = holoscan::schema::ColorSpace_UNSPECIFIED;
  return video_buffer_output.emit_tensor(
      std::move(*loan), descriptor,
      holoscan::EmitOptions{.capture_time = context.activation_time()});
}

void AJASourceOp::stop() {
  if (backend_) {
    backend_->stop();
  }
}

}  // namespace holoscan::aja
