// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "planetcap/camera/mock_camera.hpp"
#include "planetcap/core/capture_engine.hpp"
#include "planetcap/core/null_writer.hpp"
#include "planetcap/core/preview_buffer.hpp"
#include "planetcap/core/ring_buffer.hpp"
#include "planetcap/core/ser_writer.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <thread>
#include <vector>

using namespace planetcap::camera;
using namespace planetcap::core;

namespace {

bool wait_until_idle(CaptureEngine& engine) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (engine.is_running()) {
        if (std::chrono::steady_clock::now() > deadline) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

} // namespace

TEST(CaptureEngineTest, StartRejectedWhenCameraOrWriterClosed) {
    MockCamera camera(16, 16);
    FrameRingBuffer ring(4, 16 * 16);
    SerWriter writer;
    CaptureEngine engine(camera, ring, writer);

    EXPECT_FALSE(engine.start(1));

    ASSERT_TRUE(camera.open());
    ASSERT_TRUE(camera.start_capture());
    EXPECT_FALSE(engine.start(1));

    engine.stop();
    EXPECT_FALSE(engine.is_running());
}

TEST(CaptureEngineTest, WritesExactFrameCountAndKeepsPayload) {
    constexpr uint32_t kWidth = 64;
    constexpr uint32_t kHeight = 64;
    constexpr std::size_t kFrameBytes = kWidth * kHeight;
    constexpr uint64_t kFrames = 10;
    const std::string path = "test_capture_engine.ser";
    std::filesystem::remove(path);

    MockCamera camera(kWidth, kHeight);
    FrameRingBuffer ring(static_cast<std::size_t>(kFrames), kFrameBytes);
    SerWriter writer;

    ASSERT_TRUE(camera.open());
    ASSERT_TRUE(camera.start_capture());
    ASSERT_TRUE(writer.open(path, kWidth, kHeight, 8, SerColorId::Mono, "Jaime", "MockCam", "Newton"));

    {
        CaptureEngine engine(camera, ring, writer, 50, 50);
        ASSERT_TRUE(engine.start(kFrames));
        ASSERT_TRUE(wait_until_idle(engine));
        EXPECT_EQ(engine.grabbed_frames(), kFrames);
        EXPECT_EQ(engine.written_frames(), kFrames);
        EXPECT_EQ(engine.dropped_frames(), 0U);
        EXPECT_EQ(engine.grab_errors(), 0U);
        EXPECT_EQ(engine.write_errors(), 0U);
        EXPECT_FALSE(engine.is_running());
        engine.stop();
        engine.stop();
    }

    camera.stop_capture();
    EXPECT_EQ(writer.frame_count(), static_cast<uint32_t>(kFrames));
    writer.close();

    const auto expected_size =
        178U + (kFrames * kFrameBytes) + (kFrames * sizeof(int64_t));
    ASSERT_EQ(std::filesystem::file_size(path), expected_size);

    std::ifstream in(path, std::ios::binary);
    char magic[15]{};
    in.read(magic, 14);
    EXPECT_STREQ(magic, "LUCAM-RECORDER");

    uint32_t saved_frame_count = 0;
    in.seekg(38, std::ios::beg);
    in.read(reinterpret_cast<char*>(&saved_frame_count), sizeof(saved_frame_count));
    EXPECT_EQ(saved_frame_count, static_cast<uint32_t>(kFrames));

    std::vector<uint8_t> first_frame(kFrameBytes);
    in.seekg(178, std::ios::beg);
    in.read(reinterpret_cast<char*>(first_frame.data()), static_cast<std::streamsize>(first_frame.size()));
    EXPECT_TRUE(std::any_of(first_frame.begin(), first_frame.end(),
                            [](uint8_t pixel) { return pixel == 220; }));

    in.seekg(178 + static_cast<std::streamoff>(kFrames * kFrameBytes), std::ios::beg);
    int64_t previous_ts = 0;
    for (uint64_t i = 0; i < kFrames; ++i) {
        int64_t timestamp = 0;
        in.read(reinterpret_cast<char*>(&timestamp), sizeof(timestamp));
        if (i > 0) {
            EXPECT_GE(timestamp, previous_ts);
        }
        previous_ts = timestamp;
    }

    std::filesystem::remove(path);
}

TEST(CaptureEngineTest, RejectsConcurrentStartAndAppendsAfterStop) {
    constexpr uint32_t kWidth = 8;
    constexpr uint32_t kHeight = 8;
    constexpr std::size_t kFrameBytes = kWidth * kHeight;
    const std::string path = "test_capture_engine_restart.ser";
    std::filesystem::remove(path);

    MockCamera camera(kWidth, kHeight);
    FrameRingBuffer ring(32, kFrameBytes);
    SerWriter writer;

    ASSERT_TRUE(camera.open());
    ASSERT_TRUE(camera.start_capture());
    ASSERT_TRUE(writer.open(path, kWidth, kHeight, 8, SerColorId::Mono));

    CaptureEngine engine(camera, ring, writer, 20, 20);
    ASSERT_TRUE(engine.start(0));
    EXPECT_TRUE(engine.is_running());
    EXPECT_FALSE(engine.start(4));

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (engine.written_frames() == 0) {
        ASSERT_LT(std::chrono::steady_clock::now(), deadline);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    engine.stop();
    EXPECT_FALSE(engine.is_running());

    const uint32_t first_batch = writer.frame_count();
    EXPECT_GT(first_batch, 0U);

    ASSERT_TRUE(engine.start(4));
    ASSERT_TRUE(wait_until_idle(engine));
    engine.stop();

    EXPECT_EQ(engine.written_frames(), 4U);
    EXPECT_EQ(writer.frame_count(), first_batch + 4U);

    writer.close();
    camera.stop_capture();
    std::filesystem::remove(path);
}

TEST(CaptureEngineTest, PublishesFramesToPreviewBuffer) {
    constexpr uint32_t kWidth = 32;
    constexpr uint32_t kHeight = 32;
    constexpr std::size_t kFrameBytes = kWidth * kHeight;

    MockCamera camera(kWidth, kHeight);
    FrameRingBuffer ring(32, kFrameBytes);
    NullWriter writer;
    PreviewBuffer preview(kFrameBytes);

    ASSERT_TRUE(camera.open());
    ASSERT_TRUE(camera.start_capture());

    CaptureEngine engine(camera, ring, writer, 20, 20, &preview);
    ASSERT_TRUE(engine.start(0));

    std::vector<uint8_t> out(kFrameBytes, 0);
    FrameHeader header{};
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    bool got_frame = false;
    while (std::chrono::steady_clock::now() < deadline) {
        if (preview.try_read(header, out)) {
            got_frame = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    engine.stop();
    camera.stop_capture();

    ASSERT_TRUE(got_frame);
    EXPECT_EQ(header.width, kWidth);
    EXPECT_EQ(header.height, kHeight);
}

TEST(CaptureEngineTest, SwapsActiveWriterWithoutMutex) {
    constexpr uint32_t kWidth = 16;
    constexpr uint32_t kHeight = 16;
    constexpr std::size_t kFrameBytes = kWidth * kHeight;

    MockCamera camera(kWidth, kHeight);
    FrameRingBuffer ring(16, kFrameBytes);
    NullWriter writer;

    ASSERT_TRUE(camera.open());
    ASSERT_TRUE(camera.start_capture());

    CaptureEngine engine(camera, ring, writer, 20, 20);
    ASSERT_TRUE(engine.start(0));

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (engine.written_frames() == 0) {
        ASSERT_LT(std::chrono::steady_clock::now(), deadline);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    // Desactivar escritura en caliente: el consumidor debe observar el cambio
    // con acquire y dejar de escribir sin dejar de drenar el ring.
    engine.set_writer(nullptr);
    EXPECT_EQ(engine.writer(), nullptr);

    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    const uint32_t after_swap = writer.frame_count();
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    const uint32_t later = writer.frame_count();

    engine.stop();
    camera.stop_capture();

    EXPECT_EQ(after_swap, later);
}

TEST(CaptureEngineTest, SwapsCameraWithEngineStopped) {
    constexpr uint32_t kWidthA = 16;
    constexpr uint32_t kWidthB = 32;
    constexpr uint32_t kHeight = 16;
    constexpr std::size_t kFrameBytes = kWidthB * kHeight;

    MockCamera camera_a(kWidthA, kHeight);
    MockCamera camera_b(kWidthB, kHeight);
    FrameRingBuffer ring(16, kFrameBytes);
    NullWriter writer;
    PreviewBuffer preview(kFrameBytes);

    ASSERT_TRUE(camera_a.open());
    ASSERT_TRUE(camera_a.start_capture());
    ASSERT_TRUE(camera_b.open());
    ASSERT_TRUE(camera_b.start_capture());

    CaptureEngine engine(camera_a, ring, writer, 20, 20, &preview);
    EXPECT_EQ(engine.camera(), &camera_a);
    ASSERT_TRUE(engine.start(0));

    FrameHeader header{};
    std::vector<uint8_t> out(kFrameBytes, 0);
    const auto deadline_a = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    bool saw_a = false;
    while (std::chrono::steady_clock::now() < deadline_a) {
        if (preview.try_read(header, out) && header.width == kWidthA) {
            saw_a = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    engine.stop();
    ASSERT_TRUE(saw_a);

    // La cámara se intercambia con el motor parado y el productor la observa
    // con acquire en el siguiente start().
    engine.set_camera(&camera_b);
    EXPECT_EQ(engine.camera(), &camera_b);
    ASSERT_TRUE(engine.start(0));

    bool saw_b = false;
    const auto deadline_b = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (std::chrono::steady_clock::now() < deadline_b) {
        if (preview.try_read(header, out) && header.width == kWidthB) {
            saw_b = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    engine.stop();
    EXPECT_TRUE(saw_b);
}
