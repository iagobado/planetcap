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
// (deshabilitado hasta la Fase 3/4 con hardware real).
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
    // grabación o secuencia en curso (el checkbox de aparcado permanece
    // deshabilitado en esta fase). Al salir de busy se reaplica el estado
    // habilitado según el modo seleccionado.
    void setBusy(bool busy);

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