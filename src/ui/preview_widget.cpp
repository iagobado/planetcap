// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "preview_widget.hpp"

#include <QPainter>
#include <QPen>
#include <QPointF>
#include <QRectF>

#include <algorithm>
#include <cmath>

namespace planetcap::ui {

namespace {

constexpr const char* kVertexShader = R"(#version 330 core
// Quad (triangle strip of 4 vertices) generated without VBO from gl_VertexID.
// u_rect: (x0, y_top, x1, y_bottom) in NDC; u_uv: (u0, v_top, u1, v_bottom) in
// texture coordinates, where v=0 is row 0 of the frame (top).
uniform vec4 u_rect;
uniform vec4 u_uv;
out vec2 v_uv;
void main() {
    vec2 p;
    vec2 uv;
    int id = gl_VertexID;
    if (id == 0) {
        p = vec2(u_rect.x, u_rect.y);
        uv = vec2(u_uv.x, u_uv.y);
    } else if (id == 1) {
        p = vec2(u_rect.z, u_rect.y);
        uv = vec2(u_uv.z, u_uv.y);
    } else if (id == 2) {
        p = vec2(u_rect.x, u_rect.w);
        uv = vec2(u_uv.x, u_uv.w);
    } else {
        p = vec2(u_rect.z, u_rect.w);
        uv = vec2(u_uv.z, u_uv.w);
    }
    v_uv = uv;
    gl_Position = vec4(p, 0.0, 1.0);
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

// Arrastres de ROI más pequeños que este umbral (px lógicos) se ignoran para
// evitar cambios accidentales de ROI por un clic.
constexpr double kMinDragPixels = 16.0;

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

void PreviewWidget::setZoomMode(ZoomMode mode) {
    if (zoom_ == mode) {
        return;
    }
    zoom_ = mode;
    update();
}

void PreviewWidget::setReticleVisible(bool visible) {
    if (reticle_visible_ == visible) {
        return;
    }
    reticle_visible_ = visible;
    update();
}

void PreviewWidget::setTheme(Theme theme) {
    theme_ = theme;
    if (theme == Theme::NightRed) {
        // Fondo casi negro con matiz rojo y tinte rojo sobre el frame
        // (un píxel blanco se renderiza como ~#C03030, sin deslumbrar).
        clear_r_ = 0.02F;
        clear_g_ = 0.0F;
        clear_b_ = 0.0F;
        tint_r_ = 0.75F;
        tint_g_ = 0.19F;
        tint_b_ = 0.19F;
        // Cruceta y recuadro de ROI en rojo oscuro (sin blancos ni azules).
        reticle_color_ = QColor(122, 22, 22);
        roi_color_ = QColor(192, 48, 48);
    } else {
        clear_r_ = 0.02F;
        clear_g_ = 0.02F;
        clear_b_ = 0.03F;
        tint_r_ = 1.0F;
        tint_g_ = 1.0F;
        tint_b_ = 1.0F;
        reticle_color_ = QColor(200, 200, 210);
        roi_color_ = QColor(208, 32, 64);
    }
    update();
}

PreviewWidget::ViewTransform PreviewWidget::computeView(double vw, double vh) const {
    ViewTransform t{};
    if (frame_width_ == 0 || frame_height_ == 0 || vw <= 0.0 || vh <= 0.0) {
        return t;
    }
    const double fw = static_cast<double>(frame_width_);
    const double fh = static_cast<double>(frame_height_);
    double scale = 1.0;
    if (zoom_ == ZoomMode::Fit) {
        scale = std::min(vw / fw, vh / fh);
    } else if (zoom_ == ZoomMode::Percent200) {
        scale = 2.0;
    } else {
        scale = 1.0; // Percent100
    }

    double draw_w = fw * scale;
    double draw_h = fh * scale;
    double src_x0 = 0.0;
    double src_y0 = 0.0;
    double src_x1 = 1.0;
    double src_y1 = 1.0;

    // Si el frame escalado no cabe en el eje, se recorta simétricamente por el
    // centro (el overlay de ROI se mapea contra este mismo sub-rectángulo UV).
    if (draw_w > vw) {
        const double vis = vw / scale;
        src_x0 = (fw - vis) / 2.0 / fw;
        src_x1 = 1.0 - src_x0;
        draw_w = vw;
    }
    if (draw_h > vh) {
        const double vis = vh / scale;
        src_y0 = (fh - vis) / 2.0 / fh;
        src_y1 = 1.0 - src_y0;
        draw_h = vh;
    }

    t.draw_w = draw_w;
    t.draw_h = draw_h;
    t.draw_x = (vw - draw_w) / 2.0;
    t.draw_y = (vh - draw_h) / 2.0;
    t.src_x0 = src_x0;
    t.src_y0 = src_y0;
    t.src_x1 = src_x1;
    t.src_y1 = src_y1;
    return t;
}

bool PreviewWidget::mapToFrame(double x, double y, int& out_x, int& out_y) const {
    if (frame_width_ == 0 || frame_height_ == 0) {
        return false;
    }
    const ViewTransform t =
        computeView(static_cast<double>(width()), static_cast<double>(height()));
    if (t.draw_w <= 0.0 || t.draw_h <= 0.0) {
        return false;
    }
    const double u = std::clamp((x - t.draw_x) / t.draw_w, 0.0, 1.0);
    const double v = std::clamp((y - t.draw_y) / t.draw_h, 0.0, 1.0);
    const double fx =
        (t.src_x0 + u * (t.src_x1 - t.src_x0)) * static_cast<double>(frame_width_);
    const double fy =
        (t.src_y0 + v * (t.src_y1 - t.src_y0)) * static_cast<double>(frame_height_);
    out_x = std::clamp(static_cast<int>(std::lround(fx)), 0, static_cast<int>(frame_width_));
    out_y = std::clamp(static_cast<int>(std::lround(fy)), 0, static_cast<int>(frame_height_));
    return true;
}

void PreviewWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && has_frame_ && frame_width_ != 0 &&
        frame_height_ != 0) {
        const QPointF pos = event->localPos();
        drag_start_x_ = pos.x();
        drag_start_y_ = pos.y();
        drag_cur_x_ = drag_start_x_;
        drag_cur_y_ = drag_start_y_;
        dragging_ = true;
        update();
        event->accept();
        return;
    }
    QOpenGLWidget::mousePressEvent(event);
}

void PreviewWidget::mouseMoveEvent(QMouseEvent* event) {
    if (dragging_) {
        const QPointF pos = event->localPos();
        drag_cur_x_ = pos.x();
        drag_cur_y_ = pos.y();
        update();
        event->accept();
        return;
    }
    QOpenGLWidget::mouseMoveEvent(event);
}

void PreviewWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (dragging_ && event->button() == Qt::LeftButton) {
        const QPointF pos = event->localPos();
        drag_cur_x_ = pos.x();
        drag_cur_y_ = pos.y();
        dragging_ = false;
        update();

        const double drag_w = std::abs(drag_cur_x_ - drag_start_x_);
        const double drag_h = std::abs(drag_cur_y_ - drag_start_y_);
        if (drag_w >= kMinDragPixels && drag_h >= kMinDragPixels) {
            int x0 = 0;
            int y0 = 0;
            int x1 = 0;
            int y1 = 0;
            if (mapToFrame(drag_start_x_, drag_start_y_, x0, y0) &&
                mapToFrame(drag_cur_x_, drag_cur_y_, x1, y1)) {
                const int rx = std::min(x0, x1);
                const int ry = std::min(y0, y1);
                const int rw = std::abs(x1 - x0);
                const int rh = std::abs(y1 - y0);
                if (rw >= 1 && rh >= 1 && on_roi_selected_) {
                    on_roi_selected_(rx, ry, rw, rh);
                }
            }
        }
        event->accept();
        return;
    }
    QOpenGLWidget::mouseReleaseEvent(event);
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

