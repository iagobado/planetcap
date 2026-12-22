// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "planetcap/camera/mock_camera.hpp"
#include "planetcap/core/adc.hpp"
#include "planetcap/core/focus_metric.hpp"
#include "planetcap/core/ring_buffer.hpp"
#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <span>
#include <vector>

using namespace planetcap::camera;
using namespace planetcap::core;

TEST(MockCameraTest, LifecycleAndRoiValidation) {
    MockCamera cam(320, 240);
    EXPECT_FALSE(cam.is_open());
    ASSERT_TRUE(cam.open());
    EXPECT_TRUE(cam.is_open());

    EXPECT_TRUE(cam.set_roi(Roi{.x = 10, .y = 10, .width = 100, .height = 100}));
    EXPECT_FALSE(cam.set_roi(Roi{.x = 300, .y = 0, .width = 100, .height = 100})); // Fuera de rango

    cam.close();
    EXPECT_FALSE(cam.is_open());
}

TEST(MockCameraTest, CapturesFramesIntoRingBuffer) {
    MockCamera cam(64, 64);
    FrameRingBuffer rb(4, 64 * 64);

    ASSERT_TRUE(cam.open());
    ASSERT_TRUE(cam.start_capture());

    FrameHeader header{};
    std::vector<uint8_t> scratch(64 * 64, 0);

    ASSERT_TRUE(cam.grab_frame(header, scratch, 100));
    EXPECT_EQ(header.sequence_id, 1U);
    EXPECT_EQ(header.width, 64U);
    EXPECT_EQ(header.height, 64U);

    EXPECT_TRUE(rb.try_push(header, scratch));
    EXPECT_EQ(rb.size(), 1U);

    cam.stop_capture();
    EXPECT_FALSE(cam.grab_frame(header, scratch, 100));
}

TEST(MockCameraTest, BlurSimulationLowersFocusMetric) {
    MockCamera cam(64, 64);
    ASSERT_TRUE(cam.open());
    ASSERT_TRUE(cam.start_capture());

    FrameHeader header{};
    std::vector<uint8_t> scratch(64 * 64, 0);

    EXPECT_EQ(cam.get_blur_radius(), 0U);
    cam.set_blur_radius(0);
    ASSERT_TRUE(cam.grab_frame(header, scratch, 100));
    const double sharp = compute_focus_metric_mono8(
        std::span<const uint8_t>(scratch.data(), 64 * 64), header.width, header.height);

    cam.set_blur_radius(4);
    ASSERT_TRUE(cam.grab_frame(header, scratch, 100));
    const double blurred = compute_focus_metric_mono8(
        std::span<const uint8_t>(scratch.data(), 64 * 64), header.width, header.height);

    EXPECT_EQ(cam.get_blur_radius(), 4U);
    EXPECT_GT(sharp, 0.0);
    EXPECT_GT(sharp, blurred);

    cam.stop_capture();
}

TEST(MockCameraTest, Rgb24FormatWithDispersionYieldsExpectedSeparation) {
    MockCamera cam(96, 96);
    ASSERT_TRUE(cam.open());
    ASSERT_TRUE(cam.start_capture());
    cam.set_drift_enabled(false);

    // Formatos no soportados siguen rechazándose; RGB24 debe aceptarse.
    EXPECT_FALSE(cam.set_pixel_format(PixelFormat::Mono16));
    EXPECT_TRUE(cam.set_pixel_format(PixelFormat::RGB24));
    EXPECT_EQ(cam.get_pixel_format(), PixelFormat::RGB24);

    std::vector<uint8_t> scratch(96 * 96 * 3, 0);
    FrameHeader header{};

    // Sin dispersión: los discos R y B coinciden ⇒ separación 0.
    cam.set_dispersion_px(0);
    ASSERT_TRUE(cam.grab_frame(header, scratch, 100));
    EXPECT_EQ(header.bytes_per_pixel, 3U);
    EXPECT_EQ(header.width, 96U);
    EXPECT_EQ(header.height, 96U);
    const auto aligned =
        compute_adc_separation_rgb8(std::span<const uint8_t>(scratch.data(), 96 * 96 * 3),
                                    96, 96, /*threshold=*/40, /*min_pixels=*/10);
    ASSERT_TRUE(aligned.has_value());
    EXPECT_LT(aligned->distance_px, 0.01);

    // Con dispersión d=3: separación R–B = 2*d = 6 px en ángulo ~0°.
    cam.set_dispersion_px(3);
    ASSERT_TRUE(cam.grab_frame(header, scratch, 100));
    const auto separated =
        compute_adc_separation_rgb8(std::span<const uint8_t>(scratch.data(), 96 * 96 * 3),
                                    96, 96, /*threshold=*/40, /*min_pixels=*/10);
    ASSERT_TRUE(separated.has_value());
    EXPECT_NEAR(separated->distance_px, 6.0, 0.5);
    EXPECT_NEAR(separated->dx, 6.0, 0.5);
    EXPECT_NEAR(separated->dy, 0.0, 0.5);
    const double angle = std::min(separated->angle_deg, 360.0 - separated->angle_deg);
    EXPECT_LT(angle, 1.0);

    // Volver a Mono8 restablece 1 byte por píxel y la dispersión no aplica.
    cam.set_pixel_format(PixelFormat::Mono8);
    ASSERT_TRUE(cam.grab_frame(header, scratch, 100));
    EXPECT_EQ(header.bytes_per_pixel, 1U);

    cam.stop_capture();
}

TEST(AdcTest, HandlesInvalidInput) {
    std::vector<uint8_t> short_buffer(10, 0);
    EXPECT_FALSE(compute_adc_separation_rgb8(
                     std::span<const uint8_t>(short_buffer.data(), short_buffer.size()), 8, 8)
                     .has_value());
    EXPECT_FALSE(compute_adc_separation_rgb8(std::span<const uint8_t>{}, 0, 0).has_value());
}
