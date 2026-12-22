// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "mount_profile_dialog.hpp"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <cstddef>
#include <utility>

namespace planetcap::ui {

MountProfileDialog::MountProfileDialog(const std::vector<core::MountProfile>& profiles,
                                       QWidget* parent)
    : QDialog(parent), profiles_(profiles) {
    setWindowTitle(QStringLiteral("Perfiles de montura INDI"));
    if (profiles_.empty()) {
        profiles_ = core::default_mount_profiles();
    }

    // --- Lista de perfiles y acciones ---
    list_ = new QListWidget(this);
    list_->setAccessibleName(QStringLiteral("Lista de perfiles de montura"));
    list_->setToolTip(QStringLiteral("Selecciona un perfil para editarlo"));
    list_->setMinimumWidth(180);

    add_button_ = new QPushButton(QStringLiteral("A&ñadir"), this);
    add_button_->setAccessibleName(QStringLiteral("Añadir perfil"));
    add_button_->setToolTip(QStringLiteral("Crea un perfil nuevo con valores por defecto"));
    connect(add_button_, &QPushButton::clicked, this, [this] { addProfile(); });

    duplicate_button_ = new QPushButton(QStringLiteral("&Duplicar"), this);
    duplicate_button_->setAccessibleName(QStringLiteral("Duplicar perfil"));
    duplicate_button_->setToolTip(QStringLiteral("Crea una copia del perfil seleccionado"));
    connect(duplicate_button_, &QPushButton::clicked, this, [this] { duplicateProfile(); });

    remove_button_ = new QPushButton(QStringLiteral("E&liminar"), this);
    remove_button_->setAccessibleName(QStringLiteral("Eliminar perfil"));
    remove_button_->setToolTip(QStringLiteral("Elimina el perfil seleccionado"));
    connect(remove_button_, &QPushButton::clicked, this, [this] { removeProfile(); });

    auto* left = new QVBoxLayout;
    left->addWidget(new QLabel(QStringLiteral("Perfiles:"), this));
    left->addWidget(list_, 1);
    auto* list_buttons = new QHBoxLayout;
    list_buttons->addWidget(add_button_);
    list_buttons->addWidget(duplicate_button_);
    list_buttons->addWidget(remove_button_);
    left->addLayout(list_buttons);

    // --- Campos del perfil seleccionado ---
    name_edit_ = new QLineEdit(this);
    name_edit_->setAccessibleName(QStringLiteral("Nombre del perfil"));
    name_edit_->setToolTip(QStringLiteral("Nombre visible del perfil"));

    host_edit_ = new QLineEdit(this);
    host_edit_->setAccessibleName(QStringLiteral("Host INDI"));
    host_edit_->setToolTip(QStringLiteral("Host de indiserver (p. ej. localhost)"));

    port_spin_ = new QSpinBox(this);
    port_spin_->setRange(1, 65535);
    port_spin_->setAccessibleName(QStringLiteral("Puerto INDI"));
    port_spin_->setToolTip(QStringLiteral("Puerto TCP de indiserver (por defecto 7624)"));

    device_edit_ = new QLineEdit(this);
    device_edit_->setAccessibleName(QStringLiteral("Dispositivo INDI"));
    device_edit_->setToolTip(
        QStringLiteral("Nombre del dispositivo INDI (p. ej. EQMod Mount, Telescope Simulator)"));

    serial_edit_ = new QLineEdit(this);
    serial_edit_->setAccessibleName(QStringLiteral("Puerto serie"));
    serial_edit_->setToolTip(QStringLiteral(
        "Puerto serie del driver (informativo; se aplicará al driver en una fase posterior)"));

    baud_spin_ = new QSpinBox(this);
    baud_spin_->setRange(300, 921600);
    baud_spin_->setSingleStep(100);
    baud_spin_->setAccessibleName(QStringLiteral("Baudios"));
    baud_spin_->setToolTip(QStringLiteral(
        "Baudios del puerto serie (informativo; se aplicará al driver en una fase posterior)"));

    driver_edit_ = new QLineEdit(this);
    driver_edit_->setAccessibleName(QStringLiteral("Driver INDI"));
    driver_edit_->setToolTip(QStringLiteral(
        "Ejecutable del driver que lanzará indiserver (p. ej. indi_eqmod_telescope)"));

    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->addRow(QStringLiteral("&Nombre:"), name_edit_);
    form->addRow(QStringLiteral("&Host:"), host_edit_);
    form->addRow(QStringLiteral("&Puerto:"), port_spin_);
    form->addRow(QStringLiteral("&Dispositivo:"), device_edit_);
    form->addRow(QStringLiteral("Puerto &serie:"), serial_edit_);
    form->addRow(QStringLiteral("&Baudios:"), baud_spin_);
    form->addRow(QStringLiteral("&Driver INDI:"), driver_edit_);

    buttons_ = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons_, &QDialogButtonBox::accepted, this, [this] {
        if (validateCurrent()) {
            accept();
        }
    });
    connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* right = new QVBoxLayout;
    right->addLayout(form);
    right->addStretch(1);

