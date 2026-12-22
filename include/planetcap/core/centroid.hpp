// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>

namespace planetcap::core {

// Resultado del cálculo de centro de masa de una mancha brillante.
// Coordenadas en píxeles (x hacia la derecha, y hacia abajo, origen en (0,0)).
struct Centroid {
    double x{0.0};
    double y{0.0};
    uint64_t pixels{0};           // nº de píxeles por encima del umbral
    double total_intensity{0.0};  // suma de intensidad en exceso (v - umbral)
};

namespace detail {

// Núcleo común de centroide: recibe un accesor `get(x, y)` que devuelve la
// intensidad del píxel como entero. Umbral `threshold > 0` fijo; `threshold <= 0`
// automático (media + 2.5 * desviación típica de toda la imagen). El centro de
// masa se pondera por el exceso de intensidad (v - umbral) de los píxeles que
// superan estrictamente el umbral.
//
// Allocation-free (varias pasadas sobre el accesor, sin buffers temporales).
// Función pura sobre sus argumentos: segura en cualquier hilo.
template <typename PixelGetter>
inline std::optional<Centroid> compute_centroid_impl(std::size_t w,
                                                     std::size_t h,
                                                     double threshold,
                                                     uint64_t min_pixels,
                                                     PixelGetter get) noexcept {
    if (w == 0 || h == 0 || w > (std::numeric_limits<std::size_t>::max() / h)) {
        return std::nullopt;
    }
    const std::size_t count = w * h;
    if (count == 0) {
        return std::nullopt;
    }

    double thr = threshold;
    if (threshold <= 0.0) {
        // Umbral automático: media + 2.5 * sigma (dos pasadas, determinista).
        uint64_t sum = 0;
        for (std::size_t y = 0; y < h; ++y) {
            for (std::size_t x = 0; x < w; ++x) {
                sum += static_cast<uint64_t>(get(x, y));
            }
        }
        const double mean = static_cast<double>(sum) / static_cast<double>(count);
        double var = 0.0;
        for (std::size_t y = 0; y < h; ++y) {
            for (std::size_t x = 0; x < w; ++x) {
                const double d = static_cast<double>(get(x, y)) - mean;
                var += d * d;
            }
        }
        const double sigma = std::sqrt(var / static_cast<double>(count));
        thr = mean + 2.5 * sigma;
    }

    double sum_w = 0.0;
    double sum_wx = 0.0;
    double sum_wy = 0.0;
    uint64_t pixels = 0;
    for (std::size_t y = 0; y < h; ++y) {
        for (std::size_t x = 0; x < w; ++x) {
            const double v = static_cast<double>(get(x, y));
            if (v > thr) {
                const double weight = v - thr;
                sum_w += weight;
                sum_wx += weight * static_cast<double>(x);
                sum_wy += weight * static_cast<double>(y);
                ++pixels;
            }
        }
    }

    if (sum_w <= 0.0 || pixels < min_pixels) {
        return std::nullopt;
    }

    Centroid out;
    out.x = sum_wx / sum_w;
    out.y = sum_wy / sum_w;
    out.pixels = pixels;
    out.total_intensity = sum_w;
    return out;
}

} // namespace detail

// Centro de masa de una imagen Mono8.
// `threshold == 0` => umbral automático (media + 2.5*sigma); cualquier valor
// > 0 lo fija explícitamente. Devuelve std::nullopt si no hay píxeles por
// encima del umbral, si hay menos de `min_pixels` (por defecto 4, para no
// confundir un píxel caliente o ruido con señal) o si el span es demasiado
// corto para `width * height`.
//
// Allocation-free: función pura sobre sus argumentos (segura en cualquier hilo).
inline std::optional<Centroid> compute_centroid_mono8(std::span<const uint8_t> frame,
                                                      uint32_t width,
                                                      uint32_t height,
                                                      uint32_t threshold = 0,
                                                      uint64_t min_pixels = 4) noexcept {
    if (width == 0 || height == 0) {
        return std::nullopt;
    }
    const std::size_t w = width;
    const std::size_t h = height;
    if (frame.size() < w * h) {
        return std::nullopt;
    }
    const uint8_t* data = frame.data();
    return detail::compute_centroid_impl(
        w, h, static_cast<double>(threshold), min_pixels,
        [data, w](std::size_t x, std::size_t y) noexcept -> uint32_t {
            return static_cast<uint32_t>(data[y * w + x]);
        });
}

// Centro de masa de una imagen Mono16 little-endian (2 bytes por píxel).
// Misma semántica, umbral automático y precondiciones que compute_centroid_mono8
// (exige `width * height * 2` bytes en el span).
//
// Allocation-free: función pura sobre sus argumentos (segura en cualquier hilo).
inline std::optional<Centroid> compute_centroid_mono16(std::span<const uint8_t> frame,
                                                       uint32_t width,
                                                       uint32_t height,
                                                       uint32_t threshold = 0,
                                                       uint64_t min_pixels = 4) noexcept {
    if (width == 0 || height == 0) {
        return std::nullopt;
    }
    const std::size_t w = width;
    const std::size_t h = height;
    if (frame.size() < w * h * 2) {
        return std::nullopt;
    }
    const uint8_t* data = frame.data();
    return detail::compute_centroid_impl(
        w, h, static_cast<double>(threshold), min_pixels,
        [data, w](std::size_t x, std::size_t y) noexcept -> uint32_t {
            const std::size_t off = (y * w + x) * 2;
            return static_cast<uint32_t>(static_cast<uint16_t>(data[off]) |
                                         (static_cast<uint16_t>(data[off + 1]) << 8));
        });
}

} // namespace planetcap::core
