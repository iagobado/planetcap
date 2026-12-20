#pragma once

#include "planetcap/camera/icamera.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>

namespace planetcap::camera {

class MockCamera final : public ICamera {
public:
    explicit MockCamera(uint32_t width = 640, uint32_t height = 480)
        : info_{
              .name = "PlanetCap Virtual Mock Camera",
              .max_width = width,
              .max_height = height,
              .is_color = false,
              .has_st4_port = true
          },
          roi_{.x = 0, .y = 0, .width = width, .height = height} {}

    [[nodiscard]] CameraInfo info() const override { return info_; }

    bool open() override {
        is_open_ = true;
        return true;
    }

    void close() override {
        stop_capture();
        is_open_ = false;
    }

    [[nodiscard]] bool is_open() const override { return is_open_; }

    bool set_roi(const Roi& roi) override {
        if (roi.width == 0 || roi.height == 0 ||
            roi.x + roi.width > info_.max_width ||
            roi.y + roi.height > info_.max_height) {
            return false;
        }
        roi_ = roi;
        return true;
    }

    [[nodiscard]] Roi get_roi() const override { return roi_; }

    bool set_exposure_us(uint32_t exposure_us) override {
        exposure_us_ = exposure_us;
        return true;
    }

    [[nodiscard]] uint32_t get_exposure_us() const override { return exposure_us_; }

    bool set_gain(int32_t gain) override {
        gain_ = gain;
        return true;
    }

    [[nodiscard]] int32_t get_gain() const override { return gain_; }

    bool set_pixel_format(PixelFormat format) override {
        if (format != PixelFormat::Mono8) {
            return false; // Por simplicidad inicial, la mock genera Mono8
        }
        format_ = format;
        return true;
    }

    [[nodiscard]] PixelFormat get_pixel_format() const override { return format_; }

    bool start_capture() override {
        if (!is_open_) {
            return false;
        }
        capturing_ = true;
        return true;
    }

    void stop_capture() override { capturing_ = false; }

    bool grab_frame(core::FrameHeader& out_header,
                    std::span<uint8_t> out_buffer,
                    uint32_t /*timeout_ms*/) override {
        if (!capturing_) {
            return false;
        }

        const std::size_t frame_bytes = static_cast<std::size_t>(roi_.width) * roi_.height;
        if (out_buffer.size() < frame_bytes) {
            return false;
        }

        // Fondo negro
        std::fill_n(out_buffer.data(), frame_bytes, static_cast<uint8_t>(5));

        // Dibujar un disco "planetario" que oscila suavemente
        const float cx = static_cast<float>(roi_.width) * 0.5F +
                         std::sin(static_cast<float>(sequence_id_) * 0.05F) * 20.0F;
        const float cy = static_cast<float>(roi_.height) * 0.5F +
                         std::cos(static_cast<float>(sequence_id_) * 0.03F) * 15.0F;
        const float radius = static_cast<float>(std::min(roi_.width, roi_.height)) * 0.2F;
        const float r2 = radius * radius;

        for (uint32_t y = 0; y < roi_.height; ++y) {
            const float dy = static_cast<float>(y) - cy;
            uint8_t* row = out_buffer.data() + (static_cast<std::size_t>(y) * roi_.width);
            for (uint32_t x = 0; x < roi_.width; ++x) {
                const float dx = static_cast<float>(x) - cx;
                if ((dx * dx + dy * dy) <= r2) {
                    row[x] = 220;
                }
            }
        }

        const auto now = std::chrono::steady_clock::now().time_since_epoch();
        out_header = core::FrameHeader{
            .sequence_id = ++sequence_id_,
            .timestamp_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(now).count(),
            .width = roi_.width,
            .height = roi_.height,
            .bytes_per_pixel = 1
        };

        return true;
    }

private:
    CameraInfo info_;
    Roi roi_;
    PixelFormat format_{PixelFormat::Mono8};
    uint32_t exposure_us_{5000};
    int32_t gain_{100};
    bool is_open_{false};
    bool capturing_{false};
    uint64_t sequence_id_{0};
};

} // namespace planetcap::camera
