// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "theme_manager.hpp"

#include "planetcap/camera/icamera.hpp"
#include "planetcap/core/centroid.hpp"
#include "planetcap/core/guider.hpp"
#include "planetcap/core/mount_profile.hpp"

#include <QString>
#include <QWidget>

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

class QComboBox;
class QDoubleSpinBox;
class QGroupBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QTimer;

namespace planetcap::ui {

// Pestaña "Guía" del panel derecho: calibración y auto-guiado planetario por
// centroide, con control manual N/S/E/O.
//
// Flujo (orígenes Mock/ST4/INDI): el botón "Calibrar" ejecuta una secuencia
// E/O/N/S con una máquina de estados temporizada por QTimer (hilo GUI) usando
// el centroide que entrega PreviewController (~30 Hz); con las 4 mediciones
// llama a core::calibrate_guider(). El botón "Activar auto-guiado" calcula cada
// `pulse_interval_ms` el error centroide − centro del ROI y emite los pulsos
// que devuelve core::compute_guide_correction() (o su fallback sin calibración).
//
// Cada pulso se entrega por `on_pulse_` (MainWindow lo enruta a
// MockMountGuider, AsiSt4Guider o IndiMountGuider según el origen). Al cambiar
// el origen a Desactivado o al cerrar la ventana (shutdown()), se aborta la
// calibración en curso y se detienen los timers limpiamente.
//
// ST4 (Fase 3): el origen ST4 se habilita cuando la cámara activa es una ZWO ASI
// con puerto ST4 (AsiSt4Guider); los pulsos se emiten por on_pulse_ igual que
// con los demás orígenes. El grupo "Montura INDI" solo se muestra con origen
// INDI.
//
// Teclado: Shift+flechas (↑/↓/→/←) emiten un pulso manual N/S/E/O cuando el
// foco está dentro de la pestaña y el origen está activo (Mock/ST4/INDI); los
// botones enfocados responden a Espacio/Intro (que no debe disparar la grabación
// global).
//
// INDI (Fase 3): cuando libindi está disponible se habilita el grupo "Montura
// INDI" con selector de perfil, edición de perfiles, conectar/desconectar y
// arrancar/detener indiserver. Con origen INDI los pulsos (manuales,
// calibración y auto-guiado) se emiten por on_pulse_ hacia el IndiMountGuider;
// el botón "Aparcar" se habilita solo con la montura INDI conectada. El grupo
// completo (incluido "Aparcar") solo se muestra cuando el origen es INDI.
//
// Thread-safety: solo hilo GUI. addCentroid() no reserva memoria (guarda el
// último centroide en un std::optional preexistente).
class GuidePanel final : public QWidget {
public:
    // Estado de la conexión INDI mostrado en el panel.
    enum class IndiState { Unavailable, Disconnected, Connecting, Connected };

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

    // Habilita/deshabilita orígenes en el combo: ST4 se habilita cuando la
    // cámara ASI activa tiene puerto ST4; INDI si se compiló con libindi.
    // Por defecto solo Mock y Desactivado están activos.
    void setOriginAvailability(bool mock_enabled, bool st4_enabled, bool indi_enabled);

    // --- Integración INDI ---

    // Habilita los controles del grupo "Montura INDI" (requiere binario
    // compilado con libindi). Con false el grupo queda deshabilitado.
    void setIndiAvailable(bool available);

    // Reemplaza la lista de perfiles del combo (conserva la selección por
    // nombre si sigue existiendo).
    void setMountProfiles(const std::vector<core::MountProfile>& profiles);

    // Actualiza el estado de conexión mostrado y la habilitación de controles.
    void setIndiState(IndiState state, const QString& detail = QString());

    // Refleja si PlanetCap ha arrancado su propio indiserver.
    void setIndiServerRunning(bool running);

    [[nodiscard]] core::GuideOrigin origin() const noexcept { return origin_; }
    [[nodiscard]] std::optional<core::MountProfile> currentProfile() const;

    // Estado de guiado para indicadores externos (p. ej. la barra de estado de
    // MainWindow). Solo hilo GUI, lecturas O(1) y allocation-free.
    [[nodiscard]] bool isCalibrating() const noexcept { return calibrating_; }
    [[nodiscard]] bool isAutoGuiding() const noexcept { return auto_running_; }
    // Último error centroide − centro del ROI en píxeles (0 si no hay medición).
    [[nodiscard]] double lastErrorPx() const noexcept { return last_error_px_; }

    // Callbacks INDI (todos desde el hilo GUI).
    void setOnIndiConnect(std::function<void(const core::MountProfile&)> cb);
    void setOnIndiDisconnect(std::function<void()> cb);
    void setOnIndiServerStart(std::function<void(const core::MountProfile&)> cb);
    void setOnIndiServerStop(std::function<void()> cb);
    void setOnEditProfiles(std::function<void()> cb);
    void setOnPark(std::function<void()> cb);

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
    void updateIndiControls();
    void updateIndiVisibility();
    void emitPulse(camera::GuideDirection dir, uint32_t ms);
    [[nodiscard]] bool originActive() const noexcept;
    [[nodiscard]] core::GuiderConfig currentConfig() const;

    QComboBox* origin_combo_{nullptr};
    QLabel* status_label_{nullptr};
    QLabel* calib_label_{nullptr};
    QPushButton* calibrate_button_{nullptr};
    QPushButton* auto_button_{nullptr};
    QPushButton* park_button_{nullptr};
    QGroupBox* indi_group_{nullptr};
    QComboBox* profile_combo_{nullptr};
    QPushButton* edit_profiles_button_{nullptr};
    QPushButton* indi_connect_button_{nullptr};
    QPushButton* indi_server_button_{nullptr};
    QLabel* indi_status_label_{nullptr};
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
    std::function<void(const core::MountProfile&)> on_indi_connect_;
    std::function<void()> on_indi_disconnect_;
    std::function<void(const core::MountProfile&)> on_indi_server_start_;
    std::function<void()> on_indi_server_stop_;
    std::function<void()> on_edit_profiles_;
    std::function<void()> on_park_;

    core::GuideOrigin origin_{core::GuideOrigin::Mock};
    std::optional<core::Centroid> last_centroid_;
    core::GuiderCalibration calibration_{};
    bool auto_running_{false};

    std::vector<core::MountProfile> profiles_;
    IndiState indi_state_{IndiState::Unavailable};
    bool indi_available_{false};
    bool indi_server_running_{false};

    // Estado de la calibración (secuencia E/O/N/S).
    bool calibrating_{false};
    // Último error (px) calculado en onAutoTimer(); 0 cuando no hay auto-guiado.
    double last_error_px_{0.0};
    int calib_index_{0}; // 0=E, 1=O, 2=N, 3=S
    int calib_wait_ticks_{0};
    uint32_t calib_pulse_ms_{0};
    core::GuideVector calib_last_{};
    core::CalibrationMeasurement calib_measurement_{};

    uint32_t roi_width_{0};
    uint32_t roi_height_{0};
};

} // namespace planetcap::ui
