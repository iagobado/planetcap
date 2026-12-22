// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "theme_manager.hpp"

#include <QWidget>

#include <cstdint>
#include <functional>

class QLabel;
class QPushButton;
class QSlider;

namespace planetcap::ui {

class FocusGraph;

// Pestaña "Foco" del panel derecho: medidor de nitidez en tiempo real.
//
// Muestra el valor actual y el pico desde el último reset, una gráfica de
// evolución temporal (FocusGraph) y un slider opcional de desenfoque simulado
// (visible solo cuando la cámara es la MockCamera). La métrica la calcula
// PreviewController (~30 Hz, fuera del hilo de captura) y llega por addSample().
// El pico y el reset son estado de UI interno.
//
// Thread-safety: solo hilo GUI. addSample() no reserva memoria (actualiza
// etiquetas y el buffer circular pre-asignado de FocusGraph).
class FocusPanel final : public QWidget {
public:
    explicit FocusPanel(QWidget* parent = nullptr);

    // Añade una nueva muestra: actualiza valor actual, pico y gráfica.
    void addSample(double value);

    // Reinicia pico, valor mostrado y gráfica.
    void reset();

    // Adapta el tema de la gráfica y repinta.
    void setTheme(Theme theme);

    // Muestra u oculta el slider de desenfoque simulado y fija su valor inicial
    // (radio en píxeles, 0 = nítido).
    void showBlurSlider(bool visible, uint32_t initial_radius);

    // Callback invocado al mover el slider de desenfoque (radio en píxeles).
    void setOnBlurChanged(std::function<void(uint32_t)> cb);

private:
    QLabel* value_label_{nullptr};
    QLabel* peak_label_{nullptr};
    QLabel* blur_label_{nullptr};
    QPushButton* reset_button_{nullptr};
    QSlider* blur_slider_{nullptr};
    FocusGraph* graph_{nullptr};
    double peak_{0.0};
    std::function<void(uint32_t)> on_blur_changed_;
};

} // namespace planetcap::ui
