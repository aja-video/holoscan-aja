// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#include "aja_source/aja_backend.hpp"

#include <cuda.h>

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Woverloaded-virtual"
#include <ajantv2/includes/ntv2card.h>
#include <ajantv2/includes/ntv2devicescanner.h>
#pragma GCC diagnostic pop
#include <ajantv2/includes/ntv2devicefeatures.h>
#include <ajantv2/includes/ntv2utils.h>
#include <fmt/format.h>

#include <holoscan/core/domain/tensor.hpp>
#include <holoscan/logger/logger.hpp>

#include "aja_source/ntv2channel.hpp"

namespace holoscan::aja {

namespace {

constexpr NTV2FrameBufferFormat kPixelFormat = NTV2_FBF_ABGR;
constexpr std::uint32_t kWarmupFrames = 5U;

[[nodiscard]] constexpr std::string_view memory_kind_name(holoscan::MemoryKind kind) noexcept {
  switch (kind) {
    case holoscan::MemoryKind::kUnknown:
      return "kUnknown";
    case holoscan::MemoryKind::kHost:
      return "kHost";
    case holoscan::MemoryKind::kPinnedHost:
      return "kPinnedHost";
    case holoscan::MemoryKind::kCudaDevice:
      return "kCudaDevice";
    case holoscan::MemoryKind::kCudaManaged:
      return "kCudaManaged";
  }
  return "invalid";
}

struct DMARegistration {
  void* data{};
  std::size_t size{};
  bool rdma{};

  friend bool operator==(const DMARegistration&, const DMARegistration&) noexcept = default;
};

struct DMARegistrationHash {
  [[nodiscard]] std::size_t operator()(const DMARegistration& registration) const noexcept {
    std::size_t result = std::hash<void*>{}(registration.data);
    result ^=
        std::hash<std::size_t>{}(registration.size) + 0x9e3779b9U + (result << 6U) + (result >> 2U);
    result ^= std::hash<bool>{}(registration.rdma) + 0x9e3779b9U + (result << 6U) + (result >> 2U);
    return result;
  }
};

[[nodiscard]] NTV2VideoFormat tsi_format(NTV2VideoFormat format) noexcept {
  switch (format) {
    case NTV2_FORMAT_3840x2160p_2400:
      return NTV2_FORMAT_4x1920x1080p_2400;
    case NTV2_FORMAT_3840x2160p_6000:
      return NTV2_FORMAT_4x1920x1080p_6000;
    case NTV2_FORMAT_4096x2160p_2400:
      return NTV2_FORMAT_4x2048x1080p_2400;
    case NTV2_FORMAT_4096x2160p_6000:
      return NTV2_FORMAT_4x2048x1080p_6000;
    default:
      return NTV2_FORMAT_UNKNOWN;
  }
}

class AJABackend final : public IAJABackend {
 public:
  [[nodiscard]] holoscan::expected<void, holoscan::Error> start(
      const AJASourceConfig& config) override {
    stop();
    config_ = config;
    channel_ = to_ntv2_channel(config.channel);
    overlay_channel_ = to_ntv2_channel(config.overlay_channel);

    auto format = determine_video_format(config);
    if (!format) {
      return holoscan::make_unexpected(device_error(format.error().message, format.error().code));
    }
    video_format_ = *format;

    if (config.rdma || (config.enable_overlay && config.overlay_rdma)) {
      if (auto supported = validate_rdma_device(); !supported) {
        return supported;
      }
    }

    if (!CNTV2DeviceScanner::GetFirstDeviceFromArgument(config.device, device_)) {
      return holoscan::make_unexpected(device_error("device was not found"));
    }
    opened_ = true;
    const auto fail = [this](std::string detail) -> holoscan::expected<void, holoscan::Error> {
      auto error = device_error(std::move(detail));
      stop();
      return holoscan::make_unexpected(std::move(error));
    };

    if (!device_.IsDeviceReady(false)) {
      return fail("device is not ready");
    }
    device_id_ = device_.GetDeviceID();
    if (!NTV2DeviceCanDoVideoFormat(device_id_, video_format_)) {
      return fail("requested video format is not supported");
    }
    if (!NTV2DeviceCanDoFrameBufferFormat(device_id_, kPixelFormat)) {
      return fail("RGBA frame-buffer format is not supported");
    }
    if (!NTV2DeviceCanDoCapture(device_id_)) {
      return fail("video capture is not supported");
    }
    if (!NTV2_IS_VALID_CHANNEL(channel_)) {
      return fail(fmt::format("capture channel {} is invalid", static_cast<int>(channel_) + 1));
    }
    if (config.enable_overlay) {
      if (!NTV2_IS_VALID_CHANNEL(overlay_channel_)) {
        return fail(
            fmt::format("overlay channel {} is invalid", static_cast<int>(overlay_channel_) + 1));
      }
      if (NTV2DeviceGetNumVideoChannels(device_id_) < 2 ||
          NTV2DeviceGetNumFrameStores(device_id_) < 2) {
        return fail("overlay requires at least two video channels and frame stores");
      }
      if (NTV2DeviceGetNumMixers(device_id_) < 1) {
        return fail("hardware mixing is not supported");
      }
      if (!NTV2DeviceHasBiDirectionalSDI(device_id_)) {
        return fail("overlay requires bidirectional SDI");
      }
    }

    const std::uint8_t hdmi_inputs = NTV2DeviceGetNumHDMIVideoInputs(device_id_);
    NTV2InputSourceKinds input_kind = NTV2_INPUTSOURCES_SDI;
    if (hdmi_inputs > 1U || (hdmi_inputs == 1U && channel_ == NTV2_CHANNEL3)) {
      if (hdmi_inputs == 1U) {
        channel_ = NTV2_CHANNEL1;
      }
      input_kind = NTV2_INPUTSOURCES_HDMI;
      const NTV2VideoFormat converted = tsi_format(video_format_);
      if (converted != NTV2_FORMAT_UNKNOWN) {
        video_format_ = converted;
        use_tsi_ = true;
      }
    }
    const NTV2InputSource input_source = ::NTV2ChannelToInputSource(channel_, input_kind);
    const NTV2Channel tsi_channel = static_cast<NTV2Channel>(static_cast<int>(channel_) + 1);

    bool input_is_rgb = false;
    if (input_kind == NTV2_INPUTSOURCES_HDMI) {
      NTV2LHIHDMIColorSpace color_space{};
      if (!device_.GetHDMIInputColor(color_space, channel_)) {
        return fail("failed to query HDMI input color space");
      }
      input_is_rgb = color_space == NTV2_LHIHDMIColorSpaceRGB;
    }

    if (!device_.ClearRouting() || !device_.EnableChannel(channel_) ||
        !device_.SetMode(channel_, NTV2_MODE_CAPTURE)) {
      return fail("failed to initialize capture channel");
    }
    if (use_tsi_ &&
        (!device_.SetTsiFrameEnable(true, channel_) || !device_.EnableChannel(tsi_channel))) {
      return fail("failed to enable TSI capture channels");
    }
    if (NTV2DeviceHasBiDirectionalSDI(device_id_) && NTV2_INPUT_SOURCE_IS_SDI(input_source) &&
        !device_.SetSDITransmitEnable(channel_, false)) {
      return fail("failed to configure SDI channel for capture");
    }
    if (!device_.SetVideoFormat(video_format_, false, false, channel_) ||
        !device_.SetFrameBufferFormat(channel_, kPixelFormat) ||
        (use_tsi_ && !device_.SetFrameBufferFormat(tsi_channel, kPixelFormat)) ||
        !device_.EnableInputInterrupt(channel_) || !device_.SubscribeInputVerticalEvent(channel_)) {
      return fail("failed to configure capture format or interrupts");
    }
    subscribed_ = true;

    const NTV2OutputXptID input_output =
        GetInputSourceOutputXpt(input_source, false, input_is_rgb, 0);
    const NTV2InputXptID framebuffer_input = GetFrameBufferInputXptFromChannel(channel_);
    if (use_tsi_) {
      if (!setup_tsi_routing(input_is_rgb)) {
        return fail("failed to configure TSI routing");
      }
    } else if (!input_is_rgb) {
      if (NTV2DeviceGetNumCSCs(device_id_) <= static_cast<int>(channel_)) {
        return fail("no color-space converter is available for capture channel");
      }
      if (!device_.Connect(framebuffer_input, GetCSCOutputXptFromChannel(channel_, false, true)) ||
          !device_.Connect(GetCSCInputXptFromChannel(channel_), input_output)) {
        return fail("failed to configure capture color-space conversion");
      }
    } else if (!device_.Connect(framebuffer_input, input_output)) {
      return fail("failed to route RGB capture input");
    }

    if (config.enable_overlay && !setup_overlay(input_output)) {
      return fail("failed to configure overlay output and mixer");
    }

    frame_size_ = GetVideoWriteSize(video_format_, kPixelFormat);
    if (frame_size_ == 0U) {
      return fail("calculated DMA frame size is zero");
    }
    current_capture_frame_ = 0U;
    if (!device_.SetInputFrame(channel_, current_capture_frame_) ||
        !device_.WaitForInputVerticalInterrupt(channel_, kWarmupFrames)) {
      return fail("failed while waiting for the input video signal");
    }
    started_ = true;
    return {};
  }

