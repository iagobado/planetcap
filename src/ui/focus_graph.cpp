// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "focus_graph.hpp"

#include <QColor>
#include <QPainter>
#include <QPaintEvent>
#include <QPen>
#include <QPointF>
#include <QString>

#include <algorithm>

namespace planetcap::ui {

FocusGraph::FocusGraph(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(100);
    setAccessibleName(QStringLiteral("Gráfica de nitidez"));
}

void FocusGraph::pushSample(double value) {
    if (!(value >= 0.0)) {
        value = 0.0; // Descarta NaN y valores negativos.
    }
    samples_[head_] = value;
    head_ = (head_ + 1) % kMaxSamples;
    if (count_ < kMaxSamples) {
        ++count_;
    }
    update();
}

void FocusGraph::reset() {
    head_ = 0;
    count_ = 0;
    update();
}

void FocusGraph::setTheme(Theme theme) {
    if (theme == Theme::NightRed) {
        background_ = QColor(5, 0, 0);
        line_ = QColor(192, 48, 48);
        grid_ = QColor(102, 17, 17);
    } else {
        background_ = QColor(18, 18, 18);
        line_ = QColor(220, 60, 60);
        grid_ = QColor(60, 60, 66);
    }
    update();
}

void FocusGraph::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    p.fillRect(rect(), background_);

    const int w = width();
    const int h = height();
    constexpr int kPad = 4;
    if (w <= 2 * kPad + 1 || h <= 2 * kPad + 1) {
        return;
    }

    // Línea base y línea superior de referencia.
    p.setPen(grid_);
    p.drawLine(kPad, h - kPad, w - kPad, h - kPad);
    p.drawLine(kPad, kPad, w - kPad, kPad);

    if (count_ < 2) {
        return;
    }

    const std::size_t base = (head_ + kMaxSamples - count_) % kMaxSamples;
    double vmax = 0.0;
    for (std::size_t i = 0; i < count_; ++i) {
        vmax = std::max(vmax, samples_[(base + i) % kMaxSamples]);
    }
    if (vmax <= 0.0) {
        return;
    }

    const double plot_w = static_cast<double>(w - 2 * kPad);
    const double plot_h = static_cast<double>(h - 2 * kPad);
    const double x_span = static_cast<double>(count_ - 1);

    p.setPen(QPen(line_, 1.5));
    double prev_x = static_cast<double>(kPad);
    double prev_y = static_cast<double>(h - kPad);
    for (std::size_t i = 0; i < count_; ++i) {
        const double v = samples_[(base + i) % kMaxSamples];
        const double nx = static_cast<double>(kPad) +
                          plot_w * (static_cast<double>(i) / x_span);
        const double ny = static_cast<double>(h - kPad) - plot_h * (v / vmax);
        if (i > 0) {
            p.drawLine(QPointF(prev_x, prev_y), QPointF(nx, ny));
        }
        prev_x = nx;
        prev_y = ny;
    }
}

} // namespace planetcap::ui
