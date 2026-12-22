// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "grab_panel.hpp"

#include "planetcap/core/capture_paths.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <chrono>
#include <string>

namespace planetcap::ui {

namespace {

constexpr int kDefaultVideoCount = 5;
constexpr int kDefaultPauseSeconds = 2;
constexpr int kDefaultSeconds = 30;
constexpr int kDefaultFrames = 1000;

// Tooltips base y sufijo añadido mientras hay una captura/secuencia activa.
const QString kTipBaseDir = QStringLiteral("Carpeta raíz donde se guardan las capturas");
const QString kTipBrowse = QStringLiteral("Elegir carpeta base con el diálogo del sistema");
const QString kTipTarget =
    QStringLiteral("Nombre del planeta/objetivo (sustituye a {planeta} en la ruta)");
const QString kTipMode = QStringLiteral(
    "Libre: manual hasta pulsar Stop; Único: un vídeo con límite; Secuencia: N vídeos con pausa");
const QString kTipLimitType =
    QStringLiteral("Limitar cada vídeo por duración o por número de frames");
const QString kTipLimitValue =
    QStringLiteral("Duración (segundos) o número de frames de cada vídeo");
const QString kTipVideoCount = QStringLiteral("Número de vídeos de la secuencia");
const QString kTipPause =
    QStringLiteral("Pausa opcional (segundos) entre un vídeo y el siguiente");
const QString kBusySuffix = QStringLiteral(" (deshabilitado durante una grabación/secuencia)");

} // namespace

GrabPanel::GrabPanel(QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    // Carpeta base + botón "..." (diálogo del sistema) y vista previa de ruta.
    base_dir_edit_ = new QLineEdit(QString::fromStdString(core::capture_base_dir()), this);
    base_dir_edit_->setAccessibleName(QStringLiteral("Carpeta base"));
    base_dir_edit_->setToolTip(kTipBaseDir);

    browse_button_ = new QPushButton(QStringLiteral("…"), this);
    browse_button_->setFixedWidth(32);
    browse_button_->setAccessibleName(QStringLiteral("Elegir carpeta base"));
    browse_button_->setToolTip(kTipBrowse);
    connect(browse_button_, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(
            this, QStringLiteral("Elegir carpeta base de capturas"), base_dir_edit_->text());
        if (!dir.isEmpty()) {
            base_dir_edit_->setText(dir);
        }
    });

    auto* base_row = new QHBoxLayout;
    base_row->setContentsMargins(0, 0, 0, 0);
    base_row->addWidget(base_dir_edit_, 1);
    base_row->addWidget(browse_button_);
    form->addRow(QStringLiteral("Carpeta base:"), base_row);

    path_preview_ = new QLabel(this);
    path_preview_->setWordWrap(true);
    path_preview_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    path_preview_->setAccessibleName(QStringLiteral("Vista previa de ruta"));
    form->addRow(QStringLiteral("Ruta:"), path_preview_);

    // Objetivo / planeta (campo editable con sugerencias).
    target_combo_ = new QComboBox(this);
    target_combo_->setEditable(true);
    // Sugerencias ordenadas desde el Sol hacia fuera. Solo ASCII: sanitize_component()
    // sustituye cualquier carácter fuera de [A-Za-z0-9_-] por '_' en la ruta de salida.
    target_combo_->addItems({QStringLiteral("Sol"), QStringLiteral("Mercurio"),
                             QStringLiteral("Venus"), QStringLiteral("Luna"),
                             QStringLiteral("Marte"), QStringLiteral("Jupiter"),
                             QStringLiteral("Saturno"), QStringLiteral("Urano"),
                             QStringLiteral("Neptuno"), QStringLiteral("Pluton")});
    target_combo_->setCurrentText(QStringLiteral("Jupiter"));
    target_combo_->setAccessibleName(QStringLiteral("Objetivo / planeta"));
    target_combo_->setToolTip(kTipTarget);
    form->addRow(QStringLiteral("Objetivo:"), target_combo_);

