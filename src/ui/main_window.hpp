// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "control_panel.hpp"
#include "preview_controller.hpp"
#include "theme_manager.hpp"

#include "planetcap/camera/icamera.hpp"
#include "planetcap/core/capture_engine.hpp"
#include "planetcap/core/mount_profile.hpp"
#include "planetcap/core/null_writer.hpp"
#include "planetcap/core/ser_writer.hpp"

#include <QMainWindow>
#include <QString>
#include <QTimer>

#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

class QButtonGroup;
class QCloseEvent;
class QComboBox;
class QEvent;
class QLabel;
class QPushButton;
class QToolButton;

namespace planetcap::core {
class CaptureSequence;
class SequenceRunner;
} // namespace planetcap::core

namespace planetcap::camera {
class MockMountGuider;
} // namespace planetcap::camera

namespace planetcap::indi {
class IndiMountGuider;
} // namespace planetcap::indi

namespace planetcap::ui {

class PreviewWidget;
class HistogramWidget;
class GrabPanel;
class FocusPanel;
class AdcPanel;
class GuidePanel;
class IndiServerManager;
class CameraManager;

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
// Cámaras: MainWindow usa el CameraManager para cambiar entre la MockCamera y
// las ZWO ASI detectadas (selector + botón Actualizar en la barra superior).
// El cambio se hace con el CaptureEngine parado (stop -> abrir nueva/cerrar
// anterior -> engine.set_camera() -> start) y se rechaza durante una
// grabación/secuencia (revirtiendo el combo con QSignalBlocker). Los pulsos ST4
// se enrutan al AsiSt4Guider de la cámara activa.
//
// Thread-safety: solo hilo GUI. No posee los objetos de core (cameras, ring,
// writer, preview, engine); deben vivir más que esta ventana.
class MainWindow final : public QMainWindow {
public:
    MainWindow(CameraManager& cameras,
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
    // Filtro de teclado a nivel de aplicación: gestiona los atajos globales
    // Espacio/R/S/T solo cuando el foco no está en un control interactivo (ver
    // hasInteractiveFocus). Se instala sobre qApp en el constructor.
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    enum class ActiveCapture { None, Libre, Sequence };
    // Estado INDI que MainWindow reenvía a GuidePanel (el callback del
    // IndiMountGuider llega desde su hilo worker y se marshala al hilo GUI).
    enum class IndiUiState { Disconnected, Connecting, Connected };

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
    // Refresca los indicadores permanentes de la barra de estado (grabación,
    // foco y guiado); solo repinta el texto que cambia.
    void updateStatusIndicator();
    void updateTheme(Theme theme);
    // Aplica un ROI seleccionado en el preview (coordenadas locales al frame
    // mostrado) deteniendo/reiniciando la captura de forma segura. Se ignora
    // durante una grabación/secuencia.
    void applyRoi(int x, int y, int w, int h);
    // Vuelve al ROI completo del sensor (acción "ROI Máx").
    void applyFullRoi();
    // Cambia entre Mono8 y RGB24 (modo color del asistente ADC) deteniendo y
    // reiniciando el motor; se rechaza durante una grabación/secuencia.
    void applyColorMode(bool color);

    // --- Selección de cámara (Mock / ZWO ASI) ---
    // Actualiza la UI dependiente de la cámara activa (controles de simulación
    // solo Mock, modo color para Mock o ASI en color, disponibilidad de ST4 e
    // INDI, ROI, sliders de ControlPanel).
    void configureCameraUi();
    // Cambia la cámara activa (combo de la barra superior) de forma segura.
    void onCameraSelected(int index);
    // Re-enumera cámaras ASI conectadas y reconstruye el combo.
    void refreshCameras();

    // --- Integración INDI (montura + indiserver) ---
    void connectIndi(const core::MountProfile& profile);
    void disconnectIndi();
    void onIndiStateChanged(IndiUiState state, const std::string& detail);
    void startIndiServer(const core::MountProfile& profile);
    void stopIndiServer();
    void editMountProfiles();
    void parkMount();
    // Aparca al terminar una grabación/secuencia si el checkbox de GrabPanel
    // está marcado y hay montura INDI conectada.
    void maybeParkOnFinish();
    // Desconecta la montura y detiene el indiserver propio (cierre ordenado).
    void shutdownIndi();

    // True si el widget con foco es un control que debe recibir la tecla
    // (botón, campo de texto, spin box, combo, slider, barra de pestañas o
    // vista de items) en vez de disparar un atajo global.
    [[nodiscard]] bool hasInteractiveFocus() const;

    [[nodiscard]] core::CaptureSequence buildSequence() const;
    [[nodiscard]] static QString formatElapsed(uint32_t elapsed_ms);

    CameraManager& cameras_;
    camera::ICamera* camera_{nullptr};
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
    AdcPanel* adc_panel_{nullptr};
    GuidePanel* guide_panel_{nullptr};
    QPushButton* theme_button_{nullptr};
    QComboBox* camera_combo_{nullptr};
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
    // Indicadores permanentes de la barra de estado (esquina derecha):
    // grabación/secuencia, nitidez (foco) y estado de guiado.
    QLabel* rec_status_label_{nullptr};
    QLabel* focus_status_label_{nullptr};
    QLabel* guide_status_label_{nullptr};
    PreviewController* controller_{nullptr};

    // Montura simulada (solo con MockCamera). Se destruye antes que la cámara
    // (que es externa y vive más que MainWindow).
    std::unique_ptr<camera::MockMountGuider> mount_guider_;

    // Montura INDI e indiserver propio (solo si se compiló con libindi).
    // IndiMountGuider se declara después de IndiServerManager para destruirse
    // antes (primero se desconecta el cliente y luego se para el servidor).
    std::unique_ptr<IndiServerManager> indi_server_;
#ifdef PLANETCAP_HAS_INDI
    std::unique_ptr<indi::IndiMountGuider> indi_guider_;
#endif
    std::vector<core::MountProfile> mount_profiles_;

    // runner_ se declara ANTES que sequence_thread_ para que, al destruirse
    // MainWindow, el jthread se una (request_stop + join en ~jthread) antes de
    // liberar runner_ (evita usar memoria ya liberada en el hilo de secuencia).
    std::unique_ptr<core::SequenceRunner> runner_;
    std::jthread sequence_thread_;
    QTimer sequence_poll_timer_;

    ActiveCapture active_capture_{ActiveCapture::None};
    QString recording_path_;
    // Refresco suave (~500 ms) de los indicadores de la barra de estado.
    QTimer status_poll_timer_;
    // Caché de los últimos valores mostrados para no repintar texto redundante.
    double last_focus_value_{0.0};
    bool has_focus_{false};
    std::chrono::steady_clock::time_point libre_start_tp_{};
    QString last_rec_status_;
    QString last_focus_status_;
    QString last_guide_status_;
};

} // namespace planetcap::ui
