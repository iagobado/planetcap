// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "control_panel.hpp"

#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace planetcap::ui {

namespace {

constexpr int kExposureSliderMax = 600;
constexpr int kExposureUsMin = 1;
constexpr int kExposureUsMax = 1000000;
constexpr int kGainMin = -1000;
constexpr int kGainMax = 1000;

} // namespace

int ControlPanel::sliderToExposureUs(int slider_pos) {
    const double t = static_cast<double>(slider_pos) / static_cast<double>(kExposureSliderMax);
    const double us = std::pow(static_cast<double>(kExposureUsMax), t);
    return std::clamp(static_cast<int>(std::lround(us)), kExposureUsMin, kExposureUsMax);
}

int ControlPanel::exposureUsToSlider(int exposure_us) {
    const double clamped = std::clamp(static_cast<double>(exposure_us),
                                       static_cast<double>(kExposureUsMin),
                                       static_cast<double>(kExposureUsMax));
    const double t = std::log10(clamped) / std::log10(static_cast<double>(kExposureUsMax));
    return std::clamp(static_cast<int>(std::lround(t * kExposureSliderMax)), 0, kExposureSliderMax);
}

ControlPanel::ControlPanel(camera::ICamera& camera, QWidget* parent)
    : QWidget(parent), camera_(&camera) {
    auto* group = new QGroupBox(QStringLiteral("Control de cámara"), this);

    const int initial_gain = camera_->get_gain();
    gain_slider_ = new QSlider(Qt::Horizontal, group);
    gain_slider_->setRange(kGainMin, kGainMax);
    gain_slider_->setSingleStep(1);
    gain_slider_->setPageStep(100);
    gain_slider_->setValue(initial_gain);
    gain_slider_->setAccessibleName(QStringLiteral("Ganancia (deslizador)"));
    gain_slider_->setAccessibleDescription(
        QStringLiteral("Ajusta la ganancia de la cámara entre -1000 y 1000"));
    gain_slider_->setToolTip(QStringLiteral("Ganancia de la cámara (-1000 a 1000)"));

    gain_spin_ = new QSpinBox(group);
    gain_spin_->setRange(kGainMin, kGainMax);
    gain_spin_->setValue(initial_gain);
    gain_spin_->setAccessibleName(QStringLiteral("Ganancia"));
    gain_spin_->setAccessibleDescription(
        QStringLiteral("Valor numérico de la ganancia de la cámara"));
    gain_spin_->setToolTip(QStringLiteral("Ganancia de la cámara (-1000 a 1000)"));

    // Sincronización slider <-> spinbox: cada control bloquea las señales del
    // otro con QSignalBlocker antes de propagarle el valor, de modo que
    // camera_->set_gain se invoca UNA sola vez por cambio (sin bucles de
    // feedback).
    connect(gain_slider_, &QSlider::valueChanged, this, [this](int v) {
        {
            QSignalBlocker blocker(gain_spin_);
            gain_spin_->setValue(v);
        }
        camera_->set_gain(v);
    });
    connect(gain_spin_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int v) {
        {
            QSignalBlocker blocker(gain_slider_);
            gain_slider_->setValue(v);
        }
        camera_->set_gain(v);
    });

    const int initial_exposure = static_cast<int>(camera_->get_exposure_us());
    exposure_slider_ = new QSlider(Qt::Horizontal, group);
    exposure_slider_->setRange(0, kExposureSliderMax);
    exposure_slider_->setSingleStep(1);
    exposure_slider_->setPageStep(60);
    exposure_slider_->setValue(exposureUsToSlider(initial_exposure));
    exposure_slider_->setAccessibleName(QStringLiteral("Exposición (deslizador)"));
    exposure_slider_->setAccessibleDescription(QStringLiteral(
        "Ajusta la exposición de la cámara en escala logarítmica de 1 a 1000000 microsegundos"));
    exposure_slider_->setToolTip(
        QStringLiteral("Exposición en escala logarítmica (1 µs a 1 s)"));

    exposure_spin_ = new QSpinBox(group);
    exposure_spin_->setRange(kExposureUsMin, kExposureUsMax);
    exposure_spin_->setSingleStep(100);
    exposure_spin_->setSuffix(QStringLiteral(" µs"));
    exposure_spin_->setValue(initial_exposure);
    exposure_spin_->setAccessibleName(QStringLiteral("Exposición"));
    exposure_spin_->setAccessibleDescription(
        QStringLiteral("Valor numérico de la exposición en microsegundos"));
    exposure_spin_->setToolTip(QStringLiteral("Exposición en microsegundos (1 µs a 1 s)"));

    connect(exposure_slider_, &QSlider::valueChanged, this, [this](int pos) {
        const int us = sliderToExposureUs(pos);
        {
            QSignalBlocker blocker(exposure_spin_);
            exposure_spin_->setValue(us);
        }
        camera_->set_exposure_us(static_cast<uint32_t>(us));
    });
    connect(exposure_spin_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int us) {
        {
            QSignalBlocker blocker(exposure_slider_);
            exposure_slider_->setValue(exposureUsToSlider(us));
        }
        camera_->set_exposure_us(static_cast<uint32_t>(us));
    });

    const camera::Roi roi = camera_->get_roi();
    roi_label_ = new QLabel(group);
    roi_label_->setAccessibleName(QStringLiteral("ROI actual"));
    roi_label_->setToolTip(
        QStringLiteral("Región de interés activa (ancho×alto @ x,y)"));
    roi_label_->setText(QStringLiteral("%1×%2 @ (%3,%4)")
                            .arg(roi.width)
                            .arg(roi.height)
                            .arg(roi.x)
                            .arg(roi.y));
    auto* format_label = new QLabel(QStringLiteral("Mono8 (8-bit)"), group);

    auto* form = new QFormLayout(group);
    // Los campos crecen y los sliders absorben el espacio extra; los spinbox
    // conservan su tamaño para no aplastar al slider.
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    auto* gain_label = new QLabel(QStringLiteral("&Ganancia:"), group);
    gain_label->setBuddy(gain_slider_);
    auto* gain_row = new QHBoxLayout;
    gain_row->setContentsMargins(0, 0, 0, 0);
    gain_row->addWidget(gain_slider_, 1);
    gain_row->addWidget(gain_spin_);
    form->addRow(gain_label, gain_row);

    auto* exposure_label = new QLabel(QStringLiteral("&Exposición:"), group);
    exposure_label->setBuddy(exposure_slider_);
    auto* exposure_row = new QHBoxLayout;
    exposure_row->setContentsMargins(0, 0, 0, 0);
    exposure_row->addWidget(exposure_slider_, 1);
    exposure_row->addWidget(exposure_spin_);
    form->addRow(exposure_label, exposure_row);

    form->addRow(QStringLiteral("ROI:"), roi_label_);
    form->addRow(QStringLiteral("Formato:"), format_label);

    rec_button_ = new QPushButton(QStringLiteral("● Rec"), this);
    rec_button_->setObjectName(QStringLiteral("recButton"));
    rec_button_->setAccessibleName(QStringLiteral("Grabar"));
    rec_button_->setAccessibleDescription(
        QStringLiteral("Inicia o detiene la grabación del vídeo SER"));
    rec_button_->setToolTip(QStringLiteral("Grabar / Detener (tecla R o Espacio)"));
    connect(rec_button_, &QPushButton::clicked, this, [this] {
        if (recording_) {
            if (on_stop_) {
                on_stop_();
            }
        } else {
            if (on_record_) {
                on_record_();
            }
        }
    });

    snapshot_button_ = new QPushButton(QStringLiteral("&Snapshot PNG"), this);
    snapshot_button_->setAccessibleName(QStringLiteral("Instantánea PNG"));
    snapshot_button_->setAccessibleDescription(
        QStringLiteral("Guarda el último frame renderizado como imagen PNG"));
    snapshot_button_->setToolTip(QStringLiteral("Guardar snapshot PNG (tecla S)"));
    connect(snapshot_button_, &QPushButton::clicked, this, [this] {
        if (on_snapshot_) {
            on_snapshot_();
        }
    });

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(group);
    layout->addWidget(rec_button_);
    layout->addWidget(snapshot_button_);
    layout->addStretch(0);

    // Orden lógico de tabulación dentro del panel.
    QWidget::setTabOrder(gain_slider_, gain_spin_);
    QWidget::setTabOrder(gain_spin_, exposure_slider_);
    QWidget::setTabOrder(exposure_slider_, exposure_spin_);
    QWidget::setTabOrder(exposure_spin_, rec_button_);
    QWidget::setTabOrder(rec_button_, snapshot_button_);
}

