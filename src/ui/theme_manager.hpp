// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include <QApplication>
#include <QString>

#include <functional>

namespace planetcap::ui {

// Tema visual de la aplicación.
enum class Theme { Dark, NightRed };

// Gestiona la apariencia de la UI: aplica estilo Fusion + QPalette + hoja de
// estilo QSS (embebida en recursos en :/themes/) sobre la QApplication.
//
// Precondición: el QApplication debe existir antes de construir el manager.
// Thread-safety: debe usarse solo desde el hilo GUI (igual que QApplication).
// No es allocation-free, pero cambiar de tema es una operación de UI poco
// frecuente y nunca ocurre en el hot path de captura.
class ThemeManager final {
public:
    explicit ThemeManager(QApplication& app);
    ThemeManager(const ThemeManager&) = delete;
    ThemeManager& operator=(const ThemeManager&) = delete;

    // Aplica el tema indicado (estilo, paleta y QSS) y notifica el cambio.
    void apply(Theme theme);

    // Alterna entre Dark y NightRed.
    void toggle();

    [[nodiscard]] Theme current() const noexcept { return current_; }

    // Ruta del recurso QSS asociada a un tema.
    [[nodiscard]] static QString resourcePath(Theme theme);

    // Callback invocado tras cada apply() con el tema recién aplicado.
    void setOnThemeChanged(std::function<void(Theme)> cb) {
        on_theme_changed_ = std::move(cb);
    }

private:
    [[nodiscard]] QString loadStyleSheet(Theme theme) const;
    void applyPalette(Theme theme);

    QApplication& app_;
    Theme current_{Theme::Dark};
    std::function<void(Theme)> on_theme_changed_;
};

} // namespace planetcap::ui
