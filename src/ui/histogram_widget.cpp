// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "histogram_widget.hpp"

#include <QColor>
#include <QFont>
#include <QPainter>
#include <QPaintEvent>
#include <QRect>
#include <QString>

#include <algorithm>

namespace planetcap::ui {

HistogramWidget::HistogramWidget(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(120);
    // Altura acotada para aprovechar el espacio vertical del panel derecho y
    // dejar sitio a las futuras pestañas (Grab | Foco | ADC | Guía).
    setMaximumHeight(170);
}

void HistogramWidget::setHistogram(const std::array<uint32_t, 256>& bins) {
    bins_ = bins;
    uint32_t m = 0;
    int level = 0;
    for (int i = 0; i < 256; ++i) {
        const uint32_t b = bins_[static_cast<std::size_t>(i)];
        if (b > 0) {
            level = i;
        }
        m = std::max(m, b);
    }
    max_ = m;
    max_level_ = level;
    // Porcentaje truncado para que la etiqueta sea coherente con el umbral de
    // saturación: solo 253..255 muestran >= 99 %.
    percent_ = (max_level_ * 100) / 255;
    saturated_ = percent_ >= 99;
    update();
}

void HistogramWidget::setTheme(Theme theme) {
    if (theme == Theme::NightRed) {
        background_ = QColor(5, 0, 0);
        bar_ = QColor(192, 48, 48);
        text_ = QColor(192, 48, 48);
        saturated_text_ = QColor(224, 80, 80);
    } else {
        background_ = QColor(18, 18, 18);
        bar_ = QColor(220, 60, 60);
        text_ = QColor(200, 200, 208);
        saturated_text_ = QColor(255, 96, 96);
    }
    update();
}

void HistogramWidget::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    p.fillRect(rect(), background_);

    const int w = width();
    const int h = height();
    if (w <= 0 || h <= 0) {
        return;
    }

    // Indicador de exposición: nivel más alto presente como "Max: XXX / 255 (YY%)".
    // Se resalta (negrita + rojo) si el pico alcanza saturación (>= 99 %).
    QFont font = p.font();
    font.setBold(saturated_);
    p.setFont(font);
    p.setPen(saturated_ ? saturated_text_ : text_);
    const QString exposure_text =
        QStringLiteral("Max: %1 / 255 (%2%)").arg(max_level_).arg(percent_);
    p.drawText(QRect(4, 1, std::max(0, w - 8), 15), Qt::AlignLeft | Qt::AlignVCenter,
               exposure_text);

    if (max_ == 0) {
        return;
    }

    constexpr int kTextHeight = 16;
    const int bars_area_h = h - kTextHeight;
    if (bars_area_h <= 0) {
        return;
    }

    p.setPen(Qt::NoPen);
    p.setBrush(bar_);
    for (int i = 0; i < 256; ++i) {
        const int x0 = (i * w) / 256;
        const int x1 = ((i + 1) * w) / 256;
        const int bar_h = static_cast<int>(
            (static_cast<double>(bins_[static_cast<std::size_t>(i)]) / max_) *
            static_cast<double>(bars_area_h - 2));
        if (bar_h > 0) {
            p.drawRect(x0, h - bar_h, std::max(1, x1 - x0), bar_h);
        }
    }
}

} // namespace planetcap::ui