    auto* main_layout = new QVBoxLayout(this);
    auto* top = new QHBoxLayout;
    top->addLayout(left, 0);
    top->addLayout(right, 1);
    main_layout->addLayout(top, 1);
    main_layout->addWidget(buttons_);

    // --- Señales ---
    connect(list_, &QListWidget::currentRowChanged, this, [this](int row) { onRowChanged(row); });
    connect(name_edit_, &QLineEdit::textChanged, this, [this] { applyEditorsToCurrent(); });
    connect(host_edit_, &QLineEdit::textChanged, this, [this] { applyEditorsToCurrent(); });
    connect(port_spin_, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this](int) { applyEditorsToCurrent(); });
    connect(device_edit_, &QLineEdit::textChanged, this, [this] { applyEditorsToCurrent(); });
    connect(serial_edit_, &QLineEdit::textChanged, this, [this] { applyEditorsToCurrent(); });
    connect(baud_spin_, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this](int) { applyEditorsToCurrent(); });
    connect(driver_edit_, &QLineEdit::textChanged, this, [this] { applyEditorsToCurrent(); });

    // Orden lógico de tabulación.
    QWidget::setTabOrder(list_, add_button_);
    QWidget::setTabOrder(add_button_, duplicate_button_);
    QWidget::setTabOrder(duplicate_button_, remove_button_);
    QWidget::setTabOrder(remove_button_, name_edit_);
    QWidget::setTabOrder(name_edit_, host_edit_);
    QWidget::setTabOrder(host_edit_, port_spin_);
    QWidget::setTabOrder(port_spin_, device_edit_);
    QWidget::setTabOrder(device_edit_, serial_edit_);
    QWidget::setTabOrder(serial_edit_, baud_spin_);
    QWidget::setTabOrder(baud_spin_, driver_edit_);

    refreshList(0);
}

std::vector<core::MountProfile> MountProfileDialog::profiles() const {
    return profiles_;
}

int MountProfileDialog::currentRow() const {
    return list_->currentRow();
}

void MountProfileDialog::onRowChanged(int /*row*/) {
    if (updating_) {
        return;
    }
    loadCurrentIntoEditors();
}

void MountProfileDialog::loadCurrentIntoEditors() {
    const int row = currentRow();
    if (row < 0 || row >= static_cast<int>(profiles_.size())) {
        return;
    }
    const core::MountProfile& p = profiles_[static_cast<std::size_t>(row)];
    updating_ = true;
    name_edit_->setText(QString::fromStdString(p.name));
    host_edit_->setText(QString::fromStdString(p.host));
    port_spin_->setValue(static_cast<int>(p.port));
    device_edit_->setText(QString::fromStdString(p.device));
    serial_edit_->setText(QString::fromStdString(p.serial_port));
    baud_spin_->setValue(p.baud);
    driver_edit_->setText(QString::fromStdString(p.indi_driver));
    updating_ = false;
    remove_button_->setEnabled(profiles_.size() > 1);
}

