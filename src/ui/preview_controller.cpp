#include "preview_controller.hpp"

#include "histogram_widget.hpp"
#include "preview_widget.hpp"

#include "planetcap/core/centroid.hpp"
#include "planetcap/core/focus_metric.hpp"
#include "planetcap/core/histogram.hpp"

#include <QDateTime>
#include <QDir>
#include <QImage>

#include <span>

namespace planetcap::ui {

PreviewController::PreviewController(core::PreviewBuffer& preview,
                                     core::FrameRingBuffer& ring,
                                     core::CaptureEngine& engine,
                                     PreviewWidget& preview_widget,
                                     HistogramWidget& histogram_widget,
                                     std::function<void(const Stats&)> on_stats,
                                     std::function<void(double)> on_focus,
                                     std::function<void(const std::optional<core::Centroid>&)>
                                         on_centroid)
    : preview_(preview),
      ring_(ring),
      engine_(engine),
      preview_widget_(preview_widget),
      histogram_widget_(histogram_widget),
      on_stats_(std::move(on_stats)),
      on_focus_(std::move(on_focus)),
      on_centroid_(std::move(on_centroid)),
      frame_(preview.max_frame_bytes(), 0),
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
        const bool mono8 = (header.bytes_per_pixel == 1) && header.width > 0 && header.height > 0;
        if (mono8) {
            const std::size_t nbytes = static_cast<std::size_t>(header.width) * header.height;
            if (nbytes <= frame_.size()) {
                const std::span<const uint8_t> span(frame_.data(), nbytes);
                core::compute_histogram_mono8(span, bins_);
                histogram_widget_.setHistogram(bins_);
                const double focus =
                    core::compute_focus_metric_mono8(span, header.width, header.height);
                if (on_focus_) {
                    on_focus_(focus);
                }
                if (on_centroid_) {
                    on_centroid_(
                        core::compute_centroid_mono8(span, header.width, header.height));
                }
                preview_widget_.uploadFrame(header.width, header.height, span);
                last_header_ = header;
                last_valid_ = true;
                ++rendered_in_window_;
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

QString PreviewController::snapshot() {
    if (!last_valid_) {
        return {};
    }
    const int w = static_cast<int>(last_header_.width);
    const int h = static_cast<int>(last_header_.height);
    const std::size_t nbytes = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    if (w <= 0 || h <= 0 || nbytes > frame_.size()) {
        return {};
    }

    const QString name = QStringLiteral("planetcap_snapshot_%1.png")
                             .arg(QDateTime::currentDateTime().toString(
                                 QStringLiteral("yyyyMMdd-HHmmss-zzz")));
    const QString path = QDir::current().filePath(name);

    const QImage image(frame_.data(), w, h, w, QImage::Format_Grayscale8);
    if (!image.save(path, "PNG")) {
        return {};
    }
    return path;
}

} // namespace planetcap::ui
