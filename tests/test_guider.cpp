// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "planetcap/core/guider.hpp"

#include "planetcap/camera/mock_camera.hpp"
#include "planetcap/camera/mock_mount_guider.hpp"
#include "planetcap/core/centroid.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

using namespace planetcap::core;
using namespace planetcap::camera;

namespace {

GuideVector dir_from_deg(double deg) {
    const double r = deg * detail::kPi / 180.0;
    return {std::cos(r), std::sin(r)};
}

// Eje DEC correspondiente a un eje RA dado (rotación de -90° en imagen y-down):
// dec_dir = (ra_dir.y, -ra_dir.x).
GuideVector dec_from_ra(GuideVector ra) { return {ra.y, -ra.x}; }

} // namespace

TEST(GuiderTest, CalibrationRecoversRateAndAngle) {
    constexpr double kRate = 12.5; // px/s
    constexpr double kAngleDeg = 30.0;
    constexpr uint32_t kPulseMs = 200;
    const double t = static_cast<double>(kPulseMs) / 1000.0;

    const GuideVector ra_dir = dir_from_deg(kAngleDeg);
    const GuideVector dec_dir = dec_from_ra(ra_dir);
    const GuideVector east{ra_dir.x * kRate * t, ra_dir.y * kRate * t};
    const GuideVector north{dec_dir.x * kRate * t, dec_dir.y * kRate * t};

    CalibrationMeasurement m;
    m.east = east;
    m.west = {-east.x, -east.y};
    m.north = north;
    m.south = {-north.x, -north.y};
    m.east_ms = kPulseMs;
    m.west_ms = kPulseMs;
    m.north_ms = kPulseMs;
    m.south_ms = kPulseMs;

    const auto cal = calibrate_guider(m);
    ASSERT_TRUE(cal.has_value());
    EXPECT_TRUE(cal->valid);
    EXPECT_NEAR(cal->ra_rate_px_s, kRate, 1e-9);
    EXPECT_NEAR(cal->dec_rate_px_s, kRate, 1e-9);
    EXPECT_NEAR(cal->angle_deg, kAngleDeg, 1e-9);
    EXPECT_NEAR(cal->ra_dir.x, ra_dir.x, 1e-9);
    EXPECT_NEAR(cal->ra_dir.y, ra_dir.y, 1e-9);
    EXPECT_NEAR(cal->dec_dir.x, dec_dir.x, 1e-9);
    EXPECT_NEAR(cal->dec_dir.y, dec_dir.y, 1e-9);
    // Ejes ortonormales.
    EXPECT_NEAR(cal->ra_dir.x * cal->dec_dir.x + cal->ra_dir.y * cal->dec_dir.y, 0.0, 1e-9);
}

TEST(GuiderTest, CalibrationInvalidWhenNoDisplacement) {
    CalibrationMeasurement m;
    m.east_ms = 200;
    m.west_ms = 200;
    m.north_ms = 200;
    m.south_ms = 200;

    // Todo cero: sin respuesta.
    EXPECT_FALSE(calibrate_guider(m).has_value());

    // Solo responde el eje RA: DEC nulo => inválido.
    m.east = {2.0, 0.0};
    m.west = {-2.0, 0.0};
    EXPECT_FALSE(calibrate_guider(m).has_value());

    // Duración de pulso nula => inválido.
    m.north = {0.0, -2.0};
    m.south = {0.0, 2.0};
    m.north_ms = 0;
    EXPECT_FALSE(calibrate_guider(m).has_value());
}

TEST(GuiderTest, DeadZoneProducesNoPulse) {
    GuiderCalibration cal;
    cal.valid = true;
    cal.ra_rate_px_s = 10.0;
    cal.dec_rate_px_s = 10.0;
    cal.ra_dir = {1.0, 0.0};
    cal.dec_dir = {0.0, -1.0};

    GuiderConfig cfg;
    cfg.dead_zone_px = 1.0;
    const auto c = compute_guide_correction(0.5, 0.4, cal, cfg); // |err| ≈ 0.64 < 1.0
    EXPECT_EQ(c.ra_ms, 0);
    EXPECT_EQ(c.dec_ms, 0);
}

