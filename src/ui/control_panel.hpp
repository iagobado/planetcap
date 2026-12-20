#pragma once

#include "planetcap/camera/icamera.hpp"

#include <QWidget>

#include <functional>

class QPushButton;
class QSpinBox;

namespace planetcap::ui {

// Panel de control de cámara para el MVP: ganancia, exposición, ROI/formato de
// solo lectura y botones Rec/Stop y Snapshot.
//
// Ganancia y exposición se aplican en vivo sobre ICamera; con la MockCamera no
// compiten con grab_frame (no los lee en el hot path). El ROI NO se cambia en
// caliente (requeriría redimensionar el FrameRingBuffer y el PreviewBuffer), por
// eso se muestra como etiqueta informativa.
//
// Thread-safety: solo hilo GUI.
class ControlPanel final : public QWidget {
public:
    explicit ControlPanel(camera::ICamera& camera, QWidget* parent = nullptr);

    // Actualiza el texto del botón Rec/Stop según el estado de grabación.
    void setRecording(bool recording);

    void setOnRecord(std::function<void()> cb) { on_record_ = std::move(cb); }
    void setOnStop(std::function<void()> cb) { on_stop_ = std::move(cb); }
    void setOnSnapshot(std::function<void()> cb) { on_snapshot_ = std::move(cb); }

private:
    camera::ICamera& camera_;
    QSpinBox* gain_spin_{nullptr};
    QSpinBox* exposure_spin_{nullptr};
    QPushButton* rec_button_{nullptr};
    bool recording_{false};

    std::function<void()> on_record_;
    std::function<void()> on_stop_;
    std::function<void()> on_snapshot_;
};

} // namespace planetcap::ui
