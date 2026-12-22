// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "planetcap/core/preview_buffer.hpp"

#include <algorithm>
#include <atomic>
#include <gtest/gtest.h>
#include <thread>
#include <vector>

using namespace planetcap::core;

TEST(PreviewBufferTest, NoFrameUntilPublished) {
    PreviewBuffer buffer(16);
    FrameHeader header{};
    std::vector<uint8_t> out(16, 0);
    EXPECT_FALSE(buffer.try_read(header, out));
}

TEST(PreviewBufferTest, LatestFrameWins) {
    PreviewBuffer buffer(8);
    std::vector<uint8_t> data(8, 0);
    FrameHeader header{};

    for (uint8_t i = 0; i < 5; ++i) {
        std::fill(data.begin(), data.end(), i);
        header.sequence_id = i;
        ASSERT_TRUE(buffer.try_publish(header, data));
    }

    std::vector<uint8_t> out(8, 0);
    FrameHeader out_header{};
    ASSERT_TRUE(buffer.try_read(out_header, out));
    EXPECT_EQ(out_header.sequence_id, 4U);
    EXPECT_EQ(out[0], 4U);
    EXPECT_EQ(out[7], 4U);
}

TEST(PreviewBufferTest, RejectsOversizedFrameAndSmallOutput) {
    PreviewBuffer buffer(8);
    std::vector<uint8_t> too_big(9, 1);
    FrameHeader header{};
    header.sequence_id = 1;
    EXPECT_FALSE(buffer.try_publish(header, too_big));

    std::vector<uint8_t> good(8, 2);
    ASSERT_TRUE(buffer.try_publish(header, good));

    std::vector<uint8_t> small_out(4, 0);
    FrameHeader out_header{};
    EXPECT_FALSE(buffer.try_read(out_header, small_out));
}

TEST(PreviewBufferTest, ConcurrentPublishAndReadNoTearing) {
    constexpr std::size_t kFrameBytes = 1024;
    PreviewBuffer buffer(kFrameBytes);

    std::atomic<bool> done{false};
    std::atomic<uint64_t> reads{0};
    std::atomic<bool> torn{false};

    std::thread producer([&] {
        std::vector<uint8_t> data(kFrameBytes);
        for (uint64_t seq = 1; seq <= 200000; ++seq) {
            std::fill(data.begin(), data.end(), static_cast<uint8_t>(seq & 0xFF));
            FrameHeader header{};
            header.sequence_id = seq;
            buffer.try_publish(header, data);
        }
        done.store(true, std::memory_order_release);
    });

    std::vector<uint8_t> out(kFrameBytes);
    FrameHeader out_header{};
    while (!done.load(std::memory_order_acquire)) {
        if (buffer.try_read(out_header, out)) {
            reads.fetch_add(1, std::memory_order_relaxed);
            const uint8_t expected = static_cast<uint8_t>(out_header.sequence_id & 0xFF);
            for (const uint8_t byte : out) {
                if (byte != expected) {
                    torn.store(true, std::memory_order_relaxed);
                    break;
                }
            }
        }
    }
    producer.join();

    EXPECT_FALSE(torn.load());
    EXPECT_GT(reads.load(), 0U);
}
