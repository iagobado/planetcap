// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "planetcap/camera/mock_camera.hpp"
#include "planetcap/core/ring_buffer.hpp"
#include "planetcap/core/ser_writer.hpp"
#include <cstring>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <vector>

using namespace planetcap::camera;
using namespace planetcap::core;

TEST(SerWriterTest, WritesValidHeaderFramesAndTimestamps) {
    const std::string test_file = "test_capture.ser";
    std::filesystem::remove(test_file);

    constexpr uint32_t kWidth = 32;
    constexpr uint32_t kHeight = 24;
    constexpr std::size_t kFrameSize = kWidth * kHeight;
    constexpr int kNumFrames = 5;

    MockCamera cam(kWidth, kHeight);
    FrameRingBuffer rb(8, kFrameSize);
    SerWriter writer;

    ASSERT_TRUE(cam.open());
    ASSERT_TRUE(cam.start_capture());
    ASSERT_TRUE(writer.open(test_file, kWidth, kHeight, 8, SerColorId::Mono, "Jaime", "MockCam", "Newton"));

    std::vector<uint8_t> scratch(kFrameSize, 0);
    FrameHeader hdr{};

    // Productor -> RingBuffer -> Consumidor -> SER
    for (int i = 0; i < kNumFrames; ++i) {
        ASSERT_TRUE(cam.grab_frame(hdr, scratch, 100));
        ASSERT_TRUE(rb.try_push(hdr, scratch));

        FrameHeader popped_hdr{};
        std::vector<uint8_t> out_buf(kFrameSize, 0);
        ASSERT_TRUE(rb.try_pop(popped_hdr, out_buf));
        ASSERT_TRUE(writer.write_frame(popped_hdr, out_buf));
    }

    writer.close();
    cam.stop_capture();

    // Comprobar tamaño exacto: 178 cabecera + 5 frames + 5 timestamps (8 bytes cada uno)
    const auto expected_size = 178U + (kNumFrames * kFrameSize) + (kNumFrames * sizeof(int64_t));
    ASSERT_EQ(std::filesystem::file_size(test_file), expected_size);

    // Comprobar firma "LUCAM-RECORDER" y frame_count == 5
    std::ifstream in(test_file, std::ios::binary);
    char magic[15]{};
    in.read(magic, 14);
    EXPECT_STREQ(magic, "LUCAM-RECORDER");

    uint32_t saved_frame_count = 0;
    in.seekg(38, std::ios::beg);
    in.read(reinterpret_cast<char*>(&saved_frame_count), sizeof(saved_frame_count));
    EXPECT_EQ(saved_frame_count, static_cast<uint32_t>(kNumFrames));

    std::filesystem::remove(test_file);
}