    // Modo de grabación.
    mode_combo_ = new QComboBox(this);
    mode_combo_->addItem(QStringLiteral("Libre"), static_cast<int>(GrabMode::Libre));
    mode_combo_->addItem(QStringLiteral("Único"), static_cast<int>(GrabMode::Single));
    mode_combo_->addItem(QStringLiteral("Secuencia"), static_cast<int>(GrabMode::Sequence));
    mode_combo_->setCurrentIndex(0);
    mode_combo_->setAccessibleName(QStringLiteral("Modo de grabación"));
    mode_combo_->setToolTip(kTipMode);
    form->addRow(QStringLiteral("Modo:"), mode_combo_);

    // Tipo de límite (segundos o frames) + valor.
    limit_type_combo_ = new QComboBox(this);
    limit_type_combo_->addItem(QStringLiteral("Segundos"), 0);
    limit_type_combo_->addItem(QStringLiteral("Frames"), 1);
    limit_type_combo_->setAccessibleName(QStringLiteral("Tipo de límite"));
    limit_type_combo_->setToolTip(kTipLimitType);
    form->addRow(QStringLiteral("Límite:"), limit_type_combo_);

    limit_value_spin_ = new QSpinBox(this);
    limit_value_spin_->setRange(1, 1000000);
    limit_value_spin_->setValue(kDefaultSeconds);
    limit_value_spin_->setAccessibleName(QStringLiteral("Valor del límite"));
    limit_value_spin_->setToolTip(kTipLimitValue);
    form->addRow(QStringLiteral("Valor:"), limit_value_spin_);

    video_count_spin_ = new QSpinBox(this);
    video_count_spin_->setRange(1, 1000);
    video_count_spin_->setValue(kDefaultVideoCount);
    video_count_spin_->setSuffix(QStringLiteral(" vídeos"));
    video_count_spin_->setAccessibleName(QStringLiteral("Número de vídeos"));
    video_count_spin_->setToolTip(kTipVideoCount);
    form->addRow(QStringLiteral("Vídeos:"), video_count_spin_);

    pause_spin_ = new QSpinBox(this);
    pause_spin_->setRange(0, 3600);
    pause_spin_->setValue(kDefaultPauseSeconds);
    pause_spin_->setSuffix(QStringLiteral(" s"));
    pause_spin_->setAccessibleName(QStringLiteral("Pausa entre vídeos"));
    pause_spin_->setToolTip(kTipPause);
    form->addRow(QStringLiteral("Pausa:"), pause_spin_);

    park_check_ = new QCheckBox(
        QStringLiteral("Aparcar montura (INDI Park) al terminar"), this);
    park_check_->setEnabled(false);
    park_check_->setAccessibleName(QStringLiteral("Aparcar montura al terminar"));
    park_check_->setAccessibleDescription(QStringLiteral(
        "Aparca la montura vía INDI (TELESCOPE_PARK) al terminar la grabación o secuencia; requiere conexión INDI"));
    park_check_->setToolTip(
        QStringLiteral("Requiere una montura INDI conectada en la pestaña Guía"));
    form->addRow(park_check_);

    layout->addLayout(form);
    layout->addStretch(0);

    // Sincronización: vista previa de ruta y estado habilitado por modo.
    connect(base_dir_edit_, &QLineEdit::textChanged, this, [this] { updatePathPreview(); });
    connect(target_combo_, &QComboBox::currentTextChanged, this, [this] { updatePathPreview(); });
    connect(mode_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { applyModeEnabledState(); });
    connect(limit_type_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { applyLimitTypeState(); });

    applyLimitTypeState();
    applyModeEnabledState();
    updatePathPreview();

    // Orden lógico de tabulación.
    QWidget::setTabOrder(base_dir_edit_, browse_button_);
    QWidget::setTabOrder(browse_button_, target_combo_);
    QWidget::setTabOrder(target_combo_, mode_combo_);
    QWidget::setTabOrder(mode_combo_, limit_type_combo_);
    QWidget::setTabOrder(limit_type_combo_, limit_value_spin_);
    QWidget::setTabOrder(limit_value_spin_, video_count_spin_);
    QWidget::setTabOrder(video_count_spin_, pause_spin_);
    QWidget::setTabOrder(pause_spin_, park_check_);
}

