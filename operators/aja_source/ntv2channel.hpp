// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>

#include <ajantv2/includes/ntv2enums.h>

namespace holoscan::aja {

enum class AJAChannel : std::uint8_t {
  kChannel1,
  kChannel2,
  kChannel3,
  kChannel4,
  kChannel5,
  kChannel6,
  kChannel7,
  kChannel8,
};

[[nodiscard]] inline std::optional<AJAChannel> parse_aja_channel(
    std::string_view value) noexcept {
  static constexpr std::array<std::pair<std::string_view, AJAChannel>, 8> kChannels{{
      {"NTV2_CHANNEL1", AJAChannel::kChannel1},
      {"NTV2_CHANNEL2", AJAChannel::kChannel2},
      {"NTV2_CHANNEL3", AJAChannel::kChannel3},
      {"NTV2_CHANNEL4", AJAChannel::kChannel4},
      {"NTV2_CHANNEL5", AJAChannel::kChannel5},
      {"NTV2_CHANNEL6", AJAChannel::kChannel6},
      {"NTV2_CHANNEL7", AJAChannel::kChannel7},
      {"NTV2_CHANNEL8", AJAChannel::kChannel8},
  }};
  for (const auto& [name, channel] : kChannels) {
    if (value == name) {
      return channel;
    }
  }
  return std::nullopt;
}

[[nodiscard]] constexpr NTV2Channel to_ntv2_channel(AJAChannel channel) noexcept {
  return static_cast<NTV2Channel>(channel);
}

[[nodiscard]] constexpr std::string_view to_string(AJAChannel channel) noexcept {
  switch (channel) {
    case AJAChannel::kChannel1:
      return "NTV2_CHANNEL1";
    case AJAChannel::kChannel2:
      return "NTV2_CHANNEL2";
    case AJAChannel::kChannel3:
      return "NTV2_CHANNEL3";
    case AJAChannel::kChannel4:
      return "NTV2_CHANNEL4";
    case AJAChannel::kChannel5:
      return "NTV2_CHANNEL5";
    case AJAChannel::kChannel6:
      return "NTV2_CHANNEL6";
    case AJAChannel::kChannel7:
      return "NTV2_CHANNEL7";
    case AJAChannel::kChannel8:
      return "NTV2_CHANNEL8";
  }
  return "NTV2_CHANNEL_INVALID";
}

}  // namespace holoscan::aja
