// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "focus_panel.hpp"

#include "focus_graph.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>

#include <algorithm>
#include <cstdint>
#include <utility>

namespace planetcap::ui {

namespace {

// Radio máximo (px) del desenfoque simulado de la MockCamera.
constexpr int kBlurSliderMax = 8;

} // namespace

FocusPanel::FocusPanel(QWidget* parent) : QWidget(parent) {
    value_label_ = new QLabel(QStringLiteral("Nitidez: —"), this);
    value_label_->setAccessibleName(QStringLiteral("Nitidez actual"));
    value_label_->setToolTip(
        QStringLiteral("Métrica de nitidez (Tenengrad) del frame actual"));

    peak_label_ = new QLabel(QStringLiteral("Pico: —"), this);
    peak_label_->setAccessibleName(QStringLiteral("Pico de nitidez"));
    peak_label_->setToolTip(
        QStringLiteral("Valor máximo de nitidez desde el último reset"));

    reset_button_ = new QPushButton(QStringLiteral("Reset pico"), this);
    reset_button_->setAccessibleName(QStringLiteral("Reiniciar pico de nitidez"));
    reset_button_->setAccessibleDescription(
        QStringLiteral("Pone a cero el pico y limpia la gráfica de nitidez"));
    reset_button_->setToolTip(QStringLiteral("Reinicia el pico y la gráfica de nitidez"));
    connect(reset_button_, &QPushButton::clicked, this, [this] { reset(); });

    graph_ = new FocusGraph(this);
    graph_->setToolTip(QStringLiteral("Evolución temporal de la métrica de nitidez"));

    auto* values_row = new QHBoxLayout;
    values_row->addWidget(value_label_);
    values_row->addWidget(peak_label_);
    values_row->addStretch(1);

    blur_slider_ = new QSlider(Qt::Horizontal, this);
    blur_slider_->setRange(0, kBlurSliderMax);
    blur_slider_->setSingleStep(1);
    blur_slider_->setValue(0);
    blur_slider_->setAccessibleName(QStringLiteral("Desenfoque simulado"));
    blur_slider_->setAccessibleDescription(QStringLiteral(
        "Aplica desenfoque artificial a la MockCamera (0 = nítido, 8 = muy borroso)"));
    blur_slider_->setToolTip(
        QStringLiteral("Desenfoque simulado de la MockCamera (0 = nítido)"));

    blur_label_ = new QLabel(QStringLiteral("&Desenfoque simulado:"), this);
    blur_label_->setBuddy(blur_slider_);

    blur_slider_->setVisible(false);
    blur_label_->setVisible(false);

    connect(blur_slider_, &QSlider::valueChanged, this, [this](int v) {
        if (on_blur_changed_) {
            on_blur_changed_(static_cast<uint32_t>(std::max(0, v)));
        }
    });

    auto* blur_row = new QHBoxLayout;
    blur_row->addWidget(blur_label_);
    blur_row->addWidget(blur_slider_, 1);

    auto* layout = new QVBoxLayout(this);
    layout->addLayout(values_row);
    layout->addWidget(reset_button_);
    layout->addWidget(graph_, 1);
    layout->addLayout(blur_row);

    // Orden lógico de tabulación dentro del panel.
    QWidget::setTabOrder(reset_button_, blur_slider_);
}

void FocusPanel::addSample(double value) {
    if (!(value >= 0.0)) {
        value = 0.0; // Descarta NaN y valores negativos.
    }
    if (value > peak_) {
        peak_ = value;
    }
    value_label_->setText(QStringLiteral("Nitidez: %1").arg(value, 0, 'f', 1));
    peak_label_->setText(QStringLiteral("Pico: %1").arg(peak_, 0, 'f', 1));
    graph_->pushSample(value);
}

void FocusPanel::reset() {
    peak_ = 0.0;
    value_label_->setText(QStringLiteral("Nitidez: —"));
    peak_label_->setText(QStringLiteral("Pico: —"));
    graph_->reset();
}

void FocusPanel::setTheme(Theme theme) {
    graph_->setTheme(theme);
}

void FocusPanel::showBlurSlider(bool visible, uint32_t initial_radius) {
    blur_label_->setVisible(visible);
    blur_slider_->setVisible(visible);
    if (visible) {
        QSignalBlocker blocker(blur_slider_);
        blur_slider_->setValue(
            static_cast<int>(std::min<uint32_t>(initial_radius,
                                                static_cast<uint32_t>(kBlurSliderMax))));
    }
}

void FocusPanel::setOnBlurChanged(std::function<void(uint32_t)> cb) {
    on_blur_changed_ = std::move(cb);
}

} // namespace planetcap::ui