TEST(GuiderTest, SignAndAggressiveness) {
    GuiderCalibration cal;
    cal.valid = true;
    cal.ra_rate_px_s = 10.0;
    cal.dec_rate_px_s = 20.0;
    cal.ra_dir = {1.0, 0.0};
    cal.dec_dir = {0.0, -1.0};

    GuiderConfig cfg;
    cfg.dead_zone_px = 0.1;
    cfg.aggressiveness_percent = 100.0;
    cfg.max_pulse_ms = 1000;
    cfg.min_pulse_ms = 1;

    // Error +x (centroide a la derecha): corregir hacia el Oeste => ra_ms < 0.
    // 5 px / 10 px/s = 0.5 s = 500 ms.
    auto c = compute_guide_correction(5.0, 0.0, cal, cfg);
    EXPECT_EQ(c.ra_ms, -500);
    EXPECT_EQ(c.dec_ms, 0);

    // Error -y (centroide arriba): corregir hacia el Sur (dec_ms < 0).
    // 4 px / 20 px/s = 0.2 s = 200 ms.
    c = compute_guide_correction(0.0, -4.0, cal, cfg);
    EXPECT_EQ(c.ra_ms, 0);
    EXPECT_EQ(c.dec_ms, -200);

    // Agresividad al 50% reduce a la mitad la duración.
    cfg.aggressiveness_percent = 50.0;
    c = compute_guide_correction(5.0, 0.0, cal, cfg);
    EXPECT_EQ(c.ra_ms, -250);
}

TEST(GuiderTest, ClampsToMaxPulse) {
    GuiderCalibration cal;
    cal.valid = true;
    cal.ra_rate_px_s = 1.0;
    cal.dec_rate_px_s = 1.0;
    cal.ra_dir = {1.0, 0.0};
    cal.dec_dir = {0.0, -1.0};

    GuiderConfig cfg;
    cfg.dead_zone_px = 0.1;
    cfg.aggressiveness_percent = 100.0;
    cfg.max_pulse_ms = 500;
    cfg.min_pulse_ms = 10;

    // Error enorme: ambos pulsos se saturan al máximo.
    const auto c = compute_guide_correction(-100.0, 100.0, cal, cfg);
    EXPECT_EQ(c.ra_ms, 500);
    EXPECT_EQ(c.dec_ms, 500);
}

TEST(GuiderTest, BelowMinPulseIsSuppressed) {
    GuiderCalibration cal;
    cal.valid = true;
    cal.ra_rate_px_s = 10.0;
    cal.dec_rate_px_s = 10.0;
    cal.ra_dir = {1.0, 0.0};
    cal.dec_dir = {0.0, -1.0};

    GuiderConfig cfg;
    cfg.dead_zone_px = 0.01;
    cfg.aggressiveness_percent = 100.0;
    cfg.max_pulse_ms = 500;
    cfg.min_pulse_ms = 10;

    // 0.05 px / 10 px/s = 5 ms < min_pulse_ms (10): se descarta.
    const auto c = compute_guide_correction(0.05, 0.0, cal, cfg);
    EXPECT_EQ(c.ra_ms, 0);
    EXPECT_EQ(c.dec_ms, 0);
}

TEST(GuiderTest, FallbackUsesManualPulseOnDominantAxis) {
    GuiderConfig cfg;
    cfg.dead_zone_px = 0.5;
    cfg.manual_pulse_ms = 150;
    cfg.aggressiveness_percent = 100.0;
    cfg.min_pulse_ms = 10;
    cfg.max_pulse_ms = 500;

    // Error dominante en X (+3 px): pulso Oeste (ra_ms < 0) de 150 ms.
    auto c = compute_guide_correction_fallback(3.0, 1.0, cfg);
    EXPECT_EQ(c.ra_ms, -150);
    EXPECT_EQ(c.dec_ms, 0);

    // Error dominante en Y (-2 px): pulso Sur (dec_ms < 0) de 150 ms.
    c = compute_guide_correction_fallback(0.2, -2.0, cfg);
    EXPECT_EQ(c.ra_ms, 0);
    EXPECT_EQ(c.dec_ms, -150);

    // Dentro de la zona muerta: no se pulsa.
    c = compute_guide_correction_fallback(0.2, 0.1, cfg);
    EXPECT_EQ(c.ra_ms, 0);
    EXPECT_EQ(c.dec_ms, 0);
}

