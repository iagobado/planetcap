// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "theme_manager.hpp"

#include <QColor>
#include <QWidget>

#include <array>
#include <cstddef>

namespace planetcap::ui {

// Gráfica de evolución temporal de la métrica de nitidez (sparkline).
//
// Mantiene un buffer circular pre-asignado de kMaxSamples muestras (sin
// allocations por tick). En paintEvent() auto-escala el eje Y entre 0 y el
// máximo de la ventana visible y dibuja la línea con QPainter, con colores
// adaptados al tema activo (sin blancos/azules en NightRed).
//
// Thread-safety: debe usarse solo desde el hilo GUI.
class FocusGraph final : public QWidget {
public:
    explicit FocusGraph(QWidget* parent = nullptr);

    // Añade una muestra al final de la gráfica (valores negativos/NaN → 0).
    void pushSample(double value);

    // Vacía la gráfica.
    void reset();

    // Adapta los colores al tema activo y repinta.
    void setTheme(Theme theme);

    [[nodiscard]] std::size_t sampleCount() const noexcept { return count_; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    static constexpr std::size_t kMaxSamples = 512;

    std::array<double, kMaxSamples> samples_{};
    std::size_t head_{0};  // Próximo índice de escritura.
    std::size_t count_{0}; // Número de muestras válidas (<= kMaxSamples).

    QColor background_{18, 18, 18};
    QColor line_{220, 60, 60};
    QColor grid_{60, 60, 66};
};

} // namespace planetcap::ui