  [[nodiscard]] holoscan::expected<void, holoscan::Error> capture(AJABuffer destination) override {
    if (!started_) {
      return holoscan::make_unexpected(
          device_error("backend is not started", holoscan::ErrorCode::kNotReady));
    }
    if (auto valid = validate_buffer(destination, config_.rdma, "capture", "rdma"); !valid) {
      return valid;
    }
    if (auto locked = lock_buffer(destination, config_.rdma, "capture"); !locked) {
      return locked;
    }

    const std::uint32_t next_frame = (current_capture_frame_ + 1U) % 2U;
    if (!device_.SetInputFrame(channel_, next_frame)) {
      return holoscan::make_unexpected(device_error("failed to select the next capture frame"));
    }
    if (!device_.WaitForInputFieldID(NTV2_FIELD0, channel_)) {
      return holoscan::make_unexpected(device_error("failed waiting for the next input field"));
    }
    if (!device_.DMAReadFrame(current_capture_frame_, static_cast<ULWord*>(destination.data),
                              static_cast<ULWord>(frame_size_))) {
      return holoscan::make_unexpected(device_error("DMAReadFrame failed"));
    }
    current_capture_frame_ = next_frame;
    return {};
  }

  [[nodiscard]] holoscan::expected<void, holoscan::Error> present_overlay(
      const holoscan::schema::ImageT& image) override {
    if (!started_) {
      return holoscan::make_unexpected(
          device_error("backend is not started", holoscan::ErrorCode::kNotReady));
    }
    if (!config_.enable_overlay) {
      return holoscan::make_unexpected(
          device_error("overlay is disabled", holoscan::ErrorCode::kInvalidArgument));
    }
    if (!image.data || image.width != static_cast<std::int32_t>(config_.width) ||
        image.height != static_cast<std::int32_t>(config_.height) ||
        image.encoding != holoscan::schema::ImageEncoding_RGBA8) {
      return holoscan::make_unexpected(
          device_error("overlay image must match configured RGBA8 dimensions",
                       holoscan::ErrorCode::kInvalidArgument));
    }
    const DLDataType dtype = image.data->dtype();
    if (dtype.code != kDLUInt || dtype.bits != 8U || dtype.lanes != 1U) {
      return holoscan::make_unexpected(device_error("overlay tensor dtype must be uint8",
                                                    holoscan::ErrorCode::kInvalidArgument));
    }
    const auto shape = image.data->shape();
    if (shape.size() != 3U || shape[0] != static_cast<std::int64_t>(config_.height) ||
        shape[1] != static_cast<std::int64_t>(config_.width) || shape[2] != 4) {
      return holoscan::make_unexpected(
          device_error("overlay tensor shape must be [height, width, 4]",
                       holoscan::ErrorCode::kInvalidArgument));
    }
    if (!image.data->is_contiguous()) {
      return holoscan::make_unexpected(
          device_error("overlay tensor must have contiguous row-major strides",
                       holoscan::ErrorCode::kInvalidArgument));
    }
    const DLDevice device = image.data->device();
    // DLPack identifies CPU versus CUDA address spaces but cannot distinguish pageable from
    // pinned CPU memory. CUDA managed storage is device-visible and follows the RDMA path.
    const holoscan::MemoryKind kind =
        device.device_type == kDLCUDAManaged
            ? holoscan::MemoryKind::kCudaManaged
            : (device.device_type == kDLCUDA ? holoscan::MemoryKind::kCudaDevice
                                             : holoscan::MemoryKind::kHost);
    AJABuffer buffer{.data = const_cast<void*>(image.data->data()),
                     .size = static_cast<std::size_t>(image.data->nbytes()),
                     .memory_kind = kind};
    if (auto valid = validate_buffer(buffer, config_.overlay_rdma, "overlay", "overlay_rdma");
        !valid) {
      return valid;
    }
    if (auto locked = lock_buffer(buffer, config_.overlay_rdma, "overlay"); !locked) {
      return locked;
    }

    current_overlay_frame_ = ((current_overlay_frame_ + 1U) % 2U) + 2U;
    if (!device_.DMAWriteFrame(current_overlay_frame_, static_cast<const ULWord*>(buffer.data),
                               static_cast<ULWord>(frame_size_)) ||
        !device_.SetOutputFrame(overlay_channel_, current_overlay_frame_) ||
        !device_.SetMixerMode(0, NTV2MIXERMODE_MIX)) {
      return holoscan::make_unexpected(device_error("failed to present overlay frame"));
    }
    return {};
  }

