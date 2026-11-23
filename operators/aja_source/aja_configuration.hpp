// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <ajantv2/includes/ntv2enums.h>

#include <chrono>
#include <cstdint>
#include <holoscan/core/errors.hpp>
#include <holoscan/core/expected.hpp>
#include <holoscan/core/parameter_schema.hpp>
#include <string>

#include "aja_source/ntv2channel.hpp"

namespace holoscan::aja {

struct AJASourceConfig {
  std::string device{"0"};
  AJAChannel channel{AJAChannel::kChannel1};
  std::uint32_t width{1920};
  std::uint32_t height{1080};
  std::uint32_t framerate{60};
  bool interlaced{false};
  bool rdma{false};
  bool enable_overlay{false};
  AJAChannel overlay_channel{AJAChannel::kChannel2};
  bool overlay_rdma{false};
  std::uint64_t frame_limit{0};
};

HOLOSCAN_PARAM_SCHEMA(
    AJASourceConfig, holoscan::param_schema("holoscan.aja.AJASourceConfig", 1),
    holoscan::field<&AJASourceConfig::device>("device")
        .encoding(holoscan::ParamStringEncoding::kUtf8)
        .max_utf8_bytes(128),
    holoscan::field<&AJASourceConfig::channel>("channel").enum_values(
        {holoscan::param_enum_value("NTV2_CHANNEL1", AJAChannel::kChannel1),
         holoscan::param_enum_value("NTV2_CHANNEL2", AJAChannel::kChannel2),
         holoscan::param_enum_value("NTV2_CHANNEL3", AJAChannel::kChannel3),
         holoscan::param_enum_value("NTV2_CHANNEL4", AJAChannel::kChannel4),
         holoscan::param_enum_value("NTV2_CHANNEL5", AJAChannel::kChannel5),
         holoscan::param_enum_value("NTV2_CHANNEL6", AJAChannel::kChannel6),
         holoscan::param_enum_value("NTV2_CHANNEL7", AJAChannel::kChannel7),
         holoscan::param_enum_value("NTV2_CHANNEL8", AJAChannel::kChannel8)}),
    holoscan::field<&AJASourceConfig::width>("width").range(1U, 4096U).recompile_required(),
    holoscan::field<&AJASourceConfig::height>("height").range(1U, 2160U).recompile_required(),
    holoscan::field<&AJASourceConfig::framerate>("framerate").range(1U, 60U),
    holoscan::field<&AJASourceConfig::interlaced>("interlaced"),
    holoscan::field<&AJASourceConfig::rdma>("rdma").recompile_required(),
    holoscan::field<&AJASourceConfig::enable_overlay>("enable_overlay"),
    holoscan::field<&AJASourceConfig::overlay_channel>("overlay_channel")
        .enum_values({holoscan::param_enum_value("NTV2_CHANNEL1", AJAChannel::kChannel1),
                      holoscan::param_enum_value("NTV2_CHANNEL2", AJAChannel::kChannel2),
                      holoscan::param_enum_value("NTV2_CHANNEL3", AJAChannel::kChannel3),
                      holoscan::param_enum_value("NTV2_CHANNEL4", AJAChannel::kChannel4),
                      holoscan::param_enum_value("NTV2_CHANNEL5", AJAChannel::kChannel5),
                      holoscan::param_enum_value("NTV2_CHANNEL6", AJAChannel::kChannel6),
                      holoscan::param_enum_value("NTV2_CHANNEL7", AJAChannel::kChannel7),
                      holoscan::param_enum_value("NTV2_CHANNEL8", AJAChannel::kChannel8)}),
    holoscan::field<&AJASourceConfig::overlay_rdma>("overlay_rdma"),
    holoscan::field<&AJASourceConfig::frame_limit>("frame_limit"));

[[nodiscard]] holoscan::expected<void, holoscan::Error> validate_config(
    const AJASourceConfig& config);

[[nodiscard]] holoscan::expected<NTV2VideoFormat, holoscan::Error> determine_video_format(
    const AJASourceConfig& config);

[[nodiscard]] std::chrono::nanoseconds frame_period(const AJASourceConfig& config);

}  // namespace holoscan::aja