    const double vw = static_cast<double>(width());
    const double vh = static_cast<double>(height());
    if (!has_frame_ || frame_width_ == 0 || frame_height_ == 0 || vw <= 0.0 || vh <= 0.0) {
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

    const ViewTransform t = computeView(vw, vh);
    const GLfloat ndc_x0 = static_cast<GLfloat>(2.0 * t.draw_x / vw - 1.0);
    const GLfloat ndc_x1 = static_cast<GLfloat>(2.0 * (t.draw_x + t.draw_w) / vw - 1.0);
    const GLfloat ndc_yt = static_cast<GLfloat>(1.0 - 2.0 * t.draw_y / vh);
    const GLfloat ndc_yb = static_cast<GLfloat>(1.0 - 2.0 * (t.draw_y + t.draw_h) / vh);

    program_->bind();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture_);
    program_->setUniformValue("u_tex", 0);
    program_->setUniformValue("u_tint", tint_r_, tint_g_, tint_b_);
    program_->setUniformValue("u_rect", ndc_x0, ndc_yt, ndc_x1, ndc_yb);
    program_->setUniformValue("u_uv", static_cast<GLfloat>(t.src_x0),
                              static_cast<GLfloat>(t.src_y0), static_cast<GLfloat>(t.src_x1),
                              static_cast<GLfloat>(t.src_y1));
    glBindVertexArray(vao_);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindVertexArray(0);
    program_->release();

    // Overlay 2D (cruceta + recuadro de ROI en curso) con QPainter, en
    // coordenadas lógicas del widget para coincidir con el viewport del quad.
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, false);
    if (reticle_visible_) {
        const double cx = t.draw_x + t.draw_w / 2.0;
        const double cy = t.draw_y + t.draw_h / 2.0;
        constexpr double kArm = 14.0;
        painter.setPen(QPen(reticle_color_, 1.0));
        painter.drawLine(QPointF(cx - kArm, cy), QPointF(cx + kArm, cy));
        painter.drawLine(QPointF(cx, cy - kArm), QPointF(cx, cy + kArm));
    }
    if (dragging_) {
        const QRectF r = QRectF(QPointF(drag_start_x_, drag_start_y_),
                                QPointF(drag_cur_x_, drag_cur_y_))
                             .normalized();
        painter.setPen(QPen(roi_color_, 1.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(r);
    }
    painter.end();
}

} // namespace planetcap::ui
