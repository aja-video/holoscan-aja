// SPDX-FileCopyrightText: Copyright (c) 2022-2026 NVIDIA CORPORATION & AFFILIATES. All rights
// reserved. SPDX-License-Identifier: Apache-2.0

#include "aja_source/aja_configuration.hpp"

#include <array>
#include <cmath>
#include <utility>

namespace holoscan::aja {
namespace {

using FormatKey = std::array<std::uint32_t, 3>;

struct FormatEntry {
  FormatKey key;
  NTV2VideoFormat format;
};

constexpr std::array kProgressiveFormats{
    FormatEntry{{1280, 720, 50}, NTV2_FORMAT_720p_5000},
    FormatEntry{{1280, 720, 59}, NTV2_FORMAT_720p_5994},
    FormatEntry{{1280, 720, 60}, NTV2_FORMAT_720p_6000},
    FormatEntry{{1920, 1080, 23}, NTV2_FORMAT_1080p_2398},
    FormatEntry{{1920, 1080, 24}, NTV2_FORMAT_1080p_2400},
    FormatEntry{{1920, 1080, 25}, NTV2_FORMAT_1080p_2500},
    FormatEntry{{1920, 1080, 29}, NTV2_FORMAT_1080p_2997},
    FormatEntry{{1920, 1080, 30}, NTV2_FORMAT_1080p_3000},
    FormatEntry{{1920, 1080, 50}, NTV2_FORMAT_1080p_5000_A},
    FormatEntry{{1920, 1080, 59}, NTV2_FORMAT_1080p_5994_A},
    FormatEntry{{1920, 1080, 60}, NTV2_FORMAT_1080p_6000_A},
    FormatEntry{{3840, 2160, 23}, NTV2_FORMAT_3840x2160p_2398},
    FormatEntry{{3840, 2160, 24}, NTV2_FORMAT_3840x2160p_2400},
    FormatEntry{{3840, 2160, 25}, NTV2_FORMAT_3840x2160p_2500},
    FormatEntry{{3840, 2160, 29}, NTV2_FORMAT_3840x2160p_2997},
    FormatEntry{{3840, 2160, 30}, NTV2_FORMAT_3840x2160p_3000},
    FormatEntry{{3840, 2160, 50}, NTV2_FORMAT_3840x2160p_5000},
    FormatEntry{{3840, 2160, 59}, NTV2_FORMAT_3840x2160p_5994},
    FormatEntry{{3840, 2160, 60}, NTV2_FORMAT_3840x2160p_6000},
    FormatEntry{{4096, 2160, 23}, NTV2_FORMAT_4096x2160p_2398},
    FormatEntry{{4096, 2160, 24}, NTV2_FORMAT_4096x2160p_2400},
    FormatEntry{{4096, 2160, 25}, NTV2_FORMAT_4096x2160p_2500},
    FormatEntry{{4096, 2160, 29}, NTV2_FORMAT_4096x2160p_2997},
    FormatEntry{{4096, 2160, 30}, NTV2_FORMAT_4096x2160p_3000},
    FormatEntry{{4096, 2160, 50}, NTV2_FORMAT_4096x2160p_5000},
    FormatEntry{{4096, 2160, 59}, NTV2_FORMAT_4096x2160p_5994},
    FormatEntry{{4096, 2160, 60}, NTV2_FORMAT_4096x2160p_6000},
};

constexpr std::array kInterlacedFormats{
    FormatEntry{{1920, 1080, 50}, NTV2_FORMAT_1080i_5000},
    FormatEntry{{1920, 1080, 59}, NTV2_FORMAT_1080i_5994},
    FormatEntry{{1920, 1080, 60}, NTV2_FORMAT_1080i_6000},
};

template <std::size_t N>
[[nodiscard]] NTV2VideoFormat find_format(const std::array<FormatEntry, N>& formats,
                                          const AJASourceConfig& config) {
  const FormatKey key{config.width, config.height, config.framerate};
  for (const auto& entry : formats) {
    if (entry.key == key) {
      return entry.format;
    }
  }
  return NTV2_FORMAT_UNKNOWN;
}

[[nodiscard]] holoscan::Error invalid(std::string message) {
  return holoscan::Error{holoscan::ErrorCode::kInvalidArgument, std::move(message)};
}

}  // namespace

holoscan::expected<void, holoscan::Error> validate_config(const AJASourceConfig& config) {
  if (config.device.empty()) {
    return holoscan::make_unexpected(invalid("AJA device specifier must not be empty"));
  }
  if (config.width == 0 || config.height == 0 || config.framerate == 0) {
    return holoscan::make_unexpected(invalid("AJA width, height, and framerate must be nonzero"));
  }
  if (config.enable_overlay && config.channel == config.overlay_channel) {
    return holoscan::make_unexpected(invalid("AJA capture and overlay channels must be different"));
  }
  auto format = determine_video_format(config);
  if (!format) {
    return holoscan::make_unexpected(std::move(format).error());
  }
  return {};
}

holoscan::expected<NTV2VideoFormat, holoscan::Error> determine_video_format(
    const AJASourceConfig& config) {
  const NTV2VideoFormat format = config.interlaced ? find_format(kInterlacedFormats, config)
                                                   : find_format(kProgressiveFormats, config);
  if (format == NTV2_FORMAT_UNKNOWN) {
    return holoscan::make_unexpected(
        invalid("unsupported AJA video format: " + std::to_string(config.width) + "x" +
                std::to_string(config.height) + "@" + std::to_string(config.framerate) +
                (config.interlaced ? "i" : "p")));
  }
  return format;
}

std::chrono::nanoseconds frame_period(const AJASourceConfig& config) {
  double fps = static_cast<double>(config.framerate);
  if (config.framerate == 23) {
    fps = 23.98;
  } else if (config.framerate == 29) {
    fps = 29.97;
  } else if (config.framerate == 59) {
    fps = 59.94;
  }
  return std::chrono::nanoseconds{
      static_cast<std::chrono::nanoseconds::rep>(1'000'000'000.0 / fps)};
}

}  // namespace holoscan::aja
