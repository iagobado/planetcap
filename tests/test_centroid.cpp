// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "planetcap/core/centroid.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

using namespace planetcap::core;

namespace {

std::vector<uint8_t> make_disk(int w, int h, double cx, double cy, double radius,
                               uint8_t bg, uint8_t fg) {
    std::vector<uint8_t> img(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), bg);
    const double r2 = radius * radius;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const double dx = static_cast<double>(x) - cx;
            const double dy = static_cast<double>(y) - cy;
            if (dx * dx + dy * dy <= r2) {
                img[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                    static_cast<std::size_t>(x)] = fg;
            }
        }
    }
    return img;
}

std::vector<uint8_t> encode_mono16(const std::vector<uint16_t>& img) {
    std::vector<uint8_t> bytes(img.size() * 2);
    for (std::size_t i = 0; i < img.size(); ++i) {
        bytes[i * 2] = static_cast<uint8_t>(img[i] & 0xFFU);
        bytes[i * 2 + 1] = static_cast<uint8_t>((img[i] >> 8) & 0xFFU);
    }
    return bytes;
}

} // namespace

TEST(CentroidTest, EmptyAndFlatReturnNullopt) {
    const std::vector<uint8_t> empty;
    EXPECT_FALSE(compute_centroid_mono8(empty, 0, 0).has_value());
    EXPECT_FALSE(compute_centroid_mono8(empty, 4, 4).has_value()); // span corto

    const std::vector<uint8_t> flat(32 * 32, 40);
    EXPECT_FALSE(compute_centroid_mono8(flat, 32, 32).has_value());

    // Frame completamente saturado: sin contraste no hay mancha distinguible.
    const std::vector<uint8_t> all_bright(32 * 32, 255);
    EXPECT_FALSE(compute_centroid_mono8(all_bright, 32, 32).has_value());
}

TEST(CentroidTest, DiskAtKnownCoordinates) {
    constexpr int kW = 64;
    constexpr int kH = 48;
    const auto img = make_disk(kW, kH, 20.0, 15.0, 6.0, 5, 220);

    const auto c = compute_centroid_mono8(img, kW, kH);
    ASSERT_TRUE(c.has_value());
    EXPECT_NEAR(c->x, 20.0, 0.25);
    EXPECT_NEAR(c->y, 15.0, 0.25);
    EXPECT_GT(c->pixels, 0U);
    EXPECT_GT(c->total_intensity, 0.0);
}

TEST(CentroidTest, ThresholdIgnoresBackgroundNoise) {
    constexpr int kW = 64;
    constexpr int kH = 64;
    auto img = make_disk(kW, kH, 40.0, 30.0, 5.0, 5, 220);

    // Ruido de fondo (5..16), muy por debajo del disco (220).
    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
            auto& p = img[static_cast<std::size_t>(y) * static_cast<std::size_t>(kW) +
                          static_cast<std::size_t>(x)];
            if (p == 5) {
                p = static_cast<uint8_t>(5 + ((x * 7 + y * 13) % 12));
            }
        }
    }

    // Umbral automático (media + 2.5*sigma) descarta el ruido de fondo.
    const auto auto_c = compute_centroid_mono8(img, kW, kH);
    ASSERT_TRUE(auto_c.has_value());
    EXPECT_NEAR(auto_c->x, 40.0, 0.5);
    EXPECT_NEAR(auto_c->y, 30.0, 0.5);

    // Umbral explícito alto también lo descarta y da un centroide más limpio.
    const auto fixed_c = compute_centroid_mono8(img, kW, kH, 128);
    ASSERT_TRUE(fixed_c.has_value());
    EXPECT_NEAR(fixed_c->x, 40.0, 0.25);
    EXPECT_NEAR(fixed_c->y, 30.0, 0.25);
}

TEST(CentroidTest, TooFewPixelsReturnNullopt) {
    std::vector<uint8_t> img(32 * 32, 0);
    img[10 * 32 + 10] = 255; // un único píxel brillante (posible píxel caliente)

    // Con min_pixels por defecto (4) un único píxel no es señal suficiente.
    EXPECT_FALSE(compute_centroid_mono8(img, 32, 32).has_value());

    // Con umbral explícito y min_pixels=1 sí se detecta.
    const auto c = compute_centroid_mono8(img, 32, 32, 128, 1);
    ASSERT_TRUE(c.has_value());
    EXPECT_NEAR(c->x, 10.0, 0.01);
    EXPECT_NEAR(c->y, 10.0, 0.01);
    EXPECT_EQ(c->pixels, 1U);
}

TEST(CentroidTest, Mono16DiskAtKnownCoordinates) {
    constexpr int kW = 48;
    constexpr int kH = 48;
    std::vector<uint16_t> img16(static_cast<std::size_t>(kW) * static_cast<std::size_t>(kH), 0);
    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
            const double dx = static_cast<double>(x) - 12.0;
            const double dy = static_cast<double>(y) - 30.0;
            if (dx * dx + dy * dy <= 5.0 * 5.0) {
                img16[static_cast<std::size_t>(y) * static_cast<std::size_t>(kW) +
                      static_cast<std::size_t>(x)] = 50000;
            }
        }
    }

    const std::vector<uint8_t> empty;
    EXPECT_FALSE(compute_centroid_mono16(empty, 8, 8).has_value());

    const auto c = compute_centroid_mono16(encode_mono16(img16), kW, kH);
    ASSERT_TRUE(c.has_value());
    EXPECT_NEAR(c->x, 12.0, 0.25);
    EXPECT_NEAR(c->y, 30.0, 0.25);
}
