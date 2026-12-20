#pragma once

#include "theme_manager.hpp"

#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLShaderProgram>
#include <QOpenGLWidget>

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace planetcap::ui {

// Widget de preview acelerado por GPU (OpenGL 3.3 Core).
//
// Flujo de datos: PreviewController (hilo GUI) llama a uploadFrame() con el
// último frame Mono8; el widget copia el payload a un buffer interno
// (propiedad del widget) y programa un repintado. En paintGL() sube la textura
// (GL_RED/GL_R8) y dibuja un triángulo a pantalla completa generado con
// gl_VertexID (sin VBO). El sampling se hace en el fragment shader y se
// muestra en escala de grises.
//
// Precondiciones:
// - Contexto OpenGL 3.3 Core (lo fija main.cpp con QSurfaceFormat).
// - uploadFrame()/clearFrame() deben llamarse desde el hilo GUI (el del
//   contexto GL); no es thread-safe frente a paintGL().
//
// Limitación MVP: solo Mono8 (bytes_per_pixel == 1).
class PreviewWidget final : public QOpenGLWidget, protected QOpenGLFunctions_3_3_Core {
public:
    explicit PreviewWidget(QWidget* parent = nullptr);
    ~PreviewWidget() override;

    // Copia un frame Mono8 al buffer interno y programa un repintado.
    void uploadFrame(uint32_t width, uint32_t height, std::span<const uint8_t> mono8);

    // Descarta el frame actual (se mostrará el fondo).
    void clearFrame();

    // Adapta el color de fondo y el tinte del frame al tema activo.
    // En NightRed aplica un multiplicador rojo al shader para que un planeta
    // brillante no deslumbre durante la observación nocturna.
    void setTheme(Theme theme);

protected:
    void initializeGL() override;
    void paintGL() override;

private:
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
};

} // namespace planetcap::ui
