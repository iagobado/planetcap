// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "planetcap/camera/icamera.hpp"
#include "planetcap/camera/mock_camera.hpp"
#include "planetcap/core/mount_guider.hpp"

#include <cmath>
#include <cstdint>

namespace planetcap::camera {

// Montura simulada para guiado: traduce cada pulso en un desplazamiento del
// centro del disco de la MockCamera, con una respuesta `rate_px_s` (px/s) y una
// rotación `angle_deg` de la cámara respecto a los ejes de la montura.
//
// Convención de ejes (y hacia abajo en la imagen):
//   Este  = (+cos θ, +sin θ)   (eje RA)
//   Oeste = -Este
//   Norte = (+sin θ, -cos θ)   (eje DEC)
//   Sur   = -Norte
// Con θ = 0: Este = +x, Norte = -y (arriba). Así la calibración puede recuperar
// tanto la tasa real (px/s) como el ángulo de rotación de la cámara.
//
// Thread-safety: no es thread-safe por sí misma; se usa desde el hilo GUI. El
// desplazamiento se aplica con MockCamera::nudge_center (atómico relaxed), por
// lo que es seguro frente al hilo de captura que ejecuta grab_frame.
class MockMountGuider final : public core::IMountGuider {
public:
    explicit MockMountGuider(MockCamera& camera,
                             double rate_px_s = 10.0,
                             double angle_deg = 0.0) noexcept
        : camera_(camera), rate_px_s_(rate_px_s), angle_deg_(angle_deg) {}

    [[nodiscard]] core::GuideOrigin origin() const noexcept override {
        return core::GuideOrigin::Mock;
    }

    bool pulse(GuideDirection direction, uint32_t duration_ms) override {
        if (duration_ms == 0 || !(rate_px_s_ > 0.0)) {
            return false;
        }
        const double px = rate_px_s_ * (static_cast<double>(duration_ms) / 1000.0);
        const double theta = angle_deg_ * (core::detail::kPi / 180.0);
        const double c = std::cos(theta);
        const double s = std::sin(theta);
        double dx = 0.0;
        double dy = 0.0;
        switch (direction) {
            case GuideDirection::East:
                dx = c;
                dy = s;
                break;
            case GuideDirection::West:
                dx = -c;
                dy = -s;
                break;
            case GuideDirection::North:
                dx = s;
                dy = -c;
                break;
            case GuideDirection::South:
                dx = -s;
                dy = c;
                break;
        }
        camera_.nudge_center(static_cast<int32_t>(std::lround(px * dx)),
                             static_cast<int32_t>(std::lround(px * dy)));
        return true;
    }

    [[nodiscard]] double rate_px_s() const noexcept { return rate_px_s_; }
    [[nodiscard]] double angle_deg() const noexcept { return angle_deg_; }

private:
    MockCamera& camera_;
    double rate_px_s_;
    double angle_deg_;
};

} // namespace planetcap::camera
