// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "theme_manager.hpp"

#include <QColor>
#include <QFile>
#include <QPalette>

namespace planetcap::ui {

ThemeManager::ThemeManager(QApplication& app) : app_(app) {}

QString ThemeManager::resourcePath(Theme theme) {
    return theme == Theme::NightRed ? QStringLiteral(":/themes/night_red.qss")
                                    : QStringLiteral(":/themes/dark.qss");
}

QString ThemeManager::loadStyleSheet(Theme theme) const {
    QFile file(resourcePath(theme));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    return QString::fromUtf8(file.readAll());
}

void ThemeManager::applyPalette(Theme theme) {
    QPalette pal;
    if (theme == Theme::NightRed) {
        // Rojo nocturno: rojos y granates apagados, sin blancos ni azules.
        pal.setColor(QPalette::Window, QColor(5, 0, 0));
        pal.setColor(QPalette::WindowText, QColor(192, 48, 48));
        pal.setColor(QPalette::Base, QColor(20, 0, 0));
        pal.setColor(QPalette::AlternateBase, QColor(20, 0, 0));
        pal.setColor(QPalette::ToolTipBase, QColor(20, 0, 0));
        pal.setColor(QPalette::ToolTipText, QColor(192, 48, 48));
        pal.setColor(QPalette::Text, QColor(192, 48, 48));
        pal.setColor(QPalette::Button, QColor(20, 0, 0));
        pal.setColor(QPalette::ButtonText, QColor(192, 48, 48));
        pal.setColor(QPalette::BrightText, QColor(192, 48, 48));
        pal.setColor(QPalette::Highlight, QColor(102, 17, 17));
        pal.setColor(QPalette::HighlightedText, QColor(192, 48, 48));
        pal.setColor(QPalette::Link, QColor(192, 48, 48));
        pal.setColor(QPalette::Disabled, QPalette::Text, QColor(102, 17, 17));
        pal.setColor(QPalette::Disabled, QPalette::WindowText, QColor(102, 17, 17));
        pal.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(102, 17, 17));
    } else {
        // Oscuro por defecto: fondo #121212, paneles #1E1E1E, texto #E0E0E0.
        pal.setColor(QPalette::Window, QColor(18, 18, 18));
        pal.setColor(QPalette::WindowText, QColor(224, 224, 224));
        pal.setColor(QPalette::Base, QColor(30, 30, 30));
        pal.setColor(QPalette::AlternateBase, QColor(38, 38, 38));
        pal.setColor(QPalette::ToolTipBase, QColor(30, 30, 30));
        pal.setColor(QPalette::ToolTipText, QColor(224, 224, 224));
        pal.setColor(QPalette::Text, QColor(224, 224, 224));
        pal.setColor(QPalette::Button, QColor(30, 30, 30));
        pal.setColor(QPalette::ButtonText, QColor(224, 224, 224));
        pal.setColor(QPalette::BrightText, QColor(255, 80, 80));
        pal.setColor(QPalette::Highlight, QColor(176, 0, 32));
        pal.setColor(QPalette::HighlightedText, QColor(255, 255, 255));
        pal.setColor(QPalette::Link, QColor(220, 80, 80));
        pal.setColor(QPalette::Disabled, QPalette::Text, QColor(120, 120, 130));
    }
    app_.setPalette(pal);
}

void ThemeManager::apply(Theme theme) {
    app_.setStyle(QStringLiteral("Fusion"));
    applyPalette(theme);
    app_.setStyleSheet(loadStyleSheet(theme));
    current_ = theme;
    if (on_theme_changed_) {
        on_theme_changed_(theme);
    }
}

void ThemeManager::toggle() {
    apply(current_ == Theme::Dark ? Theme::NightRed : Theme::Dark);
}

} // namespace planetcap::ui
