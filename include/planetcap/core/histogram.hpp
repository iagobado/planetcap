// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include <algorithm>
#include <cstdint>
#include <span>

namespace planetcap::core {

// Calcula el histograma de una imagen Mono8 sobre 256 bins (valores 0..255).
// Escribe el resultado en `bins` (exactamente 256 elementos). Primer paso:
// pone `bins` a cero; después acumula una cuenta por nivel de intensidad.
//
// Allocation-free: el llamador aporta el buffer de salida.
// Thread-safety: función pura sobre sus argumentos; segura de llamar en cualquier hilo.
inline void compute_histogram_mono8(std::span<const uint8_t> frame,
                                    std::span<uint32_t, 256> bins) noexcept {
    std::fill(bins.begin(), bins.end(), 0U);
    for (const uint8_t pixel : frame) {
        ++bins[pixel];
    }
}

} // namespace planetcap::core
