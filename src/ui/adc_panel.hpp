// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "theme_manager.hpp"

#include "planetcap/core/adc.hpp"

#include <QWidget>

#include <cstdint>
#include <functional>
#include <optional>

class QCheckBox;
class QLabel;
class QSlider;

namespace planetcap::ui {

class AdcIndicator;

// Pestaña "ADC" del panel derecho: asistente de dispersión atmosférica.
//
// Muestra la separación entre los canales Rojo y Azul (distancia, Δx, Δy y
// ángulo) calculada por PreviewController sobre frames RGB8, más una diana
// visual (AdcIndicator). Cuando el formato no es color (Mono8) muestra un aviso
// y deja la lectura en "—". Con MockCamera ofrece controles de simulación:
// checkbox "Modo color (RGB8)" y slider de dispersión simulada.
//
// Thread-safety: solo hilo GUI. setSample() no reserva memoria (actualiza
// etiquetas y el estado interno del indicador).
class AdcPanel final : public QWidget {
public:
    explicit AdcPanel(QWidget* parent = nullptr);

    // Muestra una nueva medición (~30 Hz) o std::nullopt si no hay señal.
    void setSample(const std::optional<core::AdcSeparation>& sample);

    // Adapta el tema del indicador y repinta.
    void setTheme(Theme theme);

    // Indica si el formato actual permite medir dispersión (RGB). Si es false
    // se muestra el aviso de modo Mono8.
    void setColorAvailable(bool color);

    // Muestra/oculta los controles de simulación de la MockCamera (slider de
    // dispersión + etiqueta) y fija el valor inicial en píxeles.
    void showTestControls(bool visible, int32_t initial_dispersion);

    // Muestra/oculta el checkbox "Modo color (RGB8)" (disponible con la
    // MockCamera o con una cámara real en color, p. ej. ZWO ASI462MC).
    void showColorModeControl(bool visible);

    // Fija el estado del checkbox "Modo color (RGB8)" sin emitir el callback
    // (QSignalBlocker), p. ej. para revertirlo si se rechaza la petición.
    void setColorModeChecked(bool checked);

    // Callback al mover el slider de dispersión simulada (píxeles).
    void setOnDispersionChanged(std::function<void(int32_t)> cb);

    // Callback al marcar/desmarcar el checkbox de modo color (true = RGB8).
    void setOnColorModeChanged(std::function<void(bool)> cb);

private:
    QLabel* sep_label_{nullptr};
    QLabel* dx_label_{nullptr};
    QLabel* dy_label_{nullptr};
    QLabel* angle_label_{nullptr};
    QLabel* warning_label_{nullptr};
    QLabel* dispersion_label_{nullptr};
    QCheckBox* color_check_{nullptr};
    QSlider* dispersion_slider_{nullptr};
    AdcIndicator* indicator_{nullptr};
    std::function<void(int32_t)> on_dispersion_changed_;
    std::function<void(bool)> on_color_mode_changed_;
};

} // namespace planetcap::ui