  void stop() noexcept override {
    if (opened_) {
      if (subscribed_ && !device_.UnsubscribeInputVerticalEvent(channel_)) {
        HOLOSCAN_LOG_WARN("AJA device '{}': failed to unsubscribe input event", config_.device);
      }
      if (!registered_buffers_.empty() && !device_.DMABufferUnlockAll()) {
        HOLOSCAN_LOG_WARN("AJA device '{}': failed to unlock DMA buffers", config_.device);
      }
      if (config_.enable_overlay && !device_.SetMixerMode(0, NTV2MIXERMODE_FOREGROUND_OFF)) {
        HOLOSCAN_LOG_WARN("AJA device '{}': failed to disable overlay mixer", config_.device);
      }
      if (!device_.Close()) {
        HOLOSCAN_LOG_WARN("AJA device '{}': failed to close device", config_.device);
      }
    }
    registered_buffers_.clear();
    subscribed_ = false;
    started_ = false;
    opened_ = false;
    use_tsi_ = false;
    frame_size_ = 0U;
  }

 private:
  [[nodiscard]] holoscan::Error device_error(
      std::string detail, holoscan::ErrorCode code = holoscan::ErrorCode::kFailure) const {
    return holoscan::Error{code, fmt::format("AJA device '{}': {}", config_.device, detail)};
  }

  [[nodiscard]] holoscan::expected<void, holoscan::Error> validate_rdma_device() const {
    CUresult result = cuInit(0);
    if (result != CUDA_SUCCESS) {
      return holoscan::make_unexpected(device_error(
          fmt::format("failed to initialize CUDA for RDMA (error {})", static_cast<int>(result))));
    }
    CUdevice device{};
    result = cuDeviceGet(&device, 0);
    if (result != CUDA_SUCCESS) {
      return holoscan::make_unexpected(device_error(fmt::format(
          "failed to query CUDA device 0 for RDMA (error {})", static_cast<int>(result))));
    }
    int integrated = 0;
    result = cuDeviceGetAttribute(&integrated, CU_DEVICE_ATTRIBUTE_INTEGRATED, device);
    if (result != CUDA_SUCCESS) {
      return holoscan::make_unexpected(device_error(fmt::format(
          "failed to query integrated-GPU status (error {})", static_cast<int>(result))));
    }
    if (integrated != 0) {
      return holoscan::make_unexpected(device_error(
          "RDMA on an integrated GPU requires mapped host memory, which cannot be provided by "
          "the HSDK-owned CUDA-device tensor pool",
          holoscan::ErrorCode::kNotSupported));
    }
    return {};
  }

