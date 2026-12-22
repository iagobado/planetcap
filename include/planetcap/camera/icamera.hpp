// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "planetcap/core/ring_buffer.hpp"
#include <cstdint>
#include <span>
#include <string>

namespace planetcap::camera {

enum class PixelFormat : uint8_t {
    Mono8,
    Mono16,
    RGB24,
    Raw8,
    Raw16
};

struct Roi {
    uint32_t x{0};
    uint32_t y{0};
    uint32_t width{0};
    uint32_t height{0};
};

struct CameraInfo {
    std::string name;
    uint32_t max_width{0};
    uint32_t max_height{0};
    bool is_color{false};
    bool has_st4_port{false};
};

enum class GuideDirection : uint8_t {
    North,
    South,
    East,
    West
};

class ICamera {
public:
    virtual ~ICamera() = default;

    // Información y ciclo de vida
    [[nodiscard]] virtual CameraInfo info() const = 0;
    virtual bool open() = 0;
    virtual void close() = 0;
    [[nodiscard]] virtual bool is_open() const = 0;

    // Configuración de captura
    virtual bool set_roi(const Roi& roi) = 0;
    [[nodiscard]] virtual Roi get_roi() const = 0;

    virtual bool set_exposure_us(uint32_t exposure_us) = 0;
    [[nodiscard]] virtual uint32_t get_exposure_us() const = 0;

    virtual bool set_gain(int32_t gain) = 0;
    [[nodiscard]] virtual int32_t get_gain() const = 0;

    virtual bool set_pixel_format(PixelFormat format) = 0;
    [[nodiscard]] virtual PixelFormat get_pixel_format() const = 0;

    // Control de streaming (bucle crítico)
    virtual bool start_capture() = 0;
    virtual void stop_capture() = 0;

    // Captura de un frame en un buffer pre-asignado (cero allocations).
    // Devuelve true si se capturó un frame nuevo dentro de timeout_ms.
    virtual bool grab_frame(core::FrameHeader& out_header,
                            std::span<uint8_t> out_buffer,
                            uint32_t timeout_ms) = 0;

    // Guiado ST4 opcional (por defecto no soportado)
    virtual bool pulse_guide(GuideDirection /*direction*/, uint32_t /*duration_ms*/) {
        return false;
    }
};

} // namespace planetcap::camera
