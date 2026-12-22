// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "planetcap/camera/icamera.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace planetcap::core {
class IMountGuider;
}

namespace planetcap::camera {
class MockCamera;
}

namespace planetcap::asi {
class AsiCamera;
class AsiSt4Guider;
} // namespace planetcap::asi

namespace planetcap::ui {

// Descripción de una cámara seleccionable en la UI (Mock o ZWO ASI detectada).
struct CameraDescriptor {
    std::string name;
    uint32_t max_width{0};
    uint32_t max_height{0};
    bool is_asi{false};
    bool has_st4_port{false};
    // false si su frame máximo no cabe en el ring/preview dimensionados al
    // arrancar (limitación: los buffers se reservan una sola vez).
    bool fits_buffers{true};
};

// Gestiona las cámaras disponibles (siempre la MockCamera en el índice 0 y, si
// se compiló con PLANETCAP_HAS_ZWO_ASI, las ZWO ASI conectadas) y cuál está
// activa, abriéndola y dejándola capturando.
//
// Thread-safety: solo hilo GUI. open_index()/close_current()/refresh() deben
// llamarse con el CaptureEngine parado (el llamador lo garantiza). Al cambiar
// de cámara, el AsiSt4Guider de la cámara anterior se destruye (une su worker)
// ANTES de cerrar la cámara.
//
// Memoria: no es *allocation-free* (gestión de UI/ciclo de vida), pero queda
// fuera del hot path de captura.
class CameraManager {
public:
    CameraManager();
    ~CameraManager();

    CameraManager(const CameraManager&) = delete;
    CameraManager& operator=(const CameraManager&) = delete;

    [[nodiscard]] const std::vector<CameraDescriptor>& descriptors() const noexcept {
        return descriptors_;
    }

    [[nodiscard]] std::size_t current_index() const noexcept { return current_; }

    // Peor caso de bytes por frame entre todas las cámaras detectadas (3 bytes
    // por píxel). Se usa para dimensionar FrameRingBuffer y PreviewBuffer.
    [[nodiscard]] std::size_t max_frame_bytes() const noexcept { return max_frame_bytes_; }

    // Abre la cámara `index` y la deja capturando. Devuelve false (y mantiene
    // la cámara anterior abierta, mejor esfuerzo) si no se puede abrir.
    [[nodiscard]] bool open_index(std::size_t index, std::string* error = nullptr);

    // Detiene/cierra la cámara activa (idempotente).
    void close_current();

    // Cámara activa (nunca nullptr tras el constructor).
    [[nodiscard]] camera::ICamera* current() noexcept;
    [[nodiscard]] camera::CameraInfo current_info() const;

    // Propietario persistente de la MockCamera (para cablear callbacks de
    // simulación) y MockCamera activa (nullptr si la activa es ASI).
    [[nodiscard]] camera::MockCamera* mock_camera() noexcept { return mock_.get(); }
    [[nodiscard]] camera::MockCamera* current_mock() noexcept;

    // Guiador ST4 de la cámara activa o nullptr si no aplica (Mock o ASI sin
    // puerto ST4). Se destruye antes de cerrar la cámara.
    [[nodiscard]] core::IMountGuider* st4_guider() noexcept;

    // Re-enumera cámaras ASI conectadas. Solo añade/elimina cámaras por el
    // final (si se cambia una cámara por otra en el mismo índice, reiniciar).
    [[nodiscard]] bool refresh(std::string* error = nullptr);

private:
    [[nodiscard]] camera::ICamera* camera_at(std::size_t index) noexcept;
    void setup_st4_for(std::size_t index);

    std::unique_ptr<camera::MockCamera> mock_;
#ifdef PLANETCAP_HAS_ZWO_ASI
    std::vector<std::unique_ptr<asi::AsiCamera>> asi_cameras_;
    std::unique_ptr<asi::AsiSt4Guider> st4_guider_;
#endif
    std::vector<CameraDescriptor> descriptors_;
    std::size_t current_{0};
    std::size_t max_frame_bytes_{0};
};

} // namespace planetcap::ui
