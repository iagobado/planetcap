// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "theme_manager.hpp"

#include <QColor>
#include <QMouseEvent>
#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLShaderProgram>
#include <QOpenGLWidget>

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

namespace planetcap::ui {

// Widget de preview acelerado por GPU (OpenGL 3.3 Core).
//
// Flujo de datos: PreviewController (hilo GUI) llama a uploadFrame() con el
// último frame Mono8; el widget copia el payload a un buffer interno
// (propiedad del widget) y programa un repintado. En paintGL() sube la textura
// (GL_RED/GL_R8) y dibuja un quad (triangle strip de 4 vértices generado con
// gl_VertexID) cuya geometría y UV respetan el aspect ratio (letterbox) y el
// modo de zoom activo.
//
// Interacción (hilo GUI, sin Q_OBJECT/moc; callbacks std::function):
// - Zoom: Fit (letterbox), 100% (1 px lógico por píxel de frame) y 200%.
// - Retícula: cruceta central opcional, coloreada según el tema.
// - ROI: arrastrar con el botón izquierdo sobre el frame define un rectángulo;
//   al soltar se emite onRoiSelected(x, y, w, h) en coordenadas del frame
//   mostrado (locales al frame, teniendo en cuenta zoom y letterbox). Los
//   arrastres menores de 16 px se ignoran.
//
// Precondiciones:
// - Contexto OpenGL 3.3 Core (lo fija main.cpp con QSurfaceFormat).
// - uploadFrame()/clearFrame() y los setters deben llamarse desde el hilo GUI
//   (el del contexto GL); no es thread-safe frente a paintGL().
//
// Limitación MVP: solo Mono8 (bytes_per_pixel == 1).
class PreviewWidget final : public QOpenGLWidget, protected QOpenGLFunctions_3_3_Core {
public:
    // Modo de zoom del preview.
    enum class ZoomMode { Fit, Percent100, Percent200 };

    explicit PreviewWidget(QWidget* parent = nullptr);
    ~PreviewWidget() override;

    // Copia un frame Mono8 al buffer interno y programa un repintado.
    void uploadFrame(uint32_t width, uint32_t height, std::span<const uint8_t> mono8);

    // Descarta el frame actual (se mostrará el fondo).
    void clearFrame();

    // Adapta el color de fondo, el tinte del frame y los colores de los
    // overlays (cruceta/ROI) al tema activo. En NightRed aplica un multiplicador
    // rojo al shader y pinta los overlays en rojo oscuro (sin blancos ni azules).
    void setTheme(Theme theme);

    // Fija el modo de zoom (Fit = letterbox; 100%/200% = escala fija centrada).
    void setZoomMode(ZoomMode mode);
    [[nodiscard]] ZoomMode zoomMode() const noexcept { return zoom_; }

    // Muestra u oculta la cruceta central discreta.
    void setReticleVisible(bool visible);
    [[nodiscard]] bool reticleVisible() const noexcept { return reticle_visible_; }

    // Registra el callback que se invoca al soltar un arrastre de ROI. Las
    // coordenadas son píxeles del frame mostrado (locales al frame).
    void setOnRoiSelected(std::function<void(int, int, int, int)> cb) {
        on_roi_selected_ = std::move(cb);
    }

protected:
    void initializeGL() override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    // Transformación de vista (en píxeles lógicos del widget): rectángulo
    // destino donde se dibuja el frame y sub-rectángulo UV de origen.
    struct ViewTransform {
        double draw_x{0.0};
        double draw_y{0.0};
        double draw_w{0.0};
        double draw_h{0.0};
        double src_x0{0.0};
        double src_y0{0.0};
        double src_x1{1.0};
        double src_y1{1.0};
    };

    // Calcula el rectángulo destino y el sub-rectángulo UV para un viewport
    // lógico de tamaño vw x vh, aplicando letterbox y el modo de zoom activo.
    [[nodiscard]] ViewTransform computeView(double vw, double vh) const;

    // Convierte una coordenada (x, y) en píxeles lógicos del widget a píxeles
    // del frame mostrado (clampada a [0, frame_w] x [0, frame_h]).
    [[nodiscard]] bool mapToFrame(double x, double y, int& out_x, int& out_y) const;

    std::unique_ptr<QOpenGLShaderProgram> program_;
    GLuint texture_{0};
    GLuint vao_{0};
    bool gl_ready_{false};

    uint32_t frame_width_{0};
    uint32_t frame_height_{0};
    uint32_t tex_width_{0};
    uint32_t tex_height_{0};
    bool has_frame_{false};
    bool texture_dirty_{false};
    std::vector<uint8_t> pixels_;

    // Color de fondo (glClearColor) y multiplicador de color del frame (u_tint).
    float clear_r_{0.02F};
    float clear_g_{0.02F};
    float clear_b_{0.03F};
    float tint_r_{1.0F};
    float tint_g_{1.0F};
    float tint_b_{1.0F};

    ZoomMode zoom_{ZoomMode::Fit};
    bool reticle_visible_{false};
    Theme theme_{Theme::Dark};
    QColor reticle_color_{200, 200, 210};
    QColor roi_color_{208, 32, 64};

    bool dragging_{false};
    double drag_start_x_{0.0};
    double drag_start_y_{0.0};
    double drag_cur_x_{0.0};
    double drag_cur_y_{0.0};
    std::function<void(int, int, int, int)> on_roi_selected_;
};

} // namespace planetcap::ui
