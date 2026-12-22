// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "theme_manager.hpp"

#include "planetcap/core/adc.hpp"

#include <QColor>
#include <QWidget>

#include <optional>

namespace planetcap::ui {

// Diana visual del asistente ADC: dibuja con QPainter una retícula con los
// puntos R, G y B (proyectados en pantalla) para ver de un vistazo la
// alineación de los canales. El canal G actúa como referencia (centrado) cuando
// tiene señal; si no, se toma el punto medio R–B. Los ejes se auto-escalan
// (con un mínimo de 2 px de referencia) para que separaciones pequeñas se vean;
// la lectura exacta en píxeles está en las etiquetas de AdcPanel.
//
// Colores adaptados al tema (en NightRed, tonos rojos/oscuros sin blancos ni
// azules brillantes).
//
// Thread-safety: debe usarse solo desde el hilo GUI. setSeparation()/clear() no
// reservan memoria.
class AdcIndicator final : public QWidget {
public:
    explicit AdcIndicator(QWidget* parent = nullptr);

    // Fija la separación a representar (std::nullopt ⇒ sin señal: solo diana).
    void setSeparation(const std::optional<core::AdcSeparation>& separation);

    // Limpia la muestra (sin señal).
    void clear();

    // Adapta los colores al tema activo y repinta.
    void setTheme(Theme theme);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    std::optional<core::AdcSeparation> separation_;

    QColor background_{18, 18, 18};
    QColor grid_{60, 60, 66};
    QColor vector_color_{90, 90, 96};
    QColor r_color_{224, 64, 64};
    QColor g_color_{64, 192, 96};
    QColor b_color_{64, 128, 224};
};

} // namespace planetcap::ui