// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "planetcap/core/centroid.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <optional>
#include <span>

namespace planetcap::core {

// Medición de dispersión atmosférica entre los canales Rojo y Azul de un frame
// RGB8. Guarda los centroides de cada canal y el vector de separación R→B.
//
// Convención de coordenadas (igual que Centroid): x hacia la derecha, y hacia
// abajo, origen en (0,0). `dx = b.x - r.x`, `dy = b.y - r.y`;
// `distance_px = hypot(dx, dy)`; `angle_deg` es el ángulo de atan2(dy, dx) en
// grados normalizado a [0, 360) (0° = el azul queda a la derecha del rojo,
// 90° = el azul queda por debajo del rojo).
struct AdcSeparation {
    Centroid r;
    Centroid g;
    Centroid b;
    double dx{0.0};
    double dy{0.0};
    double distance_px{0.0};
    double angle_deg{0.0};
};

// Calcula los centroides R, G y B de un frame RGB8 (3 bytes por píxel, orden
// R,G,B intercalados) y la separación R–B.
//
// Reutiliza el núcleo de `compute_centroid_mono8` aplicado a cada canal (mismo
// umbral automático `media + 2.5*sigma` si `threshold == 0` y mismo
// `min_pixels`). Devuelve std::nullopt si el span es demasiado corto para
// `width * height * 3`, si el canal R o el canal B no tienen señal suficiente o
// si las dimensiones son 0. El canal G es solo informativo (para el indicador
// visual): si no tiene señal se deja a cero y no invalida el resultado.
//
// Allocation-free (varias pasadas sobre el span, sin buffers temporales).
// Función pura sobre sus argumentos: segura en cualquier hilo.
inline std::optional<AdcSeparation> compute_adc_separation_rgb8(
    std::span<const uint8_t> frame,
    uint32_t width,
    uint32_t height,
    uint32_t threshold = 0,
    uint64_t min_pixels = 4) noexcept {
    if (width == 0 || height == 0) {
        return std::nullopt;
    }
    const std::size_t w = width;
    const std::size_t h = height;
    if (w > (std::numeric_limits<std::size_t>::max() / h)) {
        return std::nullopt;
    }
    const std::size_t pixels = w * h;
    if (pixels > (std::numeric_limits<std::size_t>::max() / 3)) {
        return std::nullopt;
    }
    if (frame.size() < pixels * 3) {
        return std::nullopt;
    }
    const uint8_t* data = frame.data();

    // Accesor de canal: mismo patrón que compute_centroid_mono16.
    auto channel = [data, w](std::size_t x, std::size_t y, std::size_t c) noexcept -> uint32_t {
        return static_cast<uint32_t>(data[(y * w + x) * 3 + c]);
    };

    const auto r = detail::compute_centroid_impl(
        w, h, static_cast<double>(threshold), min_pixels,
        [&channel](std::size_t x, std::size_t y) noexcept -> uint32_t {
            return channel(x, y, 0);
        });
    if (!r.has_value()) {
        return std::nullopt;
    }

    const auto b = detail::compute_centroid_impl(
        w, h, static_cast<double>(threshold), min_pixels,
        [&channel](std::size_t x, std::size_t y) noexcept -> uint32_t {
            return channel(x, y, 2);
        });
    if (!b.has_value()) {
        return std::nullopt;
    }

    const auto g = detail::compute_centroid_impl(
        w, h, static_cast<double>(threshold), min_pixels,
        [&channel](std::size_t x, std::size_t y) noexcept -> uint32_t {
            return channel(x, y, 1);
        });

    AdcSeparation out;
    out.r = *r;
    out.g = g.value_or(Centroid{});
    out.b = *b;
    out.dx = out.b.x - out.r.x;
    out.dy = out.b.y - out.r.y;
    out.distance_px = std::hypot(out.dx, out.dy);
    double angle =
        std::atan2(out.dy, out.dx) * (180.0 / std::numbers::pi);
    if (angle < 0.0) {
        angle += 360.0;
    }
    out.angle_deg = angle;
    return out;
}

} // namespace planetcap::core