  [[nodiscard]] bool setup_tsi_routing(bool input_is_rgb) {
    if (!input_is_rgb && NTV2DeviceGetNumCSCs(device_id_) < 4) {
      return false;
    }
    if (!device_.Connect(NTV2_XptFrameBuffer1Input, NTV2_Xpt425Mux1ARGB) ||
        !device_.Connect(NTV2_XptFrameBuffer1DS2Input, NTV2_Xpt425Mux1BRGB) ||
        !device_.Connect(NTV2_XptFrameBuffer2Input, NTV2_Xpt425Mux2ARGB) ||
        !device_.Connect(NTV2_XptFrameBuffer2DS2Input, NTV2_Xpt425Mux2BRGB)) {
      return false;
    }
    if (input_is_rgb) {
      return device_.Connect(NTV2_Xpt425Mux1AInput, NTV2_XptHDMIIn1RGB) &&
             device_.Connect(NTV2_Xpt425Mux1BInput, NTV2_XptHDMIIn1Q2RGB) &&
             device_.Connect(NTV2_Xpt425Mux2AInput, NTV2_XptHDMIIn1Q3RGB) &&
             device_.Connect(NTV2_Xpt425Mux2BInput, NTV2_XptHDMIIn1Q4RGB);
    }
    return device_.Connect(NTV2_Xpt425Mux1AInput, NTV2_XptCSC1VidRGB) &&
           device_.Connect(NTV2_Xpt425Mux1BInput, NTV2_XptCSC2VidRGB) &&
           device_.Connect(NTV2_Xpt425Mux2AInput, NTV2_XptCSC3VidRGB) &&
           device_.Connect(NTV2_Xpt425Mux2BInput, NTV2_XptCSC4VidRGB) &&
           device_.Connect(NTV2_XptCSC1VidInput, NTV2_XptHDMIIn1) &&
           device_.Connect(NTV2_XptCSC2VidInput, NTV2_XptHDMIIn1Q2) &&
           device_.Connect(NTV2_XptCSC3VidInput, NTV2_XptHDMIIn1Q3) &&
           device_.Connect(NTV2_XptCSC4VidInput, NTV2_XptHDMIIn1Q4);
  }

  [[nodiscard]] bool setup_overlay(NTV2OutputXptID input_output) {
    if (!device_.SetReference(NTV2_REFERENCE_INPUT1) ||
        !device_.SetMode(overlay_channel_, NTV2_MODE_DISPLAY) ||
        !device_.SetSDITransmitEnable(overlay_channel_, true) ||
        !device_.SetVideoFormat(video_format_, false, false, overlay_channel_) ||
        !device_.SetFrameBufferFormat(overlay_channel_, kPixelFormat) ||
        !device_.SetMixerFGInputControl(0, NTV2MIXERINPUTCONTROL_SHAPED) ||
        !device_.SetMixerBGInputControl(0, NTV2MIXERINPUTCONTROL_FULLRASTER) ||
        !device_.SetMixerCoefficient(0, 0x10000) || !device_.SetMixerFGMatteEnabled(0, false) ||
        !device_.SetMixerBGMatteEnabled(0, false)) {
      return false;
    }
    const NTV2OutputDestination output = ::NTV2ChannelToOutputDestination(overlay_channel_);
    if (!device_.Connect(GetCSCInputXptFromChannel(overlay_channel_),
                         GetFrameBufferOutputXptFromChannel(overlay_channel_, true)) ||
        !device_.Connect(NTV2_XptMixer1FGVidInput,
                         GetCSCOutputXptFromChannel(overlay_channel_, false)) ||
        !device_.Connect(NTV2_XptMixer1FGKeyInput,
                         GetCSCOutputXptFromChannel(overlay_channel_, true)) ||
        !device_.Connect(NTV2_XptMixer1BGVidInput, input_output) ||
        !device_.Connect(GetOutputDestInputXpt(output), NTV2_XptMixer1VidYUV)) {
      return false;
    }
    current_overlay_frame_ = 2U;
    return device_.SetOutputFrame(overlay_channel_, current_overlay_frame_);
  }

  [[nodiscard]] holoscan::expected<void, holoscan::Error> validate_buffer(
      AJABuffer buffer, bool rdma, const char* purpose, const char* config_parameter) const {
    if (buffer.data == nullptr || buffer.size < frame_size_) {
      return holoscan::make_unexpected(device_error(
          fmt::format("{} buffer is null or smaller than {} bytes", purpose, frame_size_),
          holoscan::ErrorCode::kInvalidArgument));
    }
    const bool is_device = buffer.memory_kind == holoscan::MemoryKind::kCudaDevice ||
                           buffer.memory_kind == holoscan::MemoryKind::kCudaManaged;
    const bool is_host = buffer.memory_kind == holoscan::MemoryKind::kHost ||
                         buffer.memory_kind == holoscan::MemoryKind::kPinnedHost;
    if ((rdma && !is_device) || (!rdma && !is_host)) {
      return holoscan::make_unexpected(device_error(
          fmt::format("{} buffer storage mismatch for config parameter '{}': expected {}, "
                      "actual {}",
                      purpose, config_parameter,
                      rdma ? "kCudaDevice or kCudaManaged" : "kHost or kPinnedHost",
                      memory_kind_name(buffer.memory_kind)),
          holoscan::ErrorCode::kInvalidArgument));
    }
    return {};
  }

