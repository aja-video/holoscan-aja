// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include <holoscan/core/expected.hpp>

#include <aja_source/aja_configuration.hpp>

namespace holoscan::aja::app {

struct Arguments {
  AJASourceConfig source;
  std::uint64_t frames{0};
  std::uint32_t window_width{1920};
  std::uint32_t window_height{1080};
  int cuda_device{0};
  bool help{false};
};

namespace detail {

template <typename T>
[[nodiscard]] bool parse_nonnegative(std::string_view text, T& value) noexcept {
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  return error == std::errc{} && end == text.data() + text.size();
}

template <typename T>
[[nodiscard]] bool parse_positive(std::string_view text, T& value) noexcept {
  return parse_nonnegative(text, value) && value > T{0};
}

[[nodiscard]] inline holoscan::unexpected<std::string> invalid(std::string message) {
  return holoscan::make_unexpected(std::move(message));
}

}  // namespace detail

// --frames is intentionally kept separate from AJASourceConfig::frame_limit. AJASourceOp's
// complete_after contract is rejected by HSDK 5 when its optional overlay input is present; the
// application counts emitted frames and stops its RunSession instead.
using ParseResult = holoscan::expected<Arguments, std::string>;

[[nodiscard]] inline ParseResult parse_arguments(std::span<const std::string_view> arguments) {
  if (arguments.size() == 1U && arguments.front() == "--help") {
    Arguments help;
    help.help = true;
    return help;
  }

  Arguments result;
  bool overlay_option_seen = false;
  for (std::size_t index = 0; index < arguments.size(); ++index) {
    const std::string_view option = arguments[index];
    const auto next_value = [&]() -> std::optional<std::string_view> {
      if (index + 1U >= arguments.size()) {
        return std::nullopt;
      }
      return arguments[++index];
    };

    if (option == "--interlaced") {
      result.source.interlaced = true;
    } else if (option == "--rdma") {
      result.source.rdma = true;
    } else if (option == "--enable-overlay") {
      result.source.enable_overlay = true;
    } else if (option == "--overlay-rdma") {
      result.source.overlay_rdma = true;
      overlay_option_seen = true;
    } else if (option == "--device") {
      const auto value = next_value();
      if (!value || value->empty()) {
        return detail::invalid("--device requires a nonempty value");
      }
      result.source.device = *value;
    } else if (option == "--channel" || option == "--overlay-channel") {
      const auto value = next_value();
      const auto channel = value ? parse_aja_channel(*value) : std::nullopt;
      if (!channel) {
        return detail::invalid(std::string{option} + " requires NTV2_CHANNEL1..8");
      }
      if (option == "--channel") {
        result.source.channel = *channel;
      } else {
        result.source.overlay_channel = *channel;
        overlay_option_seen = true;
      }
    } else if (option == "--width" || option == "--height" || option == "--framerate" ||
               option == "--window-width" || option == "--window-height") {
      const auto value = next_value();
      std::uint32_t parsed{};
      if (!value || !detail::parse_positive(*value, parsed)) {
        return detail::invalid(std::string{option} + " requires a positive integer");
      }
      if (option == "--width") {
        result.source.width = parsed;
      } else if (option == "--height") {
        result.source.height = parsed;
      } else if (option == "--framerate") {
        result.source.framerate = parsed;
      } else if (option == "--window-width") {
        result.window_width = parsed;
      } else {
        result.window_height = parsed;
      }
    } else if (option == "--frames") {
      const auto value = next_value();
      if (!value || !detail::parse_nonnegative(*value, result.frames)) {
        return detail::invalid("--frames requires a nonnegative integer");
      }
    } else if (option == "--cuda-device") {
      const auto value = next_value();
      unsigned int parsed{};
      if (!value || !detail::parse_nonnegative(*value, parsed) ||
          parsed > static_cast<unsigned int>(std::numeric_limits<int>::max())) {
        return detail::invalid("--cuda-device requires a nonnegative device ordinal");
      }
      result.cuda_device = static_cast<int>(parsed);
    } else if (option == "--help") {
      return detail::invalid("--help must be used by itself");
    } else {
      return detail::invalid("unknown option: " + std::string{option});
    }
  }

  if (overlay_option_seen && !result.source.enable_overlay) {
    return detail::invalid("--overlay-channel and --overlay-rdma require --enable-overlay");
  }
  if (auto valid = validate_config(result.source); !valid) {
    return detail::invalid(valid.error().message);
  }
  return result;
}

}  // namespace holoscan::aja::app
