// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "planetcap/camera/icamera.hpp"
#include "planetcap/core/frame_writer.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace planetcap::core {

// Especificación derivada de un PixelFormat para abrir un archivo SER.
// `pixel_depth_bits` es el número de bits por píxel que espera la cabecera SER.
struct PixelFormatSpec {
    uint32_t bytes_per_pixel{1};
    uint32_t pixel_depth_bits{8};
    SerColorId color_id{SerColorId::Mono};
};

// Mapea el formato de píxel de la cámara a los parámetros que necesita el
// escritor SER. Devuelve std::nullopt para Raw8/Raw16, cuyo patrón de Bayer no
// puede deducirse solo con PixelFormat (depende de la cámara); el llamador debe
// configuración específica o evitarlos en una secuencia.
// Función pura y thread-safe.
[[nodiscard]] inline std::optional<PixelFormatSpec> pixel_format_spec(
    camera::PixelFormat format) noexcept {
    switch (format) {
        case camera::PixelFormat::Mono8:
            return PixelFormatSpec{1, 8, SerColorId::Mono};
        case camera::PixelFormat::Mono16:
            return PixelFormatSpec{2, 16, SerColorId::Mono};
        case camera::PixelFormat::RGB24:
            return PixelFormatSpec{3, 24, SerColorId::RGB};
        case camera::PixelFormat::Raw8:
        case camera::PixelFormat::Raw16:
            return std::nullopt;
    }
    return std::nullopt;
}

// Un vídeo de la secuencia: objetivo + parámetros de cámara + límite.
// `frame_limit` y `duration_ms` son límites alternativos; al menos uno debe ser
// > 0. Si ambos lo son, el vídeo termina al cumplirse el primero.
struct CaptureStep {
    std::string target{"Planet"};   // Planeta/objetivo (nombre de la carpeta en disco)
    camera::Roi roi{};
    uint32_t exposure_us{5000};
    int32_t gain{100};
    camera::PixelFormat pixel_format{camera::PixelFormat::Mono8};
    uint64_t frame_limit{0};        // 0 => sin límite por número de frames
    uint32_t duration_ms{0};        // 0 => sin límite por duración
    // Metadatos de la cabecera SER
    std::string observer{"PlanetCap"};
    std::string instrument{};
    std::string telescope{};
};

// Secuencia ordenada de vídeos con pausa opcional entre ellos.
// No es thread-safe: se configura una sola vez antes de lanzar el
// SequenceRunner. No está pensada para el hot path (usa std::string/std::vector).
class CaptureSequence {
public:
    void add_step(CaptureStep step) { steps_.push_back(std::move(step)); }

    [[nodiscard]] std::vector<CaptureStep>& steps() noexcept { return steps_; }
    [[nodiscard]] const std::vector<CaptureStep>& steps() const noexcept { return steps_; }
    [[nodiscard]] std::size_t size() const noexcept { return steps_.size(); }
    [[nodiscard]] bool empty() const noexcept { return steps_.empty(); }

    // Pausa opcional (ms) entre un vídeo y el siguiente. No se aplica antes del
    // primer vídeo ni después del último.
    void set_pause_between_ms(uint32_t ms) noexcept { pause_between_ms_ = ms; }
    [[nodiscard]] uint32_t pause_between_ms() const noexcept { return pause_between_ms_; }

    // Devuelve un mensaje de error si la secuencia no es ejecutable, o
    // std::nullopt si es válida.
    [[nodiscard]] std::optional<std::string> validate() const {
        if (steps_.empty()) {
            return std::string("secuencia vacía");
        }
        for (std::size_t i = 0; i < steps_.size(); ++i) {
            const CaptureStep& step = steps_[i];
            if (step.target.empty()) {
                return "paso " + std::to_string(i) + ": target vacío";
            }
            if (step.frame_limit == 0 && step.duration_ms == 0) {
                return "paso " + std::to_string(i) + ": sin frame_limit ni duration_ms";
            }
            if (step.roi.width == 0 || step.roi.height == 0) {
                return "paso " + std::to_string(i) + ": ROI vacío";
            }
            if (!pixel_format_spec(step.pixel_format).has_value()) {
                return "paso " + std::to_string(i) +
                       ": pixel_format no soportado para SER (usar Mono8/Mono16/RGB24)";
            }
        }
        return std::nullopt;
    }

private:
    std::vector<CaptureStep> steps_;
    uint32_t pause_between_ms_{0};
};

} // namespace planetcap::core
