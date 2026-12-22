// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "planetcap/core/histogram.hpp"

#include <array>
#include <cstdint>
#include <gtest/gtest.h>
#include <vector>

using namespace planetcap::core;

TEST(HistogramTest, CountsMono8Bins) {
    const std::vector<uint8_t> frame = {0, 0, 0, 255, 128, 128, 1};
    std::array<uint32_t, 256> bins{};
    bins[7] = 999; // Debe quedar a cero tras calcular.

    compute_histogram_mono8(frame, bins);

    EXPECT_EQ(bins[0], 3U);
    EXPECT_EQ(bins[1], 1U);
    EXPECT_EQ(bins[128], 2U);
    EXPECT_EQ(bins[255], 1U);
    EXPECT_EQ(bins[7], 0U);

    uint64_t total = 0;
    for (const uint32_t count : bins) {
        total += count;
    }
    EXPECT_EQ(total, frame.size());
}

TEST(HistogramTest, EmptyFrameProducesAllZeros) {
    std::array<uint32_t, 256> bins{};
    bins[10] = 5;
    compute_histogram_mono8(std::span<const uint8_t>{}, bins);
    for (const uint32_t count : bins) {
        EXPECT_EQ(count, 0U);
    }
}
