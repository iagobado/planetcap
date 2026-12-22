// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "adc_indicator.hpp"

#include <QPaintEvent>
#include <QPainter>
#include <QPen>
#include <QPointF>
#include <QString>

#include <algorithm>
#include <cmath>

namespace planetcap::ui {

AdcIndicator::AdcIndicator(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(150);
    setAccessibleName(QStringLiteral("Indicador de dispersión R, G y B"));
    setToolTip(QStringLiteral(
        "Diana con las posiciones de los canales R (rojo), G (verde) y B (azul)"));
}

void AdcIndicator::setSeparation(const std::optional<core::AdcSeparation>& separation) {
    separation_ = separation;
    update();
}

void AdcIndicator::clear() {
    separation_.reset();
    update();
}

void AdcIndicator::setTheme(Theme theme) {
    if (theme == Theme::NightRed) {
        background_ = QColor(5, 0, 0);
        grid_ = QColor(102, 17, 17);
        vector_color_ = QColor(102, 17, 17);
        r_color_ = QColor(200, 48, 48);
        g_color_ = QColor(140, 110, 50);
        b_color_ = QColor(70, 50, 110);
    } else {
        background_ = QColor(18, 18, 18);
        grid_ = QColor(60, 60, 66);
        vector_color_ = QColor(90, 90, 96);
        r_color_ = QColor(224, 64, 64);
        g_color_ = QColor(64, 192, 96);
        b_color_ = QColor(64, 128, 224);
    }
    update();
}

void AdcIndicator::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.fillRect(rect(), background_);

    const int w = width();
    const int h = height();
    if (w <= 2 || h <= 2) {
        return;
    }
    const QPointF center(static_cast<double>(w) * 0.5, static_cast<double>(h) * 0.5);
    const double radius =
        std::max(4.0, std::min(static_cast<double>(w), static_cast<double>(h)) * 0.5 - 14.0);

    // Retícula: cruz central y anillo de radio máximo.
    p.setPen(QPen(grid_, 1.0));
    p.drawLine(QPointF(center.x(), 0.0), QPointF(center.x(), static_cast<double>(h)));
    p.drawLine(QPointF(0.0, center.y()), QPointF(static_cast<double>(w), center.y()));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(center, radius, radius);

    if (!separation_.has_value()) {
        return;
    }
    const core::AdcSeparation& s = *separation_;
    const bool has_g = s.g.pixels > 0;

    // Punto de referencia: G (si hay señal) o punto medio R–B.
    double ref_x = 0.0;
    double ref_y = 0.0;
    if (has_g) {
        ref_x = s.g.x;
        ref_y = s.g.y;
    } else {
        ref_x = 0.5 * (s.r.x + s.b.x);
        ref_y = 0.5 * (s.r.y + s.b.y);
    }

    const double r_ox = s.r.x - ref_x;
    const double r_oy = s.r.y - ref_y;
    const double g_ox = has_g ? (s.g.x - ref_x) : 0.0;
    const double g_oy = has_g ? (s.g.y - ref_y) : 0.0;
    const double b_ox = s.b.x - ref_x;
    const double b_oy = s.b.y - ref_y;

    const double max_abs = std::max({std::hypot(r_ox, r_oy), std::hypot(b_ox, b_oy),
                                     has_g ? std::hypot(g_ox, g_oy) : 0.0, 2.0});
    const double scale = radius / max_abs;

    auto to_screen = [&center, scale](double ox, double oy) {
        return QPointF(center.x() + ox * scale, center.y() + oy * scale);
    };
    const QPointF r_pt = to_screen(r_ox, r_oy);
    const QPointF g_pt = to_screen(g_ox, g_oy);
    const QPointF b_pt = to_screen(b_ox, b_oy);

    // Vector de separación R→B.
    p.setPen(QPen(vector_color_, 1.5));
    p.drawLine(r_pt, b_pt);

    const double dot_r = 4.5;
    p.setPen(Qt::NoPen);
    p.setBrush(r_color_);
    p.drawEllipse(r_pt, dot_r, dot_r);
    p.setBrush(b_color_);
    p.drawEllipse(b_pt, dot_r, dot_r);
    if (has_g) {
        p.setBrush(g_color_);
        p.drawEllipse(g_pt, dot_r + 1.0, dot_r + 1.0);
    }
}

} // namespace planetcap::ui