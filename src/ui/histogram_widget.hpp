// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "theme_manager.hpp"

#include <QColor>
#include <QWidget>

#include <array>
#include <cstdint>

namespace planetcap::ui {

// Widget que dibuja un histograma Mono8 de 256 bins. El controlador le pasa un
// snapshot de los bins en cada actualización (copia del array, sin asignaciones
// dinámicas) y el widget lo pinta en paintEvent().
//
// Indicador de exposición: muestra "Max: XXX / 255 (YY%)" con el nivel de
// intensidad más alto presente en el frame (bin no nulo más alto). Si el pico
// alcanza saturación (>= 99%) el texto se resalta en rojo y en negrita.
//
// Thread-safety: debe usarse solo desde el hilo GUI.
class HistogramWidget final : public QWidget {
public:
    explicit HistogramWidget(QWidget* parent = nullptr);

    // Actualiza el histograma mostrado (copia de 256 bins) y programa repintado.
    void setHistogram(const std::array<uint32_t, 256>& bins);

    // Adapta los colores de fondo, barras y texto al tema activo y repinta.
    void setTheme(Theme theme);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    std::array<uint32_t, 256> bins_{};
    uint32_t max_{0};        // Mayor cuenta de bin (para escalar las barras).
    int max_level_{0};       // Nivel de intensidad más alto presente (0..255).
    int percent_{0};         // max_level_ expresado como % de 255 (0..100).
    bool saturated_{false};  // true si percent_ >= 99.
    QColor background_{18, 18, 18};
    QColor bar_{220, 60, 60};
    QColor text_{200, 200, 208};
    QColor saturated_text_{255, 96, 96};
};

} // namespace planetcap::ui