TEST(MockMountGuiderTest, PulsesNudgeCameraOffsets) {
    MockCamera cam(128, 128);
    ASSERT_TRUE(cam.open());
    ASSERT_TRUE(cam.start_capture());

    MockMountGuider guider(cam, 20.0, 0.0); // 20 px/s, sin rotación
    EXPECT_EQ(guider.origin(), GuideOrigin::Mock);

    // Pulso Este de 100 ms => 2 px en +x.
    ASSERT_TRUE(guider.pulse(GuideDirection::East, 100));
    EXPECT_EQ(cam.center_offset_x(), 2);
    EXPECT_EQ(cam.center_offset_y(), 0);

    // Pulso Norte de 100 ms => 2 px en -y (y hacia abajo en la imagen).
    ASSERT_TRUE(guider.pulse(GuideDirection::North, 100));
    EXPECT_EQ(cam.center_offset_x(), 2);
    EXPECT_EQ(cam.center_offset_y(), -2);

    // Oeste y Sur revierten los ejes.
    ASSERT_TRUE(guider.pulse(GuideDirection::West, 100));
    ASSERT_TRUE(guider.pulse(GuideDirection::South, 100));
    EXPECT_EQ(cam.center_offset_x(), 0);
    EXPECT_EQ(cam.center_offset_y(), 0);

    // Duración nula: no aceptada.
    EXPECT_FALSE(guider.pulse(GuideDirection::East, 0));
    cam.stop_capture();
}

TEST(MockMountGuiderTest, RotatedCameraPulseDirection) {
    MockCamera cam(128, 128);
    ASSERT_TRUE(cam.open());
    ASSERT_TRUE(cam.start_capture());

    MockMountGuider guider(cam, 10.0, 90.0); // θ=90°: Este apunta a +y
    ASSERT_TRUE(guider.pulse(GuideDirection::East, 500)); // 5 px
    EXPECT_EQ(cam.center_offset_x(), 0);
    EXPECT_EQ(cam.center_offset_y(), 5);
    cam.stop_capture();
}

TEST(MockMountGuiderTest, OffsetShiftsGeneratedDisk) {
    MockCamera cam(128, 128);
    ASSERT_TRUE(cam.open());
    ASSERT_TRUE(cam.start_capture());

    FrameHeader hdr{};
    std::vector<uint8_t> buf(128 * 128, 0);
    ASSERT_TRUE(cam.grab_frame(hdr, buf, 100));
    const auto base = compute_centroid_mono8(
        std::span<const uint8_t>(buf.data(), 128 * 128), 128, 128);
    ASSERT_TRUE(base.has_value());

    cam.set_center_offset(10, -6);
    ASSERT_TRUE(cam.grab_frame(hdr, buf, 100));
    const auto shifted = compute_centroid_mono8(
        std::span<const uint8_t>(buf.data(), 128 * 128), 128, 128);
    ASSERT_TRUE(shifted.has_value());

    // La oscilación de la MockCamera cambia ligeramente entre frames; el
    // desplazamiento de (10, -6) px domina el delta.
    EXPECT_NEAR(shifted->x - base->x, 10.0, 1.5);
    EXPECT_NEAR(shifted->y - base->y, -6.0, 1.5);
    cam.stop_capture();
}

