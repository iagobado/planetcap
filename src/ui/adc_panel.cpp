// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "adc_panel.hpp"

#include "adc_indicator.hpp"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>

#include <algorithm>
#include <cstdint>
#include <utility>

namespace planetcap::ui {

namespace {

// Dispersión simulada máxima por canal (px): la separación R–B mostrada es 2*d.
constexpr int kDispersionSliderMax = 8;

} // namespace

AdcPanel::AdcPanel(QWidget* parent) : QWidget(parent) {
    sep_label_ = new QLabel(QStringLiteral("Separación R–B: — px"), this);
    sep_label_->setAccessibleName(QStringLiteral("Separación rojo-azul"));
    sep_label_->setToolTip(
        QStringLiteral("Distancia entre los centroides de los canales rojo y azul"));

    dx_label_ = new QLabel(QStringLiteral("Δx: — px"), this);
    dx_label_->setAccessibleName(QStringLiteral("Desplazamiento horizontal R a B"));
    dx_label_->setToolTip(QStringLiteral("Componente X de la separación (B − R)"));

    dy_label_ = new QLabel(QStringLiteral("Δy: — px"), this);
    dy_label_->setAccessibleName(QStringLiteral("Desplazamiento vertical R a B"));
    dy_label_->setToolTip(QStringLiteral("Componente Y de la separación (B − R)"));

    angle_label_ = new QLabel(QStringLiteral("Ángulo: —"), this);
    angle_label_->setAccessibleName(QStringLiteral("Ángulo de la dispersión"));
    angle_label_->setToolTip(
        QStringLiteral("Dirección de la dispersión R→B (0° = azul a la derecha)"));

    indicator_ = new AdcIndicator(this);

    warning_label_ = new QLabel(
        QStringLiteral("Modo Mono8: el asistente ADC requiere imagen en color (RGB8)."),
        this);
    warning_label_->setWordWrap(true);
    warning_label_->setAccessibleName(QStringLiteral("Aviso de modo Mono8"));
    warning_label_->setToolTip(QStringLiteral(
        "Activa el modo color (MockCamera o cámara en color) para medir dispersión"));

    color_check_ = new QCheckBox(QStringLiteral("Modo color (RGB8)"), this);
    color_check_->setAccessibleName(QStringLiteral("Activar modo color RGB8"));
    color_check_->setAccessibleDescription(QStringLiteral(
        "Pide frames RGB24 a la cámara (Mock o ASI en color) para medir el asistente ADC"));
    color_check_->setToolTip(QStringLiteral(
        "Modo color RGB24 para medir la dispersión (no se puede cambiar grabando)"));

    dispersion_slider_ = new QSlider(Qt::Horizontal, this);
    dispersion_slider_->setRange(0, kDispersionSliderMax);
    dispersion_slider_->setSingleStep(1);
    dispersion_slider_->setValue(0);
    dispersion_slider_->setAccessibleName(QStringLiteral("Dispersión simulada"));
    dispersion_slider_->setAccessibleDescription(QStringLiteral(
        "Desplaza los discos rojo y azul en sentidos opuestos (0 = alineados)"));
    dispersion_slider_->setToolTip(QStringLiteral(
        "Dispersión simulada de la MockCamera en píxeles por canal (0 = sin dispersión)"));

    dispersion_label_ = new QLabel(QStringLiteral("&Dispersión simulada:"), this);
    dispersion_label_->setBuddy(dispersion_slider_);

    color_check_->setVisible(false);
    dispersion_label_->setVisible(false);
    dispersion_slider_->setVisible(false);

    connect(dispersion_slider_, &QSlider::valueChanged, this, [this](int v) {
        if (on_dispersion_changed_) {
            on_dispersion_changed_(static_cast<int32_t>(std::max(0, v)));
        }
    });
    connect(color_check_, &QCheckBox::toggled, this, [this](bool checked) {
        if (on_color_mode_changed_) {
            on_color_mode_changed_(checked);
        }
    });

    auto* offsets_row = new QHBoxLayout;
    offsets_row->addWidget(dx_label_);
    offsets_row->addWidget(dy_label_);
    offsets_row->addWidget(angle_label_);
    offsets_row->addStretch(1);

    auto* dispersion_row = new QHBoxLayout;
    dispersion_row->addWidget(dispersion_label_);
    dispersion_row->addWidget(dispersion_slider_, 1);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(sep_label_);
    layout->addLayout(offsets_row);
    layout->addWidget(indicator_, 1);
    layout->addWidget(warning_label_);
    layout->addWidget(color_check_);
    layout->addLayout(dispersion_row);

    // Orden lógico de tabulación dentro del panel.
    QWidget::setTabOrder(color_check_, dispersion_slider_);
}

void AdcPanel::setSample(const std::optional<core::AdcSeparation>& sample) {
    if (!sample.has_value()) {
        sep_label_->setText(QStringLiteral("Separación R–B: — px"));
        dx_label_->setText(QStringLiteral("Δx: — px"));
        dy_label_->setText(QStringLiteral("Δy: — px"));
        angle_label_->setText(QStringLiteral("Ángulo: —"));
        indicator_->clear();
        return;
    }
    const core::AdcSeparation& s = *sample;
    sep_label_->setText(
        QStringLiteral("Separación R–B: %1 px").arg(s.distance_px, 0, 'f', 2));
    dx_label_->setText(QStringLiteral("Δx: %1 px").arg(s.dx, 0, 'f', 2));
    dy_label_->setText(QStringLiteral("Δy: %1 px").arg(s.dy, 0, 'f', 2));
    angle_label_->setText(QStringLiteral("Ángulo: %1°").arg(s.angle_deg, 0, 'f', 1));
    indicator_->setSeparation(s);
}

void AdcPanel::setTheme(Theme theme) {
    indicator_->setTheme(theme);
}

void AdcPanel::setColorAvailable(bool color) {
    warning_label_->setVisible(!color);
}

void AdcPanel::showTestControls(bool visible, int32_t initial_dispersion) {
    dispersion_label_->setVisible(visible);
    dispersion_slider_->setVisible(visible);
    if (visible) {
        QSignalBlocker blocker(dispersion_slider_);
        dispersion_slider_->setValue(
            static_cast<int>(std::clamp<int32_t>(initial_dispersion, 0, kDispersionSliderMax)));
    }
}

void AdcPanel::showColorModeControl(bool visible) { color_check_->setVisible(visible); }

void AdcPanel::setColorModeChecked(bool checked) {
    QSignalBlocker blocker(color_check_);
    color_check_->setChecked(checked);
}

void AdcPanel::setOnDispersionChanged(std::function<void(int32_t)> cb) {
    on_dispersion_changed_ = std::move(cb);
}

void AdcPanel::setOnColorModeChanged(std::function<void(bool)> cb) {
    on_color_mode_changed_ = std::move(cb);
}

} // namespace planetcap::ui