GrabPanel::GrabMode GrabPanel::mode() const noexcept {
    return static_cast<GrabMode>(mode_combo_->currentData().toInt());
}

QString GrabPanel::baseDir() const {
    return base_dir_edit_->text();
}

QString GrabPanel::target() const {
    return target_combo_->currentText().trimmed();
}

bool GrabPanel::limitIsFrames() const noexcept {
    return limit_type_combo_->currentIndex() == 1;
}

int GrabPanel::limitValue() const {
    return limit_value_spin_->value();
}

int GrabPanel::videoCount() const {
    return video_count_spin_->value();
}

int GrabPanel::pauseSeconds() const {
    return pause_spin_->value();
}

void GrabPanel::setParkAvailable(bool available) {
    park_check_->setEnabled(available);
    park_check_->setToolTip(available
                                ? QStringLiteral("Aparca la montura vía INDI (TELESCOPE_PARK) al "
                                                 "terminar la grabación o secuencia")
                                : QStringLiteral("Requiere una montura INDI conectada en la pestaña Guía"));
}

bool GrabPanel::parkOnFinish() const noexcept {
    return park_check_->isEnabled() && park_check_->isChecked();
}

void GrabPanel::setBusy(bool busy) {
    if (busy_ == busy) {
        return;
    }
    busy_ = busy;

    const bool enabled = !busy;
    base_dir_edit_->setEnabled(enabled);
    browse_button_->setEnabled(enabled);
    target_combo_->setEnabled(enabled);
    mode_combo_->setEnabled(enabled);

    if (busy) {
        limit_type_combo_->setEnabled(false);
        limit_value_spin_->setEnabled(false);
        video_count_spin_->setEnabled(false);
        pause_spin_->setEnabled(false);
    } else {
        applyModeEnabledState();
    }

    // Aviso en los tooltips mientras hay una captura/secuencia en curso.
    const QString suffix = busy ? kBusySuffix : QString();
    base_dir_edit_->setToolTip(kTipBaseDir + suffix);
    browse_button_->setToolTip(kTipBrowse + suffix);
    target_combo_->setToolTip(kTipTarget + suffix);
    mode_combo_->setToolTip(kTipMode + suffix);
    limit_type_combo_->setToolTip(kTipLimitType + suffix);
    limit_value_spin_->setToolTip(kTipLimitValue + suffix);
    video_count_spin_->setToolTip(kTipVideoCount + suffix);
    pause_spin_->setToolTip(kTipPause + suffix);
}

void GrabPanel::updatePathPreview() {
    const std::string base = baseDir().toStdString();
    const std::string target_name = target().toStdString();
    const std::string dir =
        core::build_output_dir(base, target_name, std::chrono::system_clock::now());
    path_preview_->setText(QString::fromStdString(dir) + QStringLiteral("/"));
}

void GrabPanel::applyModeEnabledState() {
    const GrabMode m = mode();
    const bool has_limit = (m != GrabMode::Libre);
    const bool is_sequence = (m == GrabMode::Sequence);
    limit_type_combo_->setEnabled(has_limit);
    limit_value_spin_->setEnabled(has_limit);
    video_count_spin_->setEnabled(is_sequence);
    pause_spin_->setEnabled(is_sequence);
}

void GrabPanel::applyLimitTypeState() {
    if (limitIsFrames()) {
        limit_value_spin_->setRange(1, 1000000);
        limit_value_spin_->setValue(kDefaultFrames);
        limit_value_spin_->setSuffix(QStringLiteral(" frames"));
    } else {
        limit_value_spin_->setRange(1, 86400);
        limit_value_spin_->setValue(kDefaultSeconds);
        limit_value_spin_->setSuffix(QStringLiteral(" s"));
    }
}

} // namespace planetcap::ui
