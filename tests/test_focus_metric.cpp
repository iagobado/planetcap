// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "planetcap/core/focus_metric.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <vector>

using namespace planetcap::core;

namespace {

// Escalón vertical nítido (mitad izquierda 0, mitad derecha 255).
std::vector<uint8_t> make_step(int w, int h) {
    std::vector<uint8_t> img(static_cast<std::size_t>(w) * h, 0);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            img[static_cast<std::size_t>(y) * w + x] = (x >= w / 2) ? 255 : 0;
        }
    }
    return img;
}

// Box blur 3x3 con bordes replicados: genera una versión desenfocada.
std::vector<uint8_t> box_blur(const std::vector<uint8_t>& img, int w, int h) {
    std::vector<uint8_t> out(img.size(), 0);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int sum = 0;
            int cnt = 0;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const int xx = std::clamp(x + dx, 0, w - 1);
                    const int yy = std::clamp(y + dy, 0, h - 1);
                    sum += img[static_cast<std::size_t>(yy) * w + xx];
                    ++cnt;
                }
            }
            out[static_cast<std::size_t>(y) * w + x] = static_cast<uint8_t>(sum / cnt);
        }
    }
    return out;
}

// Codifica una imagen Mono16 (uint16) a bytes little-endian.
std::vector<uint8_t> encode_mono16(const std::vector<uint16_t>& img) {
    std::vector<uint8_t> bytes(img.size() * 2);
    for (std::size_t i = 0; i < img.size(); ++i) {
        bytes[i * 2] = static_cast<uint8_t>(img[i] & 0xFFU);
        bytes[i * 2 + 1] = static_cast<uint8_t>((img[i] >> 8) & 0xFFU);
    }
    return bytes;
}

} // namespace

TEST(FocusMetricTest, EmptyAndFlatAreZeroMono8) {
    const std::vector<uint8_t> empty;
    EXPECT_DOUBLE_EQ(compute_focus_metric_mono8(empty, 0, 0), 0.0);
    EXPECT_DOUBLE_EQ(compute_focus_metric_mono8(empty, 4, 4), 0.0); // span corto

    const std::vector<uint8_t> tiny(4, 100);
    EXPECT_DOUBLE_EQ(compute_focus_metric_mono8(tiny, 2, 2), 0.0); // w/h < 3

    const std::vector<uint8_t> flat(16 * 16, 100);
    EXPECT_DOUBLE_EQ(compute_focus_metric_mono8(flat, 16, 16), 0.0);
}

TEST(FocusMetricTest, BlurredIsLowerThanSharpMono8) {
    constexpr int kW = 64;
    constexpr int kH = 64;
    const auto sharp = make_step(kW, kH);
    const auto blurred = box_blur(box_blur(sharp, kW, kH), kW, kH);

    const double m_sharp = compute_focus_metric_mono8(sharp, kW, kH);
    const double m_blurred = compute_focus_metric_mono8(blurred, kW, kH);

    EXPECT_GT(m_sharp, 0.0);
    EXPECT_GT(m_sharp, m_blurred);
}

TEST(FocusMetricTest, RoughlyRoiSizeIndependent) {
    // Franjas horizontales de 4 filas: textura periódica cuyo Tenengrad medio
    // converge al mismo valor sea cual sea el tamaño de la imagen.
    auto make_stripes = [](int w, int h) {
        std::vector<uint8_t> img(static_cast<std::size_t>(w) * h, 0);
        for (int y = 0; y < h; ++y) {
            const uint8_t v = ((y / 4) % 2 == 0) ? 0 : 255;
            for (int x = 0; x < w; ++x) {
                img[static_cast<std::size_t>(y) * w + x] = v;
            }
        }
        return img;
    };

    const auto small = make_stripes(32, 32);
    const auto large = make_stripes(64, 64);
    const double m_small = compute_focus_metric_mono8(small, 32, 32);
    const double m_large = compute_focus_metric_mono8(large, 64, 64);

    ASSERT_GT(m_small, 0.0);
    ASSERT_GT(m_large, 0.0);
    // El escalado por número de píxeles elimina la dependencia con el área;
    // se tolera la diferencia por efecto de borde del interior excluido.
    EXPECT_NEAR(m_small, m_large, 0.10 * m_large);
}

TEST(FocusMetricTest, Mono16FlatIsZeroAndBlurredIsLower) {
    const std::vector<uint8_t> empty;
    EXPECT_DOUBLE_EQ(compute_focus_metric_mono16(empty, 8, 8), 0.0);

    const std::vector<uint16_t> flat16(16 * 16, 1000);
    EXPECT_DOUBLE_EQ(compute_focus_metric_mono16(encode_mono16(flat16), 16, 16), 0.0);

    constexpr int kW = 64;
    constexpr int kH = 64;
    const std::size_t w = kW;
    const std::size_t h = kH;

    // Escalón vertical 0 / 60000.
    std::vector<uint16_t> sharp16(static_cast<std::size_t>(kW) * kH, 0);
    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
            sharp16[static_cast<std::size_t>(y) * kW + x] = (x >= kW / 2) ? 60000 : 0;
        }
    }

    // Box blur horizontal de anchura 3 aplicado dos veces → borde suavizado.
    std::vector<uint16_t> blurred16 = sharp16;
    for (int pass = 0; pass < 2; ++pass) {
        std::vector<uint16_t> tmp = blurred16;
        for (std::size_t y = 0; y < h; ++y) {
            for (std::size_t x = 0; x < w; ++x) {
                const std::size_t xl = (x == 0) ? 0 : x - 1;
                const std::size_t xr = (x + 1 >= w) ? w - 1 : x + 1;
                tmp[y * w + x] = static_cast<uint16_t>(
                    (static_cast<uint32_t>(blurred16[y * w + xl]) +
                     static_cast<uint32_t>(blurred16[y * w + x]) +
                     static_cast<uint32_t>(blurred16[y * w + xr])) /
                    3U);
            }
        }
        blurred16 = tmp;
    }

    const double m_sharp = compute_focus_metric_mono16(encode_mono16(sharp16), kW, kH);
    const double m_blurred = compute_focus_metric_mono16(encode_mono16(blurred16), kW, kH);

    EXPECT_GT(m_sharp, 0.0);
    EXPECT_GT(m_sharp, m_blurred);
}
