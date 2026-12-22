// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace planetcap::core {

// Vector 2D en píxeles (x derecha, y abajo) o en píxeles/segundo.
struct GuideVector {
    double x{0.0};
    double y{0.0};
};

// Origen del control de guiado (para el combo de la UI).
enum class GuideOrigin : uint8_t {
    Disabled = 0,
    Mock = 1,
    St4 = 2,
    Indi = 3,
};

// Parámetros de auto-guiado (todos con valor por defecto seguro).
struct GuiderConfig {
    double aggressiveness_percent{100.0}; // 0..100 % de la corrección aplicada
    double dead_zone_px{0.5};             // |error| por debajo del cual no se pulsa
    uint32_t max_pulse_ms{500};           // clamp de seguridad por pulso (ms)
    uint32_t min_pulse_ms{10};            // pulsos por debajo se descartan (anti-hammering)
    uint32_t pulse_interval_ms{1000};     // cadencia mínima entre correcciones (ms)
    uint32_t manual_pulse_ms{200};        // pulso manual/fallback y de calibración (ms)
};

// Mediciones (desplazamiento del centroide en px) tras la secuencia de calibración
// E / O / N / S, junto con la duración del pulso de prueba de cada dirección.
struct CalibrationMeasurement {
    GuideVector east{};
    GuideVector west{};
    GuideVector north{};
    GuideVector south{};
    uint32_t east_ms{0};
    uint32_t west_ms{0};
    uint32_t north_ms{0};
    uint32_t south_ms{0};
};

// Calibración derivada: respuesta real (px/s) de cada eje, direcciones unitarias
// (ra_dir = dirección del pulso Este, dec_dir = dirección del pulso Norte) y
// ángulo de rotación de la cámara respecto al eje +x de la imagen.
struct GuiderCalibration {
    bool valid{false};
    double ra_rate_px_s{0.0};
    double dec_rate_px_s{0.0};
    GuideVector ra_dir{1.0, 0.0};
    GuideVector dec_dir{0.0, -1.0};
    double angle_deg{0.0};
};

namespace detail {

constexpr double kPi = 3.14159265358979323846;

inline double vec_len(GuideVector v) noexcept { return std::hypot(v.x, v.y); }
inline GuideVector vec_scale(GuideVector v, double s) noexcept { return {v.x * s, v.y * s}; }
inline GuideVector vec_sub(GuideVector a, GuideVector b) noexcept { return {a.x - b.x, a.y - b.y}; }
inline double vec_dot(GuideVector a, GuideVector b) noexcept { return a.x * b.x + a.y * b.y; }

// Convierte una duración en ms (con signo) a pulso entero: descarta si |ms| está
// por debajo de min_pulse_ms, satura a max_pulse_ms y redondea al ms más próximo.
inline int32_t to_pulse_ms(double ms, const GuiderConfig& cfg) noexcept {
    if (!std::isfinite(ms)) {
        return 0;
    }
    const double mag = std::fabs(ms);
    if (mag < static_cast<double>(cfg.min_pulse_ms)) {
        return 0;
    }
    const double clamped = std::min(mag, static_cast<double>(cfg.max_pulse_ms));
    const long rounded = std::lround(clamped);
    const int32_t out = static_cast<int32_t>(rounded);
    return (ms < 0.0) ? -out : out;
}

} // namespace detail

