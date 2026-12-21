#pragma once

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
// entrega por `on_focus` y el centroide (o std::nullopt si no hay señal) por
// `on_centroid`.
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
                      std::function<void(const std::optional<core::Centroid>&)> on_centroid);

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

    core::PreviewBuffer& preview_;
    core::FrameRingBuffer& ring_;
    core::CaptureEngine& engine_;
    PreviewWidget& preview_widget_;
    HistogramWidget& histogram_widget_;
    std::function<void(const Stats&)> on_stats_;
    std::function<void(double)> on_focus_;
    std::function<void(const std::optional<core::Centroid>&)> on_centroid_;

    QTimer timer_;
    std::vector<uint8_t> frame_;
    std::array<uint32_t, 256> bins_{};
    core::FrameHeader last_header_{};
    bool last_valid_{false};

    std::chrono::steady_clock::time_point window_start_;
    uint64_t grabbed_at_window_start_{0};
    uint64_t rendered_in_window_{0};
};

} // namespace planetcap::ui
