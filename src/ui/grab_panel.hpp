// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include <QString>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;

namespace planetcap::ui {

// Pestaña "Grab" del panel derecho: configuración de grabación y secuencias.
//
// Recoge la carpeta base, el nombre del objetivo, el modo de grabación
// (Libre / Único / Secuencia), el tipo de límite (segundos o frames), el
// número de vídeos y la pausa, además de un checkbox "aparcar montura"
// (habilitado solo cuando hay una montura INDI conectada).
//
// Es un widget de datos puro: no ejecuta nada ni conoce el core de captura.
// MainWindow lee sus getters para construir la CaptureSequence y lanzar el
// SequenceRunner. La vista previa de la ruta automática se actualiza sola al
// cambiar la carpeta base o el objetivo.
//
// Thread-safety: solo hilo GUI.
class GrabPanel final : public QWidget {
public:
    enum class GrabMode { Libre, Single, Sequence };

    explicit GrabPanel(QWidget* parent = nullptr);

    // Habilita/deshabilita los campos de configuración mientras hay una
    // grabación o secuencia en curso (el checkbox de aparcado no se toca aquí:
    // su habilitación depende de la conexión INDI). Al salir de busy se
    // reaplica el estado habilitado según el modo seleccionado.
    void setBusy(bool busy);

    // Habilita/deshabilita el checkbox "Aparcar montura (INDI Park)" según haya
    // una montura INDI conectada. Al deshabilitarlo se conserva la preferencia
    // marcada para cuando se reconecte.
    void setParkAvailable(bool available);

    // True si el usuario marcó "Aparcar montura (INDI Park)" y el checkbox está
    // habilitado (hay conexión INDI).
    [[nodiscard]] bool parkOnFinish() const noexcept;

    [[nodiscard]] GrabMode mode() const noexcept;
    [[nodiscard]] QString baseDir() const;
    [[nodiscard]] QString target() const;
    [[nodiscard]] bool limitIsFrames() const noexcept;
    [[nodiscard]] int limitValue() const;
    [[nodiscard]] int videoCount() const;
    [[nodiscard]] int pauseSeconds() const;

private:
    void updatePathPreview();
    void applyModeEnabledState();
    void applyLimitTypeState();

    QLineEdit* base_dir_edit_{nullptr};
    QPushButton* browse_button_{nullptr};
    QLabel* path_preview_{nullptr};
    QComboBox* target_combo_{nullptr};
    QComboBox* mode_combo_{nullptr};
    QComboBox* limit_type_combo_{nullptr};
    QSpinBox* limit_value_spin_{nullptr};
    QSpinBox* video_count_spin_{nullptr};
    QSpinBox* pause_spin_{nullptr};
    QCheckBox* park_check_{nullptr};
    bool busy_{false};
};

} // namespace planetcap::ui