void MountProfileDialog::applyEditorsToCurrent() {
    if (updating_) {
        return;
    }
    const int row = currentRow();
    if (row < 0 || row >= static_cast<int>(profiles_.size())) {
        return;
    }
    core::MountProfile& p = profiles_[static_cast<std::size_t>(row)];
    p.name = name_edit_->text().trimmed().toStdString();
    p.host = host_edit_->text().trimmed().toStdString();
    p.port = static_cast<uint16_t>(std::clamp(port_spin_->value(), 1, 65535));
    p.device = device_edit_->text().trimmed().toStdString();
    p.serial_port = serial_edit_->text().trimmed().toStdString();
    p.baud = baud_spin_->value();
    p.indi_driver = driver_edit_->text().trimmed().toStdString();
    if (QListWidgetItem* item = list_->item(row); item != nullptr) {
        item->setText(QString::fromStdString(p.name));
    }
}

void MountProfileDialog::refreshList(int select_row) {
    updating_ = true;
    list_->clear();
    for (const core::MountProfile& p : profiles_) {
        list_->addItem(QString::fromStdString(p.name));
    }
    const int count = static_cast<int>(profiles_.size());
    const int row = count > 0 ? std::clamp(select_row, 0, count - 1) : -1;
    list_->setCurrentRow(row);
    updating_ = false;
    loadCurrentIntoEditors();
}

void MountProfileDialog::addProfile() {
    applyEditorsToCurrent();
    core::MountProfile p;
    p.name = QStringLiteral("Nuevo perfil").toStdString();
    p.device = "Telescope Simulator";
    p.serial_port.clear();
    p.indi_driver = "indi_simulator_telescope";
    profiles_.push_back(std::move(p));
    refreshList(static_cast<int>(profiles_.size()) - 1);
}

void MountProfileDialog::duplicateProfile() {
    applyEditorsToCurrent();
    const int row = currentRow();
    if (row < 0 || row >= static_cast<int>(profiles_.size())) {
        return;
    }
    core::MountProfile copy = profiles_[static_cast<std::size_t>(row)];
    copy.name += " (copia)";
    profiles_.push_back(std::move(copy));
    refreshList(static_cast<int>(profiles_.size()) - 1);
}

void MountProfileDialog::removeProfile() {
    if (profiles_.size() <= 1) {
        QMessageBox::information(this, QStringLiteral("Perfiles de montura"),
                                 QStringLiteral("Debe quedar al menos un perfil."));
        return;
    }
    const int row = currentRow();
    if (row < 0 || row >= static_cast<int>(profiles_.size())) {
        return;
    }
    profiles_.erase(profiles_.begin() + static_cast<std::ptrdiff_t>(row));
    refreshList(std::min(row, static_cast<int>(profiles_.size()) - 1));
}

bool MountProfileDialog::validateCurrent() {
    applyEditorsToCurrent();
    if (profiles_.empty()) {
        QMessageBox::warning(this, QStringLiteral("Perfiles de montura"),
                             QStringLiteral("Debe haber al menos un perfil."));
        return false;
    }
    for (std::size_t i = 0; i < profiles_.size(); ++i) {
        if (!core::valid_mount_profile(profiles_[i])) {
            const QString name = profiles_[i].name.empty()
                                     ? QStringLiteral("#%1").arg(static_cast<qulonglong>(i + 1))
                                     : QString::fromStdString(profiles_[i].name);
            QMessageBox::warning(
                this, QStringLiteral("Perfil inválido"),
                QStringLiteral("El perfil \"%1\" necesita nombre, host y dispositivo no vacíos, "
                               "puerto entre 1 y 65535 y baudios > 0.")
                    .arg(name));
            list_->setCurrentRow(static_cast<int>(i));
            return false;
        }
    }
    return true;
}

} // namespace planetcap::ui
