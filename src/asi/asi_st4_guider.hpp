// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "planetcap/camera/icamera.hpp"
#include "planetcap/core/mount_guider.hpp"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <stop_token>
#include <thread>

namespace planetcap::asi {

// Implementación de core::IMountGuider sobre el puerto ST4 del SDK ZWO ASI.
//
// pulse() NO bloquea: encola el pulso y un hilo worker propio (std::jthread)
// ejecuta la secuencia ASIPulseGuideOn -> espera(duration_ms) ->
// ASIPulseGuideOff. Un único worker consume la cola FIFO, de modo que nunca hay
// dos pulsos simultáneos ni un On sin su Off.
//
// Concurrencia:
// - pulse() puede llamarse desde cualquier hilo (se usa desde el hilo GUI y
//   desde el callback de on_pulse del GuidePanel).
// - La cola tiene capacidad fija (kMaxQueuedPulses) para acotar memoria y
//   pulsos acumulados; si está llena, pulse() devuelve false y descarta uno.
// - El destructor marca ready=false, pide parada al worker, despierta la espera
//   del pulso en curso (para no alargar el cierre), envía el Off pendiente y une
//   el hilo. Debe destruirse ANTES de cerrar la cámara (AsiCamera).
//
// No es *allocation-free* en el sentido de reservar por pulso: la cola está
// pre-asignada; las llamadas al SDK no reservan memoria en este contenedor.
class AsiSt4Guider final : public core::IMountGuider {
public:
    static constexpr std::size_t kMaxQueuedPulses = 8;

    // `camera_id` debe corresponder a una cámara ASI abierta con ST4.
    explicit AsiSt4Guider(int camera_id);
    ~AsiSt4Guider() override;

    AsiSt4Guider(const AsiSt4Guider&) = delete;
    AsiSt4Guider& operator=(const AsiSt4Guider&) = delete;
    AsiSt4Guider(AsiSt4Guider&&) = delete;
    AsiSt4Guider& operator=(AsiSt4Guider&&) = delete;

    [[nodiscard]] core::GuideOrigin origin() const noexcept override {
        return core::GuideOrigin::St4;
    }

    bool pulse(camera::GuideDirection direction, uint32_t duration_ms) override;

    [[nodiscard]] bool is_connected() const noexcept override;

    [[nodiscard]] int camera_id() const noexcept { return camera_id_; }

    // Pulsos descartados (cola llena o error del SDK); diagnóstico.
    [[nodiscard]] uint64_t dropped_pulses() const noexcept {
        return dropped_.load(std::memory_order_relaxed);
    }

private:
    struct Pulse {
        camera::GuideDirection direction{camera::GuideDirection::North};
        uint32_t duration_ms{0};
    };

    void run(std::stop_token st);

    int camera_id_;
    std::array<Pulse, kMaxQueuedPulses> queue_{};
    std::size_t head_{0};
    std::size_t count_{0};
    std::mutex mu_;
    std::condition_variable cv_;
    std::mutex stop_mu_;
    std::condition_variable stop_cv_;
    std::atomic<bool> ready_{false};
    std::atomic<uint64_t> dropped_{0};
    std::jthread worker_;
};

} // namespace planetcap::asi
