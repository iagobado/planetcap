#pragma once

#include <QApplication>
#include <QColor>
#include <QPalette>
#include <QString>

namespace planetcap::ui {

// Aplica un tema oscuro con acentos rojos (modo noche para astronomía).
// Precondición: llamarse tras crear QApplication y antes de crear widgets.
// Thread-safety: debe invocarse en el hilo GUI.
inline void apply_dark_theme(QApplication& app) {
    app.setStyle(QStringLiteral("Fusion"));

    QPalette pal;
    pal.setColor(QPalette::Window, QColor(16, 16, 20));
    pal.setColor(QPalette::WindowText, QColor(224, 224, 224));
    pal.setColor(QPalette::Base, QColor(24, 24, 32));
    pal.setColor(QPalette::AlternateBase, QColor(32, 32, 40));
    pal.setColor(QPalette::ToolTipBase, QColor(32, 32, 40));
    pal.setColor(QPalette::ToolTipText, QColor(224, 224, 224));
    pal.setColor(QPalette::Text, QColor(224, 224, 224));
    pal.setColor(QPalette::Button, QColor(38, 38, 48));
    pal.setColor(QPalette::ButtonText, QColor(224, 224, 224));
    pal.setColor(QPalette::BrightText, QColor(255, 80, 80));
    pal.setColor(QPalette::Highlight, QColor(176, 0, 32));
    pal.setColor(QPalette::HighlightedText, QColor(255, 255, 255));
    pal.setColor(QPalette::Link, QColor(220, 80, 80));
    pal.setColor(QPalette::Disabled, QPalette::Text, QColor(120, 120, 130));
    app.setPalette(pal);

    app.setStyleSheet(QStringLiteral(
        "QMainWindow, QWidget { background-color: #101014; color: #e0e0e0; }"
        "QGroupBox { border: 1px solid #3a1d22; border-radius: 4px; margin-top: 8px;"
        " padding-top: 8px; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 8px; padding: 0 4px;"
        " color: #e08080; }"
        "QPushButton { background-color: #262630; border: 1px solid #3a1d22;"
        " border-radius: 4px; padding: 6px 10px; }"
        "QPushButton:hover { background-color: #32202a; }"
        "QPushButton:pressed { background-color: #b00020; }"
        "QPushButton#recButton { background-color: #b00020; border: 1px solid #d02040;"
        " color: #ffffff; font-weight: bold; }"
        "QPushButton#recButton:hover { background-color: #c81030; }"
        "QSpinBox { background-color: #181820; border: 1px solid #3a1d22;"
        " border-radius: 3px; padding: 2px 4px; }"
        "QLabel { color: #c8c8d0; }"));
}

} // namespace planetcap::ui
