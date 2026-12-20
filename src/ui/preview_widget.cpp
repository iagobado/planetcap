#include "preview_widget.hpp"

#include <algorithm>
#include <cmath>

namespace planetcap::ui {

namespace {

constexpr const char* kVertexShader = R"(#version 330 core
out vec2 v_uv;
void main() {
    // Triángulo a pantalla completa generado sin VBO a partir de gl_VertexID.
    vec2 pos = vec2((gl_VertexID == 1) ? 3.0 : -1.0,
                    (gl_VertexID == 2) ? 3.0 : -1.0);
    v_uv = pos * 0.5 + 0.5;
    v_uv.y = 1.0 - v_uv.y; // La fila 0 del frame es la parte superior de la imagen.
    gl_Position = vec4(pos, 0.0, 1.0);
}
)";

constexpr const char* kFragmentShader = R"(#version 330 core
in vec2 v_uv;
out vec4 fragColor;
uniform sampler2D u_tex;
uniform vec3 u_tint;
void main() {
    float v = texture(u_tex, v_uv).r;
    fragColor = vec4(v * u_tint, 1.0);
}
)";

} // namespace

PreviewWidget::PreviewWidget(QWidget* parent) : QOpenGLWidget(parent) {}

PreviewWidget::~PreviewWidget() {
    if (!gl_ready_) {
        return;
    }
    makeCurrent();
    if (texture_ != 0) {
        glDeleteTextures(1, &texture_);
        texture_ = 0;
    }
    if (vao_ != 0) {
        glDeleteVertexArrays(1, &vao_);
        vao_ = 0;
    }
    program_.reset();
    doneCurrent();
}

void PreviewWidget::uploadFrame(uint32_t width, uint32_t height,
                                std::span<const uint8_t> mono8) {
    if (width == 0 || height == 0) {
        return;
    }
    const std::size_t needed = static_cast<std::size_t>(width) * height;
    if (mono8.size() < needed) {
        return;
    }
    pixels_.resize(needed);
    std::copy_n(mono8.data(), needed, pixels_.data());
    frame_width_ = width;
    frame_height_ = height;
    has_frame_ = true;
    texture_dirty_ = true;
    update();
}

void PreviewWidget::clearFrame() {
    has_frame_ = false;
    update();
}

void PreviewWidget::setTheme(Theme theme) {
    if (theme == Theme::NightRed) {
        // Fondo casi negro con matiz rojo y tinte rojo sobre el frame
        // (un píxel blanco se renderiza como ~#C03030, sin deslumbrar).
        clear_r_ = 0.02F;
        clear_g_ = 0.0F;
        clear_b_ = 0.0F;
        tint_r_ = 0.75F;
        tint_g_ = 0.19F;
        tint_b_ = 0.19F;
    } else {
        clear_r_ = 0.02F;
        clear_g_ = 0.02F;
        clear_b_ = 0.03F;
        tint_r_ = 1.0F;
        tint_g_ = 1.0F;
        tint_b_ = 1.0F;
    }
    update();
}

void PreviewWidget::initializeGL() {
    if (!initializeOpenGLFunctions()) {
        gl_ready_ = false;
        return;
    }

    glGenVertexArrays(1, &vao_);

    program_ = std::make_unique<QOpenGLShaderProgram>();
    const bool ok =
        program_->addShaderFromSourceCode(QOpenGLShader::Vertex, kVertexShader) &&
        program_->addShaderFromSourceCode(QOpenGLShader::Fragment, kFragmentShader) &&
        program_->link();
    if (!ok) {
        program_.reset();
        gl_ready_ = false;
        return;
    }

    gl_ready_ = true;
}

void PreviewWidget::paintGL() {
    if (!gl_ready_ || !program_) {
        return;
    }

    const int fb_w = std::max(1, static_cast<int>(std::lround(width() * devicePixelRatioF())));
    const int fb_h = std::max(1, static_cast<int>(std::lround(height() * devicePixelRatioF())));
    glViewport(0, 0, fb_w, fb_h);
    glClearColor(clear_r_, clear_g_, clear_b_, 1.0F);
    glClear(GL_COLOR_BUFFER_BIT);

    if (!has_frame_ || frame_width_ == 0 || frame_height_ == 0) {
        return;
    }

    if (texture_ == 0) {
        glGenTextures(1, &texture_);
        glBindTexture(GL_TEXTURE_2D, texture_);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        tex_width_ = 0;
        tex_height_ = 0;
    }

    glBindTexture(GL_TEXTURE_2D, texture_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    if (tex_width_ != frame_width_ || tex_height_ != frame_height_) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, static_cast<GLsizei>(frame_width_),
                     static_cast<GLsizei>(frame_height_), 0, GL_RED, GL_UNSIGNED_BYTE,
                     pixels_.data());
        tex_width_ = frame_width_;
        tex_height_ = frame_height_;
        texture_dirty_ = false;
    } else if (texture_dirty_) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, static_cast<GLsizei>(frame_width_),
                        static_cast<GLsizei>(frame_height_), GL_RED, GL_UNSIGNED_BYTE,
                        pixels_.data());
        texture_dirty_ = false;
    }

    program_->bind();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture_);
    program_->setUniformValue("u_tex", 0);
    program_->setUniformValue("u_tint", tint_r_, tint_g_, tint_b_);
    glBindVertexArray(vao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    program_->release();
}

} // namespace planetcap::ui
