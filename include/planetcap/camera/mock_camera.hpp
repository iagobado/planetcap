// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "planetcap/camera/icamera.hpp"
#include <algorithm>
#include <atomic>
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

    // Desenfoque simulado (radio en píxeles; 0 = borde duro nítido). Lo usa la
    // UI para probar la curva de enfoque en vivo. Atómico (relaxed): lo
    // modifica el hilo GUI mientras grab_frame lo lee en el hilo de captura.
    void set_blur_radius(uint32_t radius) noexcept {
        blur_radius_.store(radius, std::memory_order_relaxed);
    }

    [[nodiscard]] uint32_t get_blur_radius() const noexcept {
        return blur_radius_.load(std::memory_order_relaxed);
    }

    // Desplazamiento del centro del disco (píxeles) para simular deriva y probar
    // pulsos de guiado E/O/N/S en vivo. Atómico (relaxed): lo modifica el hilo
    // GUI (o MockMountGuider) mientras grab_frame lo lee en el hilo de captura.
    // Por defecto (0, 0), de modo que el comportamiento original no cambia.
    void set_center_offset(int32_t dx, int32_t dy) noexcept {
        offset_x_.store(dx, std::memory_order_relaxed);
        offset_y_.store(dy, std::memory_order_relaxed);
    }

    void nudge_center(int32_t dx, int32_t dy) noexcept {
        offset_x_.fetch_add(dx, std::memory_order_relaxed);
        offset_y_.fetch_add(dy, std::memory_order_relaxed);
    }

    [[nodiscard]] int32_t center_offset_x() const noexcept {
        return offset_x_.load(std::memory_order_relaxed);
    }

    [[nodiscard]] int32_t center_offset_y() const noexcept {
        return offset_y_.load(std::memory_order_relaxed);
    }

    // Congela/activa la oscilación senoidal del disco (deriva simulada). Por
    // defecto activada (comportamiento original). El panel Guía la congela
    // mientras calibra/auto-guía para que el desplazamiento medido sea solo el
    // de los pulsos. Atómico (relaxed).
    void set_drift_enabled(bool enabled) noexcept {
        drift_enabled_.store(enabled, std::memory_order_relaxed);
    }

    [[nodiscard]] bool drift_enabled() const noexcept {
        return drift_enabled_.load(std::memory_order_relaxed);
    }

    // Dispersión atmosférica simulada en píxeles (solo modo RGB24): el disco
    // rojo se desplaza -d y el azul +d en X (el verde queda centrado), de modo
    // que la separación R–B medida es 2*d px con ángulo 0°. Por defecto 0 (sin
    // dispersión) y sin efecto en Mono8. Atómico (relaxed): lo modifica el hilo
    // GUI mientras grab_frame lo lee en el hilo de captura.
    void set_dispersion_px(int32_t px) noexcept {
        dispersion_px_.store(px, std::memory_order_relaxed);
    }

    [[nodiscard]] int32_t get_dispersion_px() const noexcept {
        return dispersion_px_.load(std::memory_order_relaxed);
    }

    bool set_pixel_format(PixelFormat format) override {
        if (format != PixelFormat::Mono8 && format != PixelFormat::RGB24) {
            // La mock genera Mono8 (preview) o RGB24 (prueba del asistente ADC).
            return false;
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

        const bool rgb = (format_ == PixelFormat::RGB24);
        const std::size_t pixels = static_cast<std::size_t>(roi_.width) * roi_.height;
        const std::size_t bpp = rgb ? 3U : 1U;
        const std::size_t frame_bytes = pixels * bpp;
        if (out_buffer.size() < frame_bytes) {
            return false;
        }

        // Fondo negro (5) en todos los canales.
        std::fill_n(out_buffer.data(), frame_bytes, static_cast<uint8_t>(5));

        // Dibujar un disco "planetario" que oscila suavemente. La oscilación
        // (deriva simulada) se puede congelar y el centro se desplaza con los
        // offsets atómicos para simular pulsos de guiado.
        const bool drift = drift_enabled_.load(std::memory_order_relaxed);
        const int32_t off_x = offset_x_.load(std::memory_order_relaxed);
        const int32_t off_y = offset_y_.load(std::memory_order_relaxed);
        const float cx =
            static_cast<float>(roi_.width) * 0.5F +
            (drift ? std::sin(static_cast<float>(sequence_id_) * 0.05F) * 20.0F : 0.0F) +
            static_cast<float>(off_x);
        const float cy =
            static_cast<float>(roi_.height) * 0.5F +
            (drift ? std::cos(static_cast<float>(sequence_id_) * 0.03F) * 15.0F : 0.0F) +
            static_cast<float>(off_y);
        const float radius = static_cast<float>(std::min(roi_.width, roi_.height)) * 0.2F;
        const uint32_t blur = blur_radius_.load(std::memory_order_relaxed);

        if (rgb) {
            // Modo RGB24: tres discos, uno por canal. Rojo y azul se desplazan
            // en sentidos opuestos según `dispersion_px_` (verde centrado). Los
            // centros se calculan en int32_t con signo para evitar
            // desbordamientos cerca de los bordes.
            const int32_t center_x = static_cast<int32_t>(std::lround(cx));
            const int32_t center_y = static_cast<int32_t>(std::lround(cy));
            const int32_t disp = dispersion_px_.load(std::memory_order_relaxed);
            const int32_t r_cx = center_x - disp;
            const int32_t b_cx = center_x + disp;
            const float r2 = radius * radius;
            for (uint32_t y = 0; y < roi_.height; ++y) {
                const int32_t iy = static_cast<int32_t>(y);
                const float dy = static_cast<float>(iy - center_y);
                uint8_t* row =
                    out_buffer.data() + static_cast<std::size_t>(y) * roi_.width * 3U;
                for (uint32_t x = 0; x < roi_.width; ++x) {
                    const int32_t ix = static_cast<int32_t>(x);
                    const float dxr = static_cast<float>(ix - r_cx);
                    const float dxg = static_cast<float>(ix - center_x);
                    const float dxb = static_cast<float>(ix - b_cx);
                    if (dxr * dxr + dy * dy <= r2) {
                        row[static_cast<std::size_t>(x) * 3U + 0U] = 220;
                    }
                    if (dxg * dxg + dy * dy <= r2) {
                        row[static_cast<std::size_t>(x) * 3U + 1U] = 220;
                    }
                    if (dxb * dxb + dy * dy <= r2) {
                        row[static_cast<std::size_t>(x) * 3U + 2U] = 220;
                    }
                }
            }
        } else if (blur == 0) {
            // Borde duro (comportamiento original, sin desenfoque).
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
        } else {
            // Borde suave radial de anchura `blur` px (simula desenfoque de
            // foco). Sin buffers temporales ni allocations.
            const float half = static_cast<float>(blur) * 0.5F;
            const float inner = std::max(0.0F, radius - half);
            const float outer = radius + half;
            const float inner2 = inner * inner;
            const float outer2 = outer * outer;
            const float inv_span = 1.0F / (outer - inner);
            for (uint32_t y = 0; y < roi_.height; ++y) {
                const float dy = static_cast<float>(y) - cy;
                uint8_t* row = out_buffer.data() + (static_cast<std::size_t>(y) * roi_.width);
                for (uint32_t x = 0; x < roi_.width; ++x) {
                    const float dx = static_cast<float>(x) - cx;
                    const float d2 = dx * dx + dy * dy;
                    if (d2 <= inner2) {
                        row[x] = 220;
                    } else if (d2 <= outer2) {
                        const float t = (std::sqrt(d2) - inner) * inv_span;
                        const float v = 220.0F + t * (5.0F - 220.0F);
                        row[x] = static_cast<uint8_t>(v + 0.5F);
                    }
                }
            }
        }

        const auto now = std::chrono::steady_clock::now().time_since_epoch();
        out_header = core::FrameHeader{
            .sequence_id = ++sequence_id_,
            .timestamp_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(now).count(),
            .width = roi_.width,
            .height = roi_.height,
            .bytes_per_pixel = static_cast<uint32_t>(bpp)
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
    std::atomic<uint32_t> blur_radius_{0};
    std::atomic<int32_t> offset_x_{0};
    std::atomic<int32_t> offset_y_{0};
    std::atomic<bool> drift_enabled_{true};
    std::atomic<int32_t> dispersion_px_{0};
};

} // namespace planetcap::camera
