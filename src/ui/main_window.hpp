#pragma once

#include "control_panel.hpp"
#include "preview_controller.hpp"
#include "theme_manager.hpp"

#include "planetcap/camera/icamera.hpp"
#include "planetcap/core/capture_engine.hpp"
#include "planetcap/core/null_writer.hpp"
#include "planetcap/core/ser_writer.hpp"

#include <QMainWindow>
#include <QString>

class QLabel;
class QPushButton;

namespace planetcap::ui {

class PreviewWidget;
class HistogramWidget;

// Ventana principal de PlanetCap (MVP): preview OpenGL central + panel de
// control y panel de estado (histograma, FPS captura/render, uso del ring,
// dropped/errores).
//
// Coordina Rec/Stop respetando el contrato de CaptureEngine: abrir/cerrar el
// SerWriter solo con el motor parado (stop() -> swap de writer -> start()).
//
// Thread-safety: solo hilo GUI. No posee los objetos de core (camera, ring,
// writer, preview, engine); deben vivir más que esta ventana.
class MainWindow final : public QMainWindow {
public:
    MainWindow(camera::ICamera& camera,
               core::FrameRingBuffer& ring,
               core::SerWriter& ser,
               core::NullWriter& null_writer,
               core::PreviewBuffer& preview,
               core::CaptureEngine& engine,
               ThemeManager& theme,
               QWidget* parent = nullptr);

private:
    void startRecording();
    void stopRecording();
    // Alterna grabación (usado por los atajos de teclado R y Espacio).
    void toggleRecording();
    void takeSnapshot();
    void onStats(const PreviewController::Stats& stats);
    void updateTheme(Theme theme);

    camera::ICamera& camera_;
    core::FrameRingBuffer& ring_;
    core::SerWriter& ser_;
    core::NullWriter& null_writer_;
    core::PreviewBuffer& preview_;
    core::CaptureEngine& engine_;
    ThemeManager& theme_;

    PreviewWidget* preview_widget_{nullptr};
    HistogramWidget* histogram_widget_{nullptr};
    ControlPanel* control_panel_{nullptr};
    QPushButton* theme_button_{nullptr};
    QLabel* fps_label_{nullptr};
    QLabel* ring_label_{nullptr};
    QLabel* drop_label_{nullptr};
    QLabel* rec_label_{nullptr};
    PreviewController* controller_{nullptr};

    bool recording_{false};
    QString recording_path_;
};

} // namespace planetcap::ui