  [[nodiscard]] holoscan::expected<void, holoscan::Error> lock_buffer(AJABuffer buffer, bool rdma,
                                                                      const char* purpose) {
    const DMARegistration registration{.data = buffer.data, .size = buffer.size, .rdma = rdma};
    if (registered_buffers_.contains(registration)) {
      return {};
    }
    if (rdma) {
      CUcontext owner_context{};
      CUresult result = cuPointerGetAttribute(&owner_context, CU_POINTER_ATTRIBUTE_CONTEXT,
                                              reinterpret_cast<CUdeviceptr>(buffer.data));
      if (result != CUDA_SUCCESS || owner_context == nullptr) {
        return holoscan::make_unexpected(
            device_error(fmt::format("failed to query CUDA context for {} buffer (error {})",
                                     purpose, static_cast<int>(result))));
      }
      CUcontext previous_context{};
      result = cuCtxGetCurrent(&previous_context);
      if (result != CUDA_SUCCESS) {
        return holoscan::make_unexpected(device_error(fmt::format(
            "failed to query current CUDA context (error {})", static_cast<int>(result))));
      }
      const bool switch_context = previous_context != owner_context;
      if (switch_context) {
        result = cuCtxSetCurrent(owner_context);
        if (result != CUDA_SUCCESS) {
          return holoscan::make_unexpected(
              device_error(fmt::format("failed to activate CUDA context for {} buffer (error {})",
                                       purpose, static_cast<int>(result))));
        }
      }
      unsigned int sync_memops = 1U;
      const CUresult attribute_result =
          cuPointerSetAttribute(&sync_memops, CU_POINTER_ATTRIBUTE_SYNC_MEMOPS,
                                reinterpret_cast<CUdeviceptr>(buffer.data));
      const CUresult restore_result =
          switch_context ? cuCtxSetCurrent(previous_context) : CUDA_SUCCESS;
      if (attribute_result != CUDA_SUCCESS && restore_result != CUDA_SUCCESS) {
        return holoscan::make_unexpected(device_error(fmt::format(
            "failed to set CUDA SYNC_MEMOPS for {} buffer (error {}) and restore its previous "
            "CUDA context (error {})",
            purpose, static_cast<int>(attribute_result), static_cast<int>(restore_result))));
      }
      if (attribute_result != CUDA_SUCCESS) {
        return holoscan::make_unexpected(
            device_error(fmt::format("failed to set CUDA SYNC_MEMOPS for {} buffer (error {})",
                                     purpose, static_cast<int>(attribute_result))));
      }
      if (restore_result != CUDA_SUCCESS) {
        return holoscan::make_unexpected(
            device_error(fmt::format("failed to restore CUDA context after registering {} buffer "
                                     "(error {})",
                                     purpose, static_cast<int>(restore_result))));
      }
    }
    if (!device_.DMABufferLock(static_cast<const ULWord*>(buffer.data),
                               static_cast<ULWord>(buffer.size), true, rdma)) {
      return holoscan::make_unexpected(
          device_error(fmt::format("failed to register {} buffer for DMA", purpose)));
    }
    registered_buffers_.insert(registration);
    return {};
  }

  AJASourceConfig config_{};
  CNTV2Card device_;
  NTV2DeviceID device_id_{DEVICE_ID_NOTFOUND};
  NTV2VideoFormat video_format_{NTV2_FORMAT_UNKNOWN};
  NTV2Channel channel_{NTV2_CHANNEL1};
  NTV2Channel overlay_channel_{NTV2_CHANNEL2};
  std::size_t frame_size_{};
  std::uint32_t current_capture_frame_{};
  std::uint32_t current_overlay_frame_{2U};
  std::unordered_set<DMARegistration, DMARegistrationHash> registered_buffers_;
  bool opened_{};
  bool subscribed_{};
  bool started_{};
  bool use_tsi_{};
};

}  // namespace

std::shared_ptr<IAJABackend> make_aja_backend() { return std::make_shared<AJABackend>(); }

}  // namespace holoscan::aja
