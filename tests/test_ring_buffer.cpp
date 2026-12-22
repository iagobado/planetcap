// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "planetcap/core/ring_buffer.hpp"
#include <gtest/gtest.h>
#include <vector>

using planetcap::core::FrameHeader;
using planetcap::core::FrameRingBuffer;

TEST(RingBufferTest, PushAndPopPreservesOrderAndData) {
    FrameRingBuffer rb(4, 16);

    FrameHeader h1{.sequence_id = 1, .timestamp_ns = 1000, .width = 4, .height = 4, .bytes_per_pixel = 1};
    std::vector<uint8_t> payload1(16, 42);

    ASSERT_TRUE(rb.try_push(h1, payload1));
    EXPECT_EQ(rb.size(), 1U);

    FrameHeader out_h{};
    std::vector<uint8_t> out_data(16, 0);
    ASSERT_TRUE(rb.try_pop(out_h, out_data));

    EXPECT_EQ(out_h.sequence_id, 1U);
    EXPECT_EQ(out_h.timestamp_ns, 1000);
    EXPECT_EQ(out_data, payload1);
    EXPECT_EQ(rb.size(), 0U);
}

TEST(RingBufferTest, CapacityExcludesSentinelSlot) {
    FrameRingBuffer rb(4, 16);
    EXPECT_EQ(rb.capacity(), 4U);
}

TEST(RingBufferTest, DropsFramesWhenFull) {
    FrameRingBuffer rb(2, 8);
    std::vector<uint8_t> payload(8, 7);

    EXPECT_TRUE(rb.try_push(FrameHeader{.sequence_id = 1}, payload));
    EXPECT_TRUE(rb.try_push(FrameHeader{.sequence_id = 2}, payload));
    EXPECT_FALSE(rb.try_push(FrameHeader{.sequence_id = 3}, payload));

    EXPECT_EQ(rb.size(), 2U);
    EXPECT_EQ(rb.dropped_frames(), 1U);
}
