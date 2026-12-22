// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "planetcap/core/mount_profile.hpp"

#include <QDialog>

#include <vector>

class QDialogButtonBox;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;

namespace planetcap::ui {

// Diálogo modal para editar la lista de perfiles de montura INDI: añadir,
// duplicar, eliminar y editar sus campos (nombre, host, puerto, dispositivo,
// puerto serie, baudios y driver). No persiste en disco por sí mismo: al
// aceptar, MainWindow recoge profiles() y lo guarda con saveMountProfiles().
//
// Uso: hilo GUI. No es allocation-free (diálogo de configuración, fuera del
// hot path de captura).
class MountProfileDialog final : public QDialog {
public:
    explicit MountProfileDialog(const std::vector<core::MountProfile>& profiles,
                                QWidget* parent = nullptr);

    [[nodiscard]] std::vector<core::MountProfile> profiles() const;

private:
    void refreshList(int select_row);
    void loadCurrentIntoEditors();
    void applyEditorsToCurrent();
    void onRowChanged(int row);
    void addProfile();
    void duplicateProfile();
    void removeProfile();
    [[nodiscard]] int currentRow() const;
    bool validateCurrent();

    std::vector<core::MountProfile> profiles_;
    QListWidget* list_{nullptr};
    QLineEdit* name_edit_{nullptr};
    QLineEdit* host_edit_{nullptr};
    QSpinBox* port_spin_{nullptr};
    QLineEdit* device_edit_{nullptr};
    QLineEdit* serial_edit_{nullptr};
    QSpinBox* baud_spin_{nullptr};
    QLineEdit* driver_edit_{nullptr};
    QPushButton* add_button_{nullptr};
    QPushButton* duplicate_button_{nullptr};
    QPushButton* remove_button_{nullptr};
    QDialogButtonBox* buttons_{nullptr};
    bool updating_{false};
};

} // namespace planetcap::ui
