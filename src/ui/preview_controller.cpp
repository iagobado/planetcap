// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "preview_controller.hpp"

#include "histogram_widget.hpp"
#include "preview_widget.hpp"

#include "planetcap/core/centroid.hpp"
#include "planetcap/core/focus_metric.hpp"
#include "planetcap/core/histogram.hpp"

#include <QDateTime>
#include <QDir>
#include <QImage>

#include <limits>
#include <span>

namespace planetcap::ui {

PreviewController::PreviewController(
    core::PreviewBuffer& preview,
    core::FrameRingBuffer& ring,
    core::CaptureEngine& engine,
    PreviewWidget& preview_widget,
    HistogramWidget& histogram_widget,
    std::function<void(const Stats&)> on_stats,
    std::function<void(double)> on_focus,
    std::function<void(const std::optional<core::Centroid>&)> on_centroid,
    std::function<void(const std::optional<core::AdcSeparation>&)> on_adc)
    : preview_(preview),
      ring_(ring),
      engine_(engine),
      preview_widget_(preview_widget),
      histogram_widget_(histogram_widget),
      on_stats_(std::move(on_stats)),
      on_focus_(std::move(on_focus)),
      on_centroid_(std::move(on_centroid)),
      on_adc_(std::move(on_adc)),
      frame_(preview.max_frame_bytes(), 0),
      luma_(preview.max_frame_bytes() / 3, 0),
      window_start_(std::chrono::steady_clock::now()) {
    timer_.setInterval(33); // ~30 Hz de refresco de UI
    QObject::connect(&timer_, &QTimer::timeout, &timer_, [this] { tick(); });
}

PreviewController::~PreviewController() {
    stop();
}

void PreviewController::start() {
    window_start_ = std::chrono::steady_clock::now();
    grabbed_at_window_start_ = engine_.grabbed_frames();
    rendered_in_window_ = 0;
    timer_.start();
}

void PreviewController::stop() {
    timer_.stop();
}

void PreviewController::tick() {
    core::FrameHeader header{};
    if (preview_.try_read(header, frame_)) {
        const bool has_dims = header.width > 0 && header.height > 0;
        const bool mono8 = has_dims && header.bytes_per_pixel == 1;
        const bool rgb24 = has_dims && header.bytes_per_pixel == 3;
        if (mono8) {
            const std::size_t nbytes = static_cast<std::size_t>(header.width) * header.height;
            if (nbytes <= frame_.size()) {
                processMonoFrame(header, std::span<const uint8_t>(frame_.data(), nbytes));
                if (on_adc_) {
                    on_adc_(std::nullopt);
                }
            }
        } else if (rgb24) {
            const std::size_t pixels = static_cast<std::size_t>(header.width) * header.height;
            if (pixels <= (std::numeric_limits<std::size_t>::max() / 3)) {
                const std::size_t nbytes = pixels * 3;
                if (nbytes <= frame_.size() && pixels <= luma_.size()) {
                    const std::span<const uint8_t> rgb(frame_.data(), nbytes);
                    if (on_adc_) {
                        on_adc_(core::compute_adc_separation_rgb8(rgb, header.width,
                                                                  header.height));
                    }
                    // Conversión RGB → luma (BT.601) en el buffer scratch, para
                    // reutilizar histograma/nitidez/centroide/preview (GL_RED).
                    for (std::size_t i = 0; i < pixels; ++i) {
                        const uint32_t r = rgb[i * 3 + 0];
                        const uint32_t g = rgb[i * 3 + 1];
                        const uint32_t b = rgb[i * 3 + 2];
                        luma_[i] = static_cast<uint8_t>(
                            (299U * r + 587U * g + 114U * b + 500U) / 1000U);
                    }
                    processMonoFrame(header, std::span<const uint8_t>(luma_.data(), pixels));
                }
            }
        }
    }

    const auto now = std::chrono::steady_clock::now();
    const double elapsed = std::chrono::duration<double>(now - window_start_).count();
    if (elapsed < 0.25) {
        return;
    }

    Stats s;
    const uint64_t grabbed_now = engine_.grabbed_frames();
    s.capture_fps = static_cast<double>(grabbed_now - grabbed_at_window_start_) / elapsed;
    s.render_fps = static_cast<double>(rendered_in_window_) / elapsed;
    s.ring_size = ring_.size();
    s.ring_capacity = ring_.capacity();
    s.ring_usage_percent = (s.ring_capacity > 0)
                               ? (100.0 * static_cast<double>(s.ring_size) /
                                  static_cast<double>(s.ring_capacity))
                               : 0.0;
    s.grabbed = grabbed_now;
    s.written = engine_.written_frames();
    s.dropped = engine_.dropped_frames();
    s.grab_errors = engine_.grab_errors();
    s.write_errors = engine_.write_errors();

    window_start_ = now;
    grabbed_at_window_start_ = grabbed_now;
    rendered_in_window_ = 0;

    if (on_stats_) {
        on_stats_(s);
    }
}

void PreviewController::processMonoFrame(const core::FrameHeader& header,
                                         std::span<const uint8_t> mono) {
    core::compute_histogram_mono8(mono, bins_);
    histogram_widget_.setHistogram(bins_);
    const double focus =
        core::compute_focus_metric_mono8(mono, header.width, header.height);
    if (on_focus_) {
        on_focus_(focus);
    }
    if (on_centroid_) {
        on_centroid_(core::compute_centroid_mono8(mono, header.width, header.height));
    }
    preview_widget_.uploadFrame(header.width, header.height, mono);
    last_header_ = header;
    last_valid_ = true;
    ++rendered_in_window_;
}

QString PreviewController::snapshot() {
    if (!last_valid_) {
        return {};
    }
    const int w = static_cast<int>(last_header_.width);
    const int h = static_cast<int>(last_header_.height);
    const std::size_t pixels =
        static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    if (w <= 0 || h <= 0) {
        return {};
    }

    // El snapshot siempre es un PNG en escala de grises: en Mono8 lee `frame_`
    // y en RGB24 lee la luma ya convertida en `luma_`.
    const uint8_t* mono = nullptr;
    if (last_header_.bytes_per_pixel == 1 && pixels <= frame_.size()) {
        mono = frame_.data();
    } else if (last_header_.bytes_per_pixel == 3 && pixels <= luma_.size()) {
        mono = luma_.data();
    } else {
        return {};
    }

    const QString name = QStringLiteral("planetcap_snapshot_%1.png")
                             .arg(QDateTime::currentDateTime().toString(
                                 QStringLiteral("yyyyMMdd-HHmmss-zzz")));
    const QString path = QDir::current().filePath(name);

    const QImage image(mono, w, h, w, QImage::Format_Grayscale8);
    if (!image.save(path, "PNG")) {
        return {};
    }
    return path;
}

} // namespace planetcap::ui
