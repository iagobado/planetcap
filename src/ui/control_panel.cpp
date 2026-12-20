#include "control_panel.hpp"

#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace planetcap::ui {

ControlPanel::ControlPanel(camera::ICamera& camera, QWidget* parent)
    : QWidget(parent), camera_(camera) {
    auto* group = new QGroupBox(QStringLiteral("Control de cámara"), this);

    gain_spin_ = new QSpinBox(group);
    gain_spin_->setRange(-1000, 1000);
    gain_spin_->setValue(camera_.get_gain());
    connect(gain_spin_, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this](int v) { camera_.set_gain(v); });

    exposure_spin_ = new QSpinBox(group);
    exposure_spin_->setRange(1, 1000000);
    exposure_spin_->setSingleStep(100);
    exposure_spin_->setSuffix(QStringLiteral(" µs"));
    exposure_spin_->setValue(static_cast<int>(camera_.get_exposure_us()));
    connect(exposure_spin_, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this](int v) { camera_.set_exposure_us(static_cast<uint32_t>(v)); });

    const camera::Roi roi = camera_.get_roi();
    auto* roi_label =
        new QLabel(QStringLiteral("%1×%2 @ (%3,%4) (fijo en caliente)")
                       .arg(roi.width)
                       .arg(roi.height)
                       .arg(roi.x)
                       .arg(roi.y),
                   group);
    auto* format_label = new QLabel(QStringLiteral("Mono8 (8-bit)"), group);

    auto* form = new QFormLayout(group);
    form->addRow(QStringLiteral("Ganancia:"), gain_spin_);
    form->addRow(QStringLiteral("Exposición:"), exposure_spin_);
    form->addRow(QStringLiteral("ROI:"), roi_label);
    form->addRow(QStringLiteral("Formato:"), format_label);

    rec_button_ = new QPushButton(QStringLiteral("● Rec"), this);
    rec_button_->setObjectName(QStringLiteral("recButton"));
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

    auto* snapshot_button = new QPushButton(QStringLiteral("Snapshot PNG"), this);
    connect(snapshot_button, &QPushButton::clicked, this, [this] {
        if (on_snapshot_) {
            on_snapshot_();
        }
    });

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(group);
    layout->addWidget(rec_button_);
    layout->addWidget(snapshot_button);
    layout->addStretch(0);
}

void ControlPanel::setRecording(bool recording) {
    recording_ = recording;
    rec_button_->setText(recording ? QStringLiteral("■ Stop") : QStringLiteral("● Rec"));
}

} // namespace planetcap::ui