// Deriva la respuesta px/s y el ángulo de la cámara a partir de los cuatro
// desplazamientos medidos. Usa la media simétrica (E - O)/2 y (N - S)/2. Devuelve
// std::nullopt si alguna duración es 0 o si un eje no muestra respuesta.
//
// Allocation-free; función pura (segura en cualquier hilo).
inline std::optional<GuiderCalibration> calibrate_guider(
    const CalibrationMeasurement& m) noexcept {
    if (m.east_ms == 0 || m.west_ms == 0 || m.north_ms == 0 || m.south_ms == 0) {
        return std::nullopt;
    }
    const GuideVector v_east = detail::vec_scale(m.east, 1000.0 / static_cast<double>(m.east_ms));
    const GuideVector v_west = detail::vec_scale(m.west, 1000.0 / static_cast<double>(m.west_ms));
    const GuideVector v_north =
        detail::vec_scale(m.north, 1000.0 / static_cast<double>(m.north_ms));
    const GuideVector v_south =
        detail::vec_scale(m.south, 1000.0 / static_cast<double>(m.south_ms));

    const GuideVector ra_axis = detail::vec_scale(detail::vec_sub(v_east, v_west), 0.5);
    const GuideVector dec_axis = detail::vec_scale(detail::vec_sub(v_north, v_south), 0.5);

    const double ra_rate = detail::vec_len(ra_axis);
    const double dec_rate = detail::vec_len(dec_axis);
    constexpr double kEps = 1e-6;
    if (ra_rate <= kEps || dec_rate <= kEps) {
        return std::nullopt;
    }

    GuiderCalibration cal;
    cal.valid = true;
    cal.ra_rate_px_s = ra_rate;
    cal.dec_rate_px_s = dec_rate;
    cal.ra_dir = detail::vec_scale(ra_axis, 1.0 / ra_rate);
    cal.dec_dir = detail::vec_scale(dec_axis, 1.0 / dec_rate);
    cal.angle_deg = std::atan2(cal.ra_dir.y, cal.ra_dir.x) * (180.0 / detail::kPi);
    return cal;
}

// Recomendación de pulso para un error (Δx, Δy) en píxeles.
// Signo: ra_ms > 0 => pulso Este; ra_ms < 0 => Oeste; dec_ms > 0 => Norte;
// dec_ms < 0 => Sur. La corrección es opuesta al error (lleva el planeta al
// centro), escalada por aggressiveness_percent y saturada a max_pulse_ms.
struct GuideCorrection {
    int32_t ra_ms{0};
    int32_t dec_ms{0};
};

// Con calibración válida: proyecta el error sobre los ejes RA/DEC calibrados,
// aplica zona muerta sobre la magnitud del error, agresividad y clamping.
//
// Allocation-free; función pura (segura en cualquier hilo).
inline GuideCorrection compute_guide_correction(double err_x,
                                                double err_y,
                                                const GuiderCalibration& cal,
                                                const GuiderConfig& cfg) noexcept {
    GuideCorrection out{};
    if (!cal.valid || cal.ra_rate_px_s <= 0.0 || cal.dec_rate_px_s <= 0.0) {
        return out;
    }
    if (std::hypot(err_x, err_y) < cfg.dead_zone_px) {
        return out;
    }
    const double aggr = std::clamp(cfg.aggressiveness_percent, 0.0, 100.0) / 100.0;
    const double proj_ra = detail::vec_dot({err_x, err_y}, cal.ra_dir);
    const double proj_dec = detail::vec_dot({err_x, err_y}, cal.dec_dir);
    const double ra_ms = (-proj_ra / cal.ra_rate_px_s) * 1000.0 * aggr;
    const double dec_ms = (-proj_dec / cal.dec_rate_px_s) * 1000.0 * aggr;
    out.ra_ms = detail::to_pulse_ms(ra_ms, cfg);
    out.dec_ms = detail::to_pulse_ms(dec_ms, cfg);
    return out;
}

// Fallback sin calibración: pulsa manual_pulse_ms (escalado por agresividad)
// sobre el eje de imagen dominante, en dirección opuesta al error.
//
// Allocation-free; función pura (segura en cualquier hilo).
inline GuideCorrection compute_guide_correction_fallback(double err_x,
                                                         double err_y,
                                                         const GuiderConfig& cfg) noexcept {
    GuideCorrection out{};
    if (std::hypot(err_x, err_y) < cfg.dead_zone_px) {
        return out;
    }
    const double aggr = std::clamp(cfg.aggressiveness_percent, 0.0, 100.0) / 100.0;
    const double pulse = static_cast<double>(cfg.manual_pulse_ms) * aggr;
    // Eje RA: Este = +x, por lo que el pulso es opuesto a err_x.
    // Eje DEC: Norte = -y (arriba), por lo que err_y < 0 (centroide arriba) se
    // corrige con un pulso Sur (dec_ms < 0).
    if (std::fabs(err_x) >= std::fabs(err_y)) {
        out.ra_ms = detail::to_pulse_ms((err_x < 0.0) ? pulse : -pulse, cfg);
    } else {
        out.dec_ms = detail::to_pulse_ms((err_y < 0.0) ? -pulse : pulse, cfg);
    }
    return out;
}

} // namespace planetcap::core
