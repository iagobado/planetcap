#pragma once

#include "theme_manager.hpp"

#include "planetcap/camera/icamera.hpp"
#include "planetcap/core/centroid.hpp"
#include "planetcap/core/guider.hpp"

#include <QString>
#include <QWidget>

#include <cstdint>
#include <functional>
#include <optional>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QTimer;

namespace planetcap::ui {

// Pestaña "Guía" del panel derecho: calibración y auto-guiado planetario por
// centroide, con control manual N/S/E/O.
//
// Flujo (origen Mock): el botón "Calibrar" ejecuta una secuencia E/O/N/S con
// una máquina de estados temporizada por QTimer (hilo GUI) usando el centroide
// que entrega PreviewController (~30 Hz); con las 4 mediciones llama a
// core::calibrate_guider(). El botón "Activar auto-guiado" calcula cada
// `pulse_interval_ms` el error centroide − centro del ROI y emite los pulsos
// que devuelve core::compute_guide_correction() (o su fallback sin calibración).
//
// Cada pulso se entrega por `on_pulse_` (MainWindow lo enlaza con
// IMountGuider::pulse). Al cambiar el origen a Desactivado o al cerrar la
// ventana (shutdown()), se aborta la calibración en curso y se detienen los
// timers limpiamente.
//
// Teclado: Shift+flechas (↑/↓/→/←) emiten un pulso manual N/S/E/O cuando el
// foco está dentro de la pestaña y el origen es Mock; los botones enfocados
// responden a Espacio/Intro (que no debe disparar la grabación global).
//
// Thread-safety: solo hilo GUI. addCentroid() no reserva memoria (guarda el
// último centroide en un std::optional preexistente).
class GuidePanel final : public QWidget {
public:
    explicit GuidePanel(QWidget* parent = nullptr);

    // Adapta el tema (el panel no dibuja con QPainter propio; los colores los
    // aplica el QSS global). Se conserva por coherencia con el resto de pestañas.
    void setTheme(Theme theme);

    // Centroide más reciente (~30 Hz) o std::nullopt si no hay señal.
    void addCentroid(const std::optional<core::Centroid>& centroid);

    // Dimensiones actuales del ROI en píxeles (centro de referencia = w/2, h/2).
    void setRoi(uint32_t width, uint32_t height);

    // Callback al emitir un pulso de guiado (dirección, duración en ms).
    void setOnPulse(std::function<void(camera::GuideDirection, uint32_t)> cb);

    // Callback al cambiar el origen de guiado.
    void setOnOriginChanged(std::function<void(core::GuideOrigin)> cb);

    // Callback para congelar/descongelar la deriva simulada de la MockCamera
    // mientras calibra o auto-guía (true = deriva activada).
    void setOnDriftEnabled(std::function<void(bool)> cb);

    // Habilita/deshabilita orígenes en el combo (ST4/INDI sin hardware real se
    // deshabilitan). Por defecto solo Mock y Desactivado están activos.
    void setOriginAvailability(bool mock_enabled, bool st4_enabled, bool indi_enabled);

    // Aborta la calibración en curso, detiene el auto-guiado y los timers
    // (cierre de ventana). Idempotente.
    void shutdown();

private:
    void onOriginChanged();
    void onAutoToggled(bool checked);
    void startCalibration();
    void abortCalibration(const QString& reason);
    void issueCalibPulse();
    void onCalibTimer();
    void onAutoTimer();
    void stopAutoguide();
    void updateControlsEnabled();
    void updateMockDrift();
    void emitPulse(camera::GuideDirection dir, uint32_t ms);
    [[nodiscard]] core::GuiderConfig currentConfig() const;

    QComboBox* origin_combo_{nullptr};
    QLabel* status_label_{nullptr};
    QLabel* calib_label_{nullptr};
    QPushButton* calibrate_button_{nullptr};
    QPushButton* auto_button_{nullptr};
    QPushButton* park_button_{nullptr};
    QPushButton* north_button_{nullptr};
    QPushButton* south_button_{nullptr};
    QPushButton* east_button_{nullptr};
    QPushButton* west_button_{nullptr};
    QDoubleSpinBox* aggressiveness_spin_{nullptr};
    QDoubleSpinBox* dead_zone_spin_{nullptr};
    QSpinBox* max_pulse_spin_{nullptr};
    QSpinBox* interval_spin_{nullptr};
    QSpinBox* manual_pulse_spin_{nullptr};
    QTimer* calibrate_timer_{nullptr};
    QTimer* auto_timer_{nullptr};

    std::function<void(camera::GuideDirection, uint32_t)> on_pulse_;
    std::function<void(core::GuideOrigin)> on_origin_changed_;
    std::function<void(bool)> on_drift_enabled_;

    core::GuideOrigin origin_{core::GuideOrigin::Mock};
    std::optional<core::Centroid> last_centroid_;
    core::GuiderCalibration calibration_{};
    bool auto_running_{false};

    // Estado de la calibración (secuencia E/O/N/S).
    bool calibrating_{false};
    int calib_index_{0}; // 0=E, 1=O, 2=N, 3=S
    int calib_wait_ticks_{0};
    uint32_t calib_pulse_ms_{0};
    core::GuideVector calib_last_{};
    core::CalibrationMeasurement calib_measurement_{};

    uint32_t roi_width_{0};
    uint32_t roi_height_{0};
};

} // namespace planetcap::ui
