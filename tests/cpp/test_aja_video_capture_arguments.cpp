// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>

#include <array>
#include <string>
#include <string_view>

#include "aja_video_capture_arguments.hpp"

namespace {

namespace app = holoscan::aja::app;
using holoscan::aja::AJAChannel;

TEST(AJAVideoCaptureArguments, UsesCaptureAndWindowDefaults) {
  constexpr std::array<std::string_view, 0> arguments{};
  const auto parsed = app::parse_arguments(arguments);

  ASSERT_TRUE(parsed.has_value());
  EXPECT_EQ(parsed->source.device, "0");
  EXPECT_EQ(parsed->source.channel, AJAChannel::kChannel1);
  EXPECT_EQ(parsed->source.width, 1920U);
  EXPECT_EQ(parsed->source.height, 1080U);
  EXPECT_EQ(parsed->source.framerate, 60U);
  EXPECT_FALSE(parsed->source.interlaced);
  EXPECT_FALSE(parsed->source.rdma);
  EXPECT_FALSE(parsed->source.enable_overlay);
  EXPECT_EQ(parsed->source.overlay_channel, AJAChannel::kChannel2);
  EXPECT_FALSE(parsed->source.overlay_rdma);
  EXPECT_EQ(parsed->source.frame_limit, 0U);
  EXPECT_EQ(parsed->frames, 0U);
  EXPECT_EQ(parsed->window_width, 1920U);
  EXPECT_EQ(parsed->window_height, 1080U);
  EXPECT_EQ(parsed->cuda_device, 0);
}

TEST(AJAVideoCaptureArguments, ParsesEverySupportedOption) {
  constexpr std::array arguments{
      std::string_view{"--device"},         std::string_view{"1"},
      std::string_view{"--channel"},        std::string_view{"NTV2_CHANNEL3"},
      std::string_view{"--width"},          std::string_view{"1920"},
      std::string_view{"--height"},         std::string_view{"1080"},
      std::string_view{"--framerate"},      std::string_view{"59"},
      std::string_view{"--interlaced"},     std::string_view{"--rdma"},
      std::string_view{"--enable-overlay"}, std::string_view{"--overlay-channel"},
      std::string_view{"NTV2_CHANNEL4"},    std::string_view{"--overlay-rdma"},
      std::string_view{"--frames"},         std::string_view{"10"},
      std::string_view{"--window-width"},   std::string_view{"1024"},
      std::string_view{"--window-height"},  std::string_view{"768"},
      std::string_view{"--cuda-device"},    std::string_view{"2"}};
  const auto parsed = app::parse_arguments(arguments);

  ASSERT_TRUE(parsed.has_value());
  EXPECT_EQ(parsed->source.device, "1");
  EXPECT_EQ(parsed->source.channel, AJAChannel::kChannel3);
  EXPECT_EQ(parsed->source.width, 1920U);
  EXPECT_EQ(parsed->source.height, 1080U);
  EXPECT_EQ(parsed->source.framerate, 59U);
  EXPECT_TRUE(parsed->source.interlaced);
  EXPECT_TRUE(parsed->source.rdma);
  EXPECT_TRUE(parsed->source.enable_overlay);
  EXPECT_EQ(parsed->source.overlay_channel, AJAChannel::kChannel4);
  EXPECT_TRUE(parsed->source.overlay_rdma);
  EXPECT_EQ(parsed->source.frame_limit, 0U);
  EXPECT_EQ(parsed->frames, 10U);
  EXPECT_EQ(parsed->window_width, 1024U);
  EXPECT_EQ(parsed->window_height, 768U);
  EXPECT_EQ(parsed->cuda_device, 2);
}

TEST(AJAVideoCaptureArguments, KeepsFrameLimitAtApplicationLevel) {
  constexpr std::array arguments{std::string_view{"--frames"}, std::string_view{"10"}};
  const auto parsed = app::parse_arguments(arguments);

  ASSERT_TRUE(parsed.has_value());
  EXPECT_EQ(parsed->frames, 10U);
  EXPECT_EQ(parsed->source.frame_limit, 0U);
}

TEST(AJAVideoCaptureArguments, AcceptsZeroForUnlimitedFramesAndFirstCudaDevice) {
  constexpr std::array arguments{std::string_view{"--frames"}, std::string_view{"0"},
                                 std::string_view{"--cuda-device"}, std::string_view{"0"}};
  const auto parsed = app::parse_arguments(arguments);

  ASSERT_TRUE(parsed.has_value());
  EXPECT_EQ(parsed->frames, 0U);
  EXPECT_EQ(parsed->cuda_device, 0);
}

TEST(AJAVideoCaptureArguments, RecognizesHelp) {
  constexpr std::array arguments{std::string_view{"--help"}};
  const auto parsed = app::parse_arguments(arguments);

  ASSERT_TRUE(parsed.has_value());
  EXPECT_TRUE(parsed->help);
}

TEST(AJAVideoCaptureArguments, RejectsInvalidValuesWithSpecificErrors) {
  constexpr std::array zero_width{std::string_view{"--width"}, std::string_view{"0"}};
  constexpr std::array bad_channel{std::string_view{"--channel"},
                                   std::string_view{"NTV2_CHANNEL9"}};
  constexpr std::array missing_value{std::string_view{"--height"}};
  constexpr std::array negative_device{std::string_view{"--cuda-device"}, std::string_view{"-1"}};
  constexpr std::array unknown{std::string_view{"--unknown"}};

  EXPECT_NE(app::parse_arguments(zero_width).error().find("--width"), std::string::npos);
  EXPECT_NE(app::parse_arguments(bad_channel).error().find("--channel"), std::string::npos);
  EXPECT_NE(app::parse_arguments(missing_value).error().find("--height"), std::string::npos);
  EXPECT_NE(app::parse_arguments(negative_device).error().find("--cuda-device"), std::string::npos);
  EXPECT_NE(app::parse_arguments(unknown).error().find("unknown option"), std::string::npos);
}

TEST(AJAVideoCaptureArguments, RejectsOverflowAndTrailingText) {
  constexpr std::array overflow{std::string_view{"--frames"},
                                std::string_view{"18446744073709551616"}};
  constexpr std::array trailing{std::string_view{"--window-width"}, std::string_view{"1920px"}};

  EXPECT_NE(app::parse_arguments(overflow).error().find("--frames"), std::string::npos);
  EXPECT_NE(app::parse_arguments(trailing).error().find("--window-width"), std::string::npos);
}

TEST(AJAVideoCaptureArguments, RejectsUnsupportedSourceConfiguration) {
  constexpr std::array unsupported{std::string_view{"--width"}, std::string_view{"1280"}};
  const auto parsed = app::parse_arguments(unsupported);

  ASSERT_FALSE(parsed.has_value());
  EXPECT_NE(parsed.error().find("unsupported AJA video format"), std::string::npos);
}

TEST(AJAVideoCaptureArguments, RequiresOverlayEnableForOverlayOptions) {
  constexpr std::array channel{std::string_view{"--overlay-channel"},
                               std::string_view{"NTV2_CHANNEL3"}};
  constexpr std::array rdma{std::string_view{"--overlay-rdma"}};

  EXPECT_NE(app::parse_arguments(channel).error().find("--enable-overlay"), std::string::npos);
  EXPECT_NE(app::parse_arguments(rdma).error().find("--enable-overlay"), std::string::npos);
}

TEST(AJAVideoCaptureArguments, RejectsSameEnabledOverlayAndCaptureChannel) {
  constexpr std::array arguments{std::string_view{"--enable-overlay"},
                                 std::string_view{"--overlay-channel"},
                                 std::string_view{"NTV2_CHANNEL1"}};
  const auto parsed = app::parse_arguments(arguments);

  ASSERT_FALSE(parsed.has_value());
  EXPECT_NE(parsed.error().find("different"), std::string::npos);
}

}  // namespace
