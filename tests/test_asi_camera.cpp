// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "asi_camera.hpp"
#include "asi_st4_guider.hpp"

#include "planetcap/core/guider.hpp"

#include <gtest/gtest.h>

using namespace planetcap::asi;
using namespace planetcap::camera;

TEST(AsiRoiTest, AlignsWidthTo8HeightTo2AndStartToEven) {
    const Roi aligned = align_asi_roi(Roi{3, 5, 101, 33}, 1936, 1096);
    EXPECT_EQ(aligned.x, 2U);
    EXPECT_EQ(aligned.y, 4U);
    EXPECT_EQ(aligned.width, 96U);
    EXPECT_EQ(aligned.height, 32U);
    EXPECT_EQ(aligned.width % 8U, 0U);
    EXPECT_EQ(aligned.height % 2U, 0U);
}

TEST(AsiRoiTest, ClipsToSensorAndRejectsInvalidRoi) {
    // x=1930 deja solo 6 px de ancho útil (< 8): ROI inválido.
    const Roi out_of_bounds = align_asi_roi(Roi{1930, 1090, 64, 16}, 1936, 1096);
    EXPECT_EQ(out_of_bounds.width, 0U);
    EXPECT_EQ(out_of_bounds.height, 0U);

    const Roi clipped = align_asi_roi(Roi{1920, 1080, 64, 32}, 1936, 1096);
    EXPECT_EQ(clipped.x, 1920U);
    EXPECT_EQ(clipped.y, 1080U);
    EXPECT_EQ(clipped.width, 16U);
    EXPECT_EQ(clipped.height, 16U);

    // ROI completo de una ASI462MC (1936x1096) ya está alineado.
    const Roi full = align_asi_roi(Roi{0, 0, 1936, 1096}, 1936, 1096);
    EXPECT_EQ(full.width, 1936U);
    EXPECT_EQ(full.height, 1096U);

    EXPECT_EQ(align_asi_roi(Roi{0, 0, 0, 0}, 1936, 1096).width, 0U);
    EXPECT_EQ(align_asi_roi(Roi{0, 0, 16, 16}, 0, 0).width, 0U);
}

TEST(AsiFormatTest, MapsPixelFormatsAndBytesPerPixel) {
    EXPECT_EQ(to_asi_format(PixelFormat::Mono8), AsiImageFormat::Y8);
    EXPECT_EQ(to_asi_format(PixelFormat::Mono16), AsiImageFormat::Raw16);
    EXPECT_EQ(to_asi_format(PixelFormat::RGB24), AsiImageFormat::Rgb24);
    EXPECT_EQ(to_asi_format(PixelFormat::Raw8), AsiImageFormat::Raw8);
    EXPECT_EQ(to_asi_format(PixelFormat::Raw16), AsiImageFormat::Raw16);

    EXPECT_EQ(bytes_per_pixel(PixelFormat::Mono8), 1U);
    EXPECT_EQ(bytes_per_pixel(PixelFormat::Raw8), 1U);
    EXPECT_EQ(bytes_per_pixel(PixelFormat::Mono16), 2U);
    EXPECT_EQ(bytes_per_pixel(PixelFormat::Raw16), 2U);
    EXPECT_EQ(bytes_per_pixel(PixelFormat::RGB24), 3U);
}

TEST(AsiGuideTest, MapsGuideDirectionsOneToOne) {
    EXPECT_EQ(to_asi_guide_direction(GuideDirection::North), AsiGuideDir::North);
    EXPECT_EQ(to_asi_guide_direction(GuideDirection::South), AsiGuideDir::South);
    EXPECT_EQ(to_asi_guide_direction(GuideDirection::East), AsiGuideDir::East);
    EXPECT_EQ(to_asi_guide_direction(GuideDirection::West), AsiGuideDir::West);
}

#ifdef PLANETCAP_HAS_ZWO_ASI
TEST(AsiCameraTest, InvalidCameraCannotOpen) {
    AsiCamera camera(999);
    EXPECT_EQ(camera.camera_id(), 999);
    EXPECT_FALSE(camera.is_open());
    EXPECT_FALSE(camera.open());
    EXPECT_FALSE(camera.is_open());
    EXPECT_FALSE(camera.start_capture());
    planetcap::core::FrameHeader header{};
    std::span<uint8_t> empty;
    EXPECT_FALSE(camera.grab_frame(header, empty, 0));
}

TEST(AsiSt4GuiderTest, ReportsSt4OriginAndRejectsZeroPulse) {
    AsiSt4Guider guider(999);
    EXPECT_EQ(guider.origin(), planetcap::core::GuideOrigin::St4);
    EXPECT_EQ(guider.camera_id(), 999);
    EXPECT_TRUE(guider.is_connected());
    EXPECT_FALSE(guider.pulse(GuideDirection::East, 0));
    EXPECT_FALSE(guider.park());
    EXPECT_EQ(guider.dropped_pulses(), 0U);
}
#endif
