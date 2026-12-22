// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "planetcap/camera/icamera.hpp"
#include "planetcap/core/guider.hpp"

#include <cstdint>

namespace planetcap::core {

// Interfaz abstracta de control de montura para guiado.
//
// Mantiene el hardware (ST4 vía SDK de cámara, INDI PulseGuide, o una montura
// simulada) detrás de una interfaz, de modo que la lógica de auto-guiado y la
// UI no dependan de hardware real y sean testeables en CI. La implementación
// concreta decide si el pulso se traduce en GPIO/ST4, en un comando INDI o en
// un desplazamiento simulado.
//
// Thread-safety: la implementación concreta debe documentar si pulse() puede
// llamarse desde un hilo distinto al de captura (aquí solo se usa desde el hilo
// GUI en la simulación).
class IMountGuider {
public:
    virtual ~IMountGuider() = default;

    // Origen que representa esta implementación.
    [[nodiscard]] virtual GuideOrigin origin() const noexcept = 0;

    // Envía un pulso de guiado de `duration_ms` ms en la dirección indicada.
    // Devuelve true si el pulso se aceptó.
    virtual bool pulse(camera::GuideDirection direction, uint32_t duration_ms) = 0;

    // Aparca la montura si la implementación lo soporta (p. ej. INDI Park).
    // Por defecto devuelve false (no soportado).
    virtual bool park() { return false; }

    // True si la montura está lista para recibir pulsos. Las implementaciones
    // simuladas están siempre listas; la implementación INDI devuelve true solo
    // tras completar la conexión con indiserver.
    [[nodiscard]] virtual bool is_connected() const noexcept { return true; }
};

} // namespace planetcap::core
