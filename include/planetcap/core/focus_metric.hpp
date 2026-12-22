// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace planetcap::core {

namespace detail {

// Calcula la media del Tenengrad (energía del gradiente Sobel 3x3) sobre el
// interior de la imagen, usando `get(x, y)` como acceso a píxel. Acumula en
// uint64_t (determinista) y devuelve la media por píxel interior como double.
//
// Precondición: w >= 3 y h >= 3 (el llamador lo garantiza). Allocation-free.
template <typename PixelGetter>
inline double focus_tenengrad(std::size_t w, std::size_t h, PixelGetter get) noexcept {
    uint64_t energy = 0;
    for (std::size_t y = 1; y + 1 < h; ++y) {
        for (std::size_t x = 1; x + 1 < w; ++x) {
            const int64_t p00 = get(x - 1, y - 1);
            const int64_t p01 = get(x, y - 1);
            const int64_t p02 = get(x + 1, y - 1);
            const int64_t p10 = get(x - 1, y);
            const int64_t p12 = get(x + 1, y);
            const int64_t p20 = get(x - 1, y + 1);
            const int64_t p21 = get(x, y + 1);
            const int64_t p22 = get(x + 1, y + 1);

            const int64_t gx = (p02 + 2 * p12 + p22) - (p00 + 2 * p10 + p20);
            const int64_t gy = (p20 + 2 * p21 + p22) - (p00 + 2 * p01 + p02);
            energy += static_cast<uint64_t>(gx * gx + gy * gy);
        }
    }
    const uint64_t count = static_cast<uint64_t>(w - 2) * static_cast<uint64_t>(h - 2);
    return static_cast<double>(energy) / static_cast<double>(count);
}

} // namespace detail

// Métrica de nitidez (Tenengrad) sobre una imagen Mono8.
// Devuelve la media de Gx^2 + Gy^2 (gradiente Sobel 3x3) sobre los píxeles
// interiores; es mayor cuanto más nítida es la imagen y ~independiente del
// tamaño del ROI (normalizada por número de píxeles). Devuelve 0.0 si el frame
// está vacío, es plano o sus dimensiones son menores que 3x3.
//
// Allocation-free: función pura sobre sus argumentos (segura en cualquier hilo).
inline double compute_focus_metric_mono8(std::span<const uint8_t> frame,
                                         uint32_t width,
                                         uint32_t height) noexcept {
    if (width < 3 || height < 3) {
        return 0.0;
    }
    const std::size_t w = width;
    const std::size_t h = height;
    if (frame.size() < w * h) {
        return 0.0;
    }
    const uint8_t* data = frame.data();
    return detail::focus_tenengrad(
        w, h, [data, w](std::size_t x, std::size_t y) noexcept -> int64_t {
            return static_cast<int64_t>(data[y * w + x]);
        });
}

// Métrica de nitidez (Tenengrad) sobre una imagen Mono16 little-endian
// (2 bytes por píxel). Misma definición y precondiciones que la versión Mono8:
// devuelve 0.0 si el frame está vacío, es plano, sus dimensiones son < 3x3 o
// el span no contiene `width * height * 2` bytes.
//
// Allocation-free: función pura sobre sus argumentos (segura en cualquier hilo).
inline double compute_focus_metric_mono16(std::span<const uint8_t> frame,
                                          uint32_t width,
                                          uint32_t height) noexcept {
    if (width < 3 || height < 3) {
        return 0.0;
    }
    const std::size_t w = width;
    const std::size_t h = height;
    if (frame.size() < w * h * 2) {
        return 0.0;
    }
    const uint8_t* data = frame.data();
    return detail::focus_tenengrad(
        w, h, [data, w](std::size_t x, std::size_t y) noexcept -> int64_t {
            const std::size_t off = (y * w + x) * 2;
            const uint16_t value = static_cast<uint16_t>(
                static_cast<uint16_t>(data[off]) |
                (static_cast<uint16_t>(data[off + 1]) << 8));
            return static_cast<int64_t>(value);
        });
}

} // namespace planetcap::core
