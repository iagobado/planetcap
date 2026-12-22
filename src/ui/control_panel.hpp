// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "planetcap/camera/icamera.hpp"

#include <QWidget>

#include <functional>

class QLabel;
class QPushButton;
class QSlider;
class QSpinBox;

namespace planetcap::ui {

// Panel de control de cámara para el MVP: ganancia y exposición con slider +
// campo numérico sincronizados, ROI/formato informativos y botones
// Rec/Stop y Snapshot.
//
// Ganancia y exposición se aplican en vivo sobre ICamera; con la MockCamera no
// compiten con grab_frame (no los lee en el hot path). La exposición usa un
// slider logarítmico (1 µs .. 1 s) por su gran rango dinámico; la ganancia es
// lineal (-1000 .. 1000). El ROI se muestra como etiqueta informativa y se
// actualiza con setRoiLabel() cuando la UI aplica un nuevo ROI (su cambio real
// lo gestiona MainWindow deteniendo/reiniciando la captura).
//
// Accesibilidad: nombres/descripciones accesibles y tooltips en los controles
// clave, orden de tabulación lógico y mnemónicos (&Ganancia, &Exposición,
// &Snapshot PNG).
//
// Thread-safety: solo hilo GUI.
class ControlPanel final : public QWidget {
public:
    explicit ControlPanel(camera::ICamera& camera, QWidget* parent = nullptr);

    // Actualiza el texto y el nombre accesible del botón Rec/Stop.
    void setRecording(bool recording);

    // Actualiza la etiqueta informativa del ROI con el ROI vigente.
    void setRoiLabel(const camera::Roi& roi);

    // Cambia la cámara controlada (al seleccionar otra en MainWindow) y
    // resincroniza sliders/campos con sus valores actuales sin disparar
    // set_gain/set_exposure_us (QSignalBlocker).
    void set_camera(camera::ICamera& camera);

    // Extremos del orden de tabulación interno del panel. MainWindow los usa
    // para encadenar el foco con la barra de pestañas del panel derecho
    // (Snapshot PNG -> pestañas). Devuelven nullptr solo antes de construir.
    [[nodiscard]] QWidget* firstFocusWidget() const noexcept;
    [[nodiscard]] QWidget* lastFocusWidget() const noexcept;

    void setOnRecord(std::function<void()> cb) { on_record_ = std::move(cb); }
    void setOnStop(std::function<void()> cb) { on_stop_ = std::move(cb); }
    void setOnSnapshot(std::function<void()> cb) { on_snapshot_ = std::move(cb); }

private:
    // Mapeo logarítmico entre la posición del slider (0..600) y la exposición
    // en microsegundos (1..1_000_000). Funciones puras, sin allocation.
    [[nodiscard]] static int sliderToExposureUs(int slider_pos);
    [[nodiscard]] static int exposureUsToSlider(int exposure_us);

    camera::ICamera* camera_{nullptr};
    QSlider* gain_slider_{nullptr};
    QSpinBox* gain_spin_{nullptr};
    QSlider* exposure_slider_{nullptr};
    QSpinBox* exposure_spin_{nullptr};
    QLabel* roi_label_{nullptr};
    QPushButton* rec_button_{nullptr};
    QPushButton* snapshot_button_{nullptr};
    bool recording_{false};

    std::function<void()> on_record_;
    std::function<void()> on_stop_;
    std::function<void()> on_snapshot_;
};

} // namespace planetcap::ui
