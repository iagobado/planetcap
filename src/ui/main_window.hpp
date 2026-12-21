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
#include <QTimer>

#include <memory>
#include <thread>

class QButtonGroup;
class QCloseEvent;
class QLabel;
class QPushButton;
class QToolButton;

namespace planetcap::core {
class CaptureSequence;
class SequenceRunner;
} // namespace planetcap::core

namespace planetcap::ui {

class PreviewWidget;
class HistogramWidget;
class GrabPanel;
class FocusPanel;

// Ventana principal de PlanetCap (MVP): preview OpenGL central + panel de
// control, histograma acotado y pestaña "Grab" (grabación libre / secuencias),
// más barra de estado inferior con el progreso de la cola de captura.
//
// Coordina Rec/Stop según el modo elegido en GrabPanel:
// - Libre: swap manual NullWriter <-> SerWriter con el motor parado, escribiendo
//   en la ruta automática {base}/{target}/{YYYY-MM-DD}/{target}_{HHMMSS}_000.ser.
// - Único/Secuencia: construye una CaptureSequence y la ejecuta en un
//   SequenceRunner sobre un std::jthread; se detiene el preview antes y se
//   reanuda al terminar (camera.start_capture() + engine.start() con NullWriter).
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

    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    enum class ActiveCapture { None, Libre, Sequence };

    void startRecording();
    void stopRecording();
    // Alterna grabación (usado por los atajos de teclado R y Espacio).
    void toggleRecording();
    void startLibreRecording();
    void stopLibreRecording();
    void startSequence();
    void stopSequence();
    void takeSnapshot();
    void onStats(const PreviewController::Stats& stats);
    void onSequencePoll();
    void updateTheme(Theme theme);
    // Aplica un ROI seleccionado en el preview (coordenadas locales al frame
    // mostrado) deteniendo/reiniciando la captura de forma segura. Se ignora
    // durante una grabación/secuencia.
    void applyRoi(int x, int y, int w, int h);
    // Vuelve al ROI completo del sensor (acción "ROI Máx").
    void applyFullRoi();

    [[nodiscard]] core::CaptureSequence buildSequence() const;
    [[nodiscard]] static QString formatElapsed(uint32_t elapsed_ms);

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
    GrabPanel* grab_panel_{nullptr};
    FocusPanel* focus_panel_{nullptr};
    QPushButton* theme_button_{nullptr};
    QButtonGroup* zoom_group_{nullptr};
    QToolButton* zoom_fit_button_{nullptr};
    QToolButton* zoom_100_button_{nullptr};
    QToolButton* zoom_200_button_{nullptr};
    QToolButton* reticle_button_{nullptr};
    QToolButton* roi_max_button_{nullptr};
    QLabel* fps_label_{nullptr};
    QLabel* ring_label_{nullptr};
    QLabel* drop_label_{nullptr};
    QLabel* rec_label_{nullptr};
    QLabel* queue_label_{nullptr};
    PreviewController* controller_{nullptr};

    // runner_ se declara ANTES que sequence_thread_ para que, al destruirse
    // MainWindow, el jthread se una (request_stop + join en ~jthread) antes de
    // liberar runner_ (evita usar memoria ya liberada en el hilo de secuencia).
    std::unique_ptr<core::SequenceRunner> runner_;
    std::jthread sequence_thread_;
    QTimer sequence_poll_timer_;

    ActiveCapture active_capture_{ActiveCapture::None};
    QString recording_path_;
};

} // namespace planetcap::ui
