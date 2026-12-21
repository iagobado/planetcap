#include "planetcap/camera/mock_camera.hpp"
#include "planetcap/core/focus_metric.hpp"
#include "planetcap/core/ring_buffer.hpp"
#include <gtest/gtest.h>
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