TEST(MockMountGuiderTest, CalibrationEndToEndConverges) {
    constexpr uint32_t kRoi = 128;
    MockCamera cam(kRoi, kRoi);
    ASSERT_TRUE(cam.open());
    ASSERT_TRUE(cam.start_capture());
    cam.set_drift_enabled(false); // deriva congelada, como hace el panel Guía

    MockMountGuider guider(cam, 10.0, 0.0); // 10 px/s, sin rotación
    const auto measure = [&cam]() -> std::optional<Centroid> {
        FrameHeader hdr{};
        std::vector<uint8_t> buf(static_cast<std::size_t>(kRoi) * kRoi, 0);
        if (!cam.grab_frame(hdr, buf, 100)) {
            return std::nullopt;
        }
        return compute_centroid_mono8(std::span<const uint8_t>(buf.data(), buf.size()), kRoi,
                                      kRoi);
    };

    constexpr uint32_t kPulseMs = 200;
    CalibrationMeasurement m;
    auto base = measure();
    ASSERT_TRUE(base.has_value());

    ASSERT_TRUE(guider.pulse(GuideDirection::East, kPulseMs));
    auto after = measure();
    ASSERT_TRUE(after.has_value());
    m.east = {after->x - base->x, after->y - base->y};
    m.east_ms = kPulseMs;
    base = after;

    ASSERT_TRUE(guider.pulse(GuideDirection::West, kPulseMs));
    after = measure();
    ASSERT_TRUE(after.has_value());
    m.west = {after->x - base->x, after->y - base->y};
    m.west_ms = kPulseMs;
    base = after;

    ASSERT_TRUE(guider.pulse(GuideDirection::North, kPulseMs));
    after = measure();
    ASSERT_TRUE(after.has_value());
    m.north = {after->x - base->x, after->y - base->y};
    m.north_ms = kPulseMs;
    base = after;

    ASSERT_TRUE(guider.pulse(GuideDirection::South, kPulseMs));
    after = measure();
    ASSERT_TRUE(after.has_value());
    m.south = {after->x - base->x, after->y - base->y};
    m.south_ms = kPulseMs;
    base = after;

    const auto cal = calibrate_guider(m);
    ASSERT_TRUE(cal.has_value());
    EXPECT_NEAR(cal->ra_rate_px_s, 10.0, 0.5);
    EXPECT_NEAR(cal->dec_rate_px_s, 10.0, 0.5);
    EXPECT_NEAR(cal->angle_deg, 0.0, 2.0);

    const double target = static_cast<double>(kRoi) * 0.5;
    // Tras E/O/N/S el disco debe volver al centro.
    EXPECT_NEAR(base->x, target, 0.5);
    EXPECT_NEAR(base->y, target, 0.5);

    // Deriva simulada de +2 px en x: la corrección calibrada recentra el disco.
    ASSERT_TRUE(guider.pulse(GuideDirection::East, kPulseMs));
    auto drifted = measure();
    ASSERT_TRUE(drifted.has_value());
    GuiderConfig cfg;
    cfg.dead_zone_px = 0.5;
    cfg.max_pulse_ms = 500;
    const auto corr =
        compute_guide_correction(drifted->x - target, drifted->y - target, *cal, cfg);
    if (corr.ra_ms != 0) {
        ASSERT_TRUE(guider.pulse(corr.ra_ms > 0 ? GuideDirection::East : GuideDirection::West,
                                 static_cast<uint32_t>(corr.ra_ms < 0 ? -corr.ra_ms : corr.ra_ms)));
    }
    if (corr.dec_ms != 0) {
        ASSERT_TRUE(guider.pulse(corr.dec_ms > 0 ? GuideDirection::North : GuideDirection::South,
                                 static_cast<uint32_t>(corr.dec_ms < 0 ? -corr.dec_ms
                                                                       : corr.dec_ms)));
    }
    auto corrected = measure();
    ASSERT_TRUE(corrected.has_value());
    EXPECT_NEAR(corrected->x, target, 0.5);
    EXPECT_NEAR(corrected->y, target, 0.5);
    cam.stop_capture();
}


