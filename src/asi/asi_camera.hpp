// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "planetcap/camera/icamera.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <span>

namespace planetcap::asi {

// Formato de imagen del SDK ZWO ASI, replicado aquí para no exponer
// ASICamera2.h en la cabecera (evita que la UI y los tests dependan del SDK).
enum class AsiImageFormat : uint8_t {
    Raw8,
    Rgb24,
    Raw16,
    Y8,
    Unsupported
};

// Dirección de guiado ST4 (se traduce a ASI_GUIDE_* dentro del .cpp).
enum class AsiGuideDir : uint8_t {
    North,
    South,
    East,
    West
};

// --- Funciones puras (testeables sin SDK ni hardware) ---

// Alinea el ROI a las restricciones de ASISetROIFormat/ASISetStartPos:
// - width múltiplo de 8 y height múltiplo de 2 (ASISetROIFormat);
// - x/y pares (ASISetStartPos).
// Recorta al sensor (max_width x max_height). Devuelve width/height == 0 si el
// ROI resultante no es válido (no cabe en el sensor).
//
// Allocation-free; función pura (segura en cualquier hilo).
[[nodiscard]] inline camera::Roi align_asi_roi(const camera::Roi& roi,
                                               uint32_t max_width,
                                               uint32_t max_height) noexcept {
    const auto align_down_even = [](uint32_t v) noexcept { return v & ~1U; };
    const auto align_down8 = [](uint32_t v) noexcept { return v & ~7U; };
    const uint32_t max_w = align_down8(max_width);
    const uint32_t max_h = align_down_even(max_height);
    if (max_w == 0 || max_h == 0) {
        return {};
    }
    const uint32_t x = align_down_even(roi.x);
    const uint32_t y = align_down_even(roi.y);
    if (x >= max_w || y >= max_h) {
        return {};
    }
    const uint32_t w = align_down8(std::min(roi.width, max_w - x));
    const uint32_t h = align_down_even(std::min(roi.height, max_h - y));
    if (w == 0 || h == 0) {
        return {};
    }
    return camera::Roi{.x = x, .y = y, .width = w, .height = h};
}

// Mapea PixelFormat de PlanetCap al formato de imagen del SDK.
//
// Allocation-free; función pura (segura en cualquier hilo).
[[nodiscard]] inline AsiImageFormat to_asi_format(camera::PixelFormat format) noexcept {
    switch (format) {
        case camera::PixelFormat::Mono8:
            return AsiImageFormat::Y8;
        case camera::PixelFormat::Mono16:
            return AsiImageFormat::Raw16;
        case camera::PixelFormat::RGB24:
            return AsiImageFormat::Rgb24;
        case camera::PixelFormat::Raw8:
            return AsiImageFormat::Raw8;
        case camera::PixelFormat::Raw16:
            return AsiImageFormat::Raw16;
    }
    return AsiImageFormat::Unsupported;
}

// Bytes por píxel de un PixelFormat (0 si no está soportado).
//
// Allocation-free; función pura (segura en cualquier hilo).
[[nodiscard]] inline uint32_t bytes_per_pixel(camera::PixelFormat format) noexcept {
    switch (format) {
        case camera::PixelFormat::Mono8:
        case camera::PixelFormat::Raw8:
            return 1U;
        case camera::PixelFormat::Mono16:
        case camera::PixelFormat::Raw16:
            return 2U;
        case camera::PixelFormat::RGB24:
            return 3U;
    }
    return 0U;
}

// Mapea GuideDirection de PlanetCap a la dirección ST4 del SDK.
//
// Allocation-free; función pura (segura en cualquier hilo).
[[nodiscard]] inline AsiGuideDir to_asi_guide_direction(camera::GuideDirection dir) noexcept {
    switch (dir) {
        case camera::GuideDirection::North:
            return AsiGuideDir::North;
        case camera::GuideDirection::South:
            return AsiGuideDir::South;
        case camera::GuideDirection::East:
            return AsiGuideDir::East;
        case camera::GuideDirection::West:
            return AsiGuideDir::West;
    }
    return AsiGuideDir::North;
}

// Cámara nativa ZWO ASI sobre el SDK C ASICamera2 (biblioteca planetcap_asi).
//
// Ciclo de vida: el constructor consulta ASIGetCameraProperty (sin abrir la
// cámara) para rellenar info() y el ROI por defecto; open() ejecuta
// ASIOpenCamera + ASIInitCamera, elige un formato soportado (preferentemente
// Y8/Mono8) y configura el ROI completo alineado. close() detiene la captura y
// ejecuta ASICloseCamera (idempotente; también en el destructor).
//
// Hot path: grab_frame() llama a ASIGetVideoData() escribiendo directamente en
// el buffer del llamador. No reserva memoria (allocation-free) ni toma mutex.
// ASIGetVideoData espera hasta timeout_ms por un frame nuevo.
//
// Concurrencia:
// - grab_frame() lo invoca solo el hilo productor del CaptureEngine.
// - set_roi()/set_pixel_format() deben llamarse con el motor parado (el
//   llamador lo garantiza, igual que con MockCamera): detienen/reanudan la
//   captura del SDK si estaba activa para poder aplicar ASISetROIFormat.
// - set_exposure_us()/set_gain()/info() están pensados para el hilo GUI.
// - El guiado ST4 no se hace aquí: lo encapsula AsiSt4Guider.
//
// Nota hardware: el SDK ZWO requiere reglas udev (`asi.rules`) para abrir las
// cámaras USB como usuario normal. Sin ellas, ejecutar como root o instalar
// las reglas del fabricante.
class AsiCamera final : public camera::ICamera {
public:
    // Crea el objeto para la cámara ASI de índice `camera_id` (0 = primera).
    explicit AsiCamera(int camera_id);
    ~AsiCamera() override;

    AsiCamera(const AsiCamera&) = delete;
    AsiCamera& operator=(const AsiCamera&) = delete;
    AsiCamera(AsiCamera&&) = delete;
    AsiCamera& operator=(AsiCamera&&) = delete;

    // Número de cámaras ASI conectadas (ASIGetNumOfConnectedCameras; 0 si no
    // hay ninguna o si el SDK devuelve error).
    [[nodiscard]] static int connected_count() noexcept;

    [[nodiscard]] int camera_id() const noexcept;
    [[nodiscard]] camera::CameraInfo info() const override;
    bool open() override;
    void close() override;
    [[nodiscard]] bool is_open() const override;

    bool set_roi(const camera::Roi& roi) override;
    [[nodiscard]] camera::Roi get_roi() const override;

    bool set_exposure_us(uint32_t exposure_us) override;
    [[nodiscard]] uint32_t get_exposure_us() const override;

    bool set_gain(int32_t gain) override;
    [[nodiscard]] int32_t get_gain() const override;

    bool set_pixel_format(camera::PixelFormat format) override;
    [[nodiscard]] camera::PixelFormat get_pixel_format() const override;

    bool start_capture() override;
    void stop_capture() override;

    bool grab_frame(core::FrameHeader& out_header,
                    std::span<uint8_t> out_buffer,
                    uint32_t timeout_ms) override;

private:
    struct Impl;

    void refresh_roi();
    bool apply_roi_format(const camera::Roi& roi, camera::PixelFormat format);

    std::unique_ptr<Impl> impl_;
    camera::CameraInfo info_;
    camera::Roi roi_;
    camera::PixelFormat format_{camera::PixelFormat::Mono8};
    uint32_t exposure_us_{5000};
    int32_t gain_{0};
    bool is_open_{false};
    bool capturing_{false};
    uint64_t sequence_id_{0};
};

} // namespace planetcap::asi