QWidget* ControlPanel::firstFocusWidget() const noexcept {
    return gain_slider_;
}

QWidget* ControlPanel::lastFocusWidget() const noexcept {
    return snapshot_button_;
}

void ControlPanel::setRecording(bool recording) {
    recording_ = recording;
    rec_button_->setText(recording ? QStringLiteral("■ Stop") : QStringLiteral("● Rec"));
    rec_button_->setAccessibleName(recording ? QStringLiteral("Detener grabación")
                                             : QStringLiteral("Grabar"));
}

void ControlPanel::setRoiLabel(const camera::Roi& roi) {
    if (roi_label_ == nullptr) {
        return;
    }
    roi_label_->setText(QStringLiteral("%1×%2 @ (%3,%4)")
                            .arg(roi.width)
                            .arg(roi.height)
                            .arg(roi.x)
                            .arg(roi.y));
}

void ControlPanel::set_camera(camera::ICamera& camera) {
    camera_ = &camera;
    if (camera_ == nullptr) {
        return;
    }
    const int gain = static_cast<int>(
        std::clamp<int32_t>(camera_->get_gain(), kGainMin, kGainMax));
    {
        QSignalBlocker slider_blocker(gain_slider_);
        QSignalBlocker spin_blocker(gain_spin_);
        gain_slider_->setValue(gain);
        gain_spin_->setValue(gain);
    }
    const int exposure = static_cast<int>(std::clamp<uint32_t>(
        camera_->get_exposure_us(), static_cast<uint32_t>(kExposureUsMin),
        static_cast<uint32_t>(kExposureUsMax)));
    {
        QSignalBlocker slider_blocker(exposure_slider_);
        QSignalBlocker spin_blocker(exposure_spin_);
        exposure_slider_->setValue(exposureUsToSlider(exposure));
        exposure_spin_->setValue(exposure);
    }
    setRoiLabel(camera_->get_roi());
}

} // namespace planetcap::ui
