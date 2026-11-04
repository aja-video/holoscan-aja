// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>

#include <aja_source/aja_configuration.hpp>
#include <aja_source/ntv2channel.hpp>
#include <chrono>

namespace aja = holoscan::aja;

TEST(AJAChannelTest, ParsesEveryNamedChannel) {
  EXPECT_EQ(aja::parse_aja_channel("NTV2_CHANNEL1"), aja::AJAChannel::kChannel1);
  EXPECT_EQ(aja::parse_aja_channel("NTV2_CHANNEL2"), aja::AJAChannel::kChannel2);
  EXPECT_EQ(aja::parse_aja_channel("NTV2_CHANNEL3"), aja::AJAChannel::kChannel3);
  EXPECT_EQ(aja::parse_aja_channel("NTV2_CHANNEL4"), aja::AJAChannel::kChannel4);
  EXPECT_EQ(aja::parse_aja_channel("NTV2_CHANNEL5"), aja::AJAChannel::kChannel5);
  EXPECT_EQ(aja::parse_aja_channel("NTV2_CHANNEL6"), aja::AJAChannel::kChannel6);
  EXPECT_EQ(aja::parse_aja_channel("NTV2_CHANNEL7"), aja::AJAChannel::kChannel7);
  EXPECT_EQ(aja::parse_aja_channel("NTV2_CHANNEL8"), aja::AJAChannel::kChannel8);
}

TEST(AJAChannelTest, RejectsMalformedChannel) {
  EXPECT_FALSE(aja::parse_aja_channel("channel1").has_value());
  EXPECT_FALSE(aja::parse_aja_channel("NTV2_CHANNEL0").has_value());
  EXPECT_FALSE(aja::parse_aja_channel("NTV2_CHANNEL9").has_value());
  EXPECT_FALSE(aja::parse_aja_channel("NTV2_CHANNEL1extra").has_value());
}

TEST(AJAConfigurationTest, Maps1080p5994) {
  aja::AJASourceConfig config{};
  config.width = 1920;
  config.height = 1080;
  config.framerate = 59;
  EXPECT_EQ(aja::determine_video_format(config).value(), NTV2_FORMAT_1080p_5994_A);
}

TEST(AJAConfigurationTest, Maps1080i50) {
  aja::AJASourceConfig config{};
  config.width = 1920;
  config.height = 1080;
  config.framerate = 50;
  config.interlaced = true;
  EXPECT_EQ(aja::determine_video_format(config).value(), NTV2_FORMAT_1080i_5000);
}

TEST(AJAConfigurationTest, Maps4K60) {
  aja::AJASourceConfig config{};
  config.width = 4096;
  config.height = 2160;
  config.framerate = 60;
  EXPECT_EQ(aja::determine_video_format(config).value(), NTV2_FORMAT_4096x2160p_6000);
}

TEST(AJAConfigurationTest, RejectsUnsupportedFormat) {
  aja::AJASourceConfig config{};
  config.width = 800;
  config.height = 600;
  EXPECT_FALSE(aja::determine_video_format(config).has_value());
}

TEST(AJAConfigurationTest, RejectsSameCaptureAndOverlayChannel) {
  aja::AJASourceConfig config{};
  config.enable_overlay = true;
  config.channel = aja::AJAChannel::kChannel1;
  config.overlay_channel = aja::AJAChannel::kChannel1;
  EXPECT_FALSE(aja::validate_config(config).has_value());
}

TEST(AJAConfigurationTest, OverlayRdmaDefaultsToFalse) {
  const aja::AJASourceConfig config{};
  EXPECT_FALSE(config.overlay_rdma);
}

TEST(AJAConfigurationTest, ConvertsFractionalFramePeriod) {
  aja::AJASourceConfig config{};
  config.framerate = 59;
  EXPECT_EQ(aja::frame_period(config), std::chrono::nanoseconds{16'683'350});
}
