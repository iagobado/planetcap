// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "planetcap/core/adc.hpp"
#include "planetcap/core/capture_engine.hpp"
#include "planetcap/core/centroid.hpp"
#include "planetcap/core/preview_buffer.hpp"
#include "planetcap/core/ring_buffer.hpp"

#include <QString>
#include <QTimer>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace planetcap::ui {

class PreviewWidget;
class HistogramWidget;

// Controlador del preview (hilo GUI).
//
// Es el único lector del PreviewBuffer: en cada tick (~30 Hz) intenta leer el
// último frame publicado por el consumidor del CaptureEngine, calcula su
// histograma, la métrica de nitidez y el centroide del planeta (todos
// allocation-free), lo sube al PreviewWidget y recalcula métricas (FPS de
// captura vs. render, % de uso del ring, dropped y errores). La nitidez se
// entrega por `on_focus`, el centroide (o std::nullopt si no hay señal) por
// `on_centroid` y la separación R–B del asistente ADC por `on_adc`.
//
// Soporta frames Mono8 (bytes_per_pixel == 1) y RGB24 (bytes_per_pixel == 3).
// En RGB24 calcula la separación R–B sobre el frame original y convierte a
// luma en un buffer scratch pre-dimensionado para el histograma, la nitidez, el
// centroide, el preview (GL_RED) y los snapshots.
//
// La copia del frame (try_read) y la subida a GPU ocurren fuera del hot path
// de captura; el hilo productor nunca se bloquea con esta clase. Sigue siendo
// el único lector del PreviewBuffer (SPSC).
//
// Thread-safety: debe usarse solo desde el hilo GUI. Internamente usa un
// QTimer miembro y llama a on_stats cada ~250 ms.
class PreviewController {
public:
    struct Stats {
        double capture_fps{0.0};
        double render_fps{0.0};
        double ring_usage_percent{0.0};
        std::size_t ring_size{0};
        std::size_t ring_capacity{0};
        uint64_t grabbed{0};
        uint64_t written{0};
        uint64_t dropped{0};
        uint64_t grab_errors{0};
        uint64_t write_errors{0};
    };

    PreviewController(core::PreviewBuffer& preview,
                      core::FrameRingBuffer& ring,
                      core::CaptureEngine& engine,
                      PreviewWidget& preview_widget,
                      HistogramWidget& histogram_widget,
                      std::function<void(const Stats&)> on_stats,
                      std::function<void(double)> on_focus,
                      std::function<void(const std::optional<core::Centroid>&)> on_centroid,
                      std::function<void(const std::optional<core::AdcSeparation>&)> on_adc);

    ~PreviewController();

    PreviewController(const PreviewController&) = delete;
    PreviewController& operator=(const PreviewController&) = delete;

    void start();
    void stop();

    // Guarda el último frame renderizado como PNG. Devuelve la ruta o QString
    // vacío si no hay frame o falla el guardado.
    [[nodiscard]] QString snapshot();

private:
    void tick();
    // Procesa un frame ya en formato Mono8/luma: histograma, nitidez, centroide,
    // subida al preview y contabilidad. `header` conserva el formato original
    // (lo usa snapshot() para saber si debe leer frame_ o luma_).
    void processMonoFrame(const core::FrameHeader& header, std::span<const uint8_t> mono);

    core::PreviewBuffer& preview_;
    core::FrameRingBuffer& ring_;
    core::CaptureEngine& engine_;
    PreviewWidget& preview_widget_;
    HistogramWidget& histogram_widget_;
    std::function<void(const Stats&)> on_stats_;
    std::function<void(double)> on_focus_;
    std::function<void(const std::optional<core::Centroid>&)> on_centroid_;
    std::function<void(const std::optional<core::AdcSeparation>&)> on_adc_;

    QTimer timer_;
    std::vector<uint8_t> frame_;
    // Buffer scratch para la conversión RGB24 → luma (pre-dimensionado a
    // max_frame_bytes/3 = width*height, sin realocaciones por tick).
    std::vector<uint8_t> luma_;
    std::array<uint32_t, 256> bins_{};
    core::FrameHeader last_header_{};
    bool last_valid_{false};

    std::chrono::steady_clock::time_point window_start_;
    uint64_t grabbed_at_window_start_{0};
    uint64_t rendered_in_window_{0};
};

} // namespace planetcap::ui
