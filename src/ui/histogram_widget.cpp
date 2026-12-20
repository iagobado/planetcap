#include "histogram_widget.hpp"

#include <QColor>
#include <QPainter>
#include <QPaintEvent>

#include <algorithm>

namespace planetcap::ui {

HistogramWidget::HistogramWidget(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(120);
}

void HistogramWidget::setHistogram(const std::array<uint32_t, 256>& bins) {
    bins_ = bins;
    uint32_t m = 0;
    for (const uint32_t b : bins_) {
        m = std::max(m, b);
    }
    max_ = m;
    update();
}

void HistogramWidget::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    p.fillRect(rect(), QColor(16, 16, 20));

    const int w = width();
    const int h = height();
    if (w <= 0 || h <= 0 || max_ == 0) {
        return;
    }

    p.setPen(Qt::NoPen);
    p.setBrush(QColor(220, 60, 60));

    for (int i = 0; i < 256; ++i) {
        const int x0 = (i * w) / 256;
        const int x1 = ((i + 1) * w) / 256;
        const int bar_h =
            static_cast<int>((static_cast<double>(bins_[static_cast<std::size_t>(i)]) / max_) *
                             static_cast<double>(h - 2));
        if (bar_h > 0) {
            p.drawRect(x0, h - bar_h, std::max(1, x1 - x0), bar_h);
        }
    }
}

} // namespace planetcap::ui
