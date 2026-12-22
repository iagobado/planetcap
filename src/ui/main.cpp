// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "main_window.hpp"
#include "camera_manager.hpp"
#include "theme_manager.hpp"

#include "planetcap/core/capture_engine.hpp"
#include "planetcap/core/null_writer.hpp"
#include "planetcap/core/preview_buffer.hpp"
#include "planetcap/core/ring_buffer.hpp"
#include "planetcap/core/ser_writer.hpp"

#include <QApplication>
#include <QSurfaceFormat>
#include <QTimer>

#include <cstddef>
#include <cstdint>

int main(int argc, char** argv) {
    // Contexto OpenGL 3.3 Core para el preview (shaders #version 330 core).
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setVersion(3, 3);
    format.setSwapBehavior(QSurfaceFormat::DoubleBuffer);
    QSurfaceFormat::setDefaultFormat(format);

    QApplication app(argc, argv);
    // Identidad de la app para QStandardPaths (perfiles INDI en AppConfigLocation).
    QCoreApplication::setOrganizationName(QStringLiteral("PlanetCap"));
    QCoreApplication::setApplicationName(QStringLiteral("PlanetCap"));

    bool smoke = false;
    planetcap::ui::Theme initial_theme = planetcap::ui::Theme::Dark;
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == QStringLiteral("--smoke")) {
            smoke = true;
        } else if (arg == QStringLiteral("--theme") && i + 1 < argc) {
            if (QString::fromLocal8Bit(argv[++i]) == QStringLiteral("nightred")) {
                initial_theme = planetcap::ui::Theme::NightRed;
            }
        }
    }

    planetcap::ui::ThemeManager theme_manager(app);
    theme_manager.apply(initial_theme);

    // Crea la MockCamera (índice 0, ya abierta y capturando) y enumera las ZWO
    // ASI conectadas si el binario se compiló con PLANETCAP_HAS_ZWO_ASI.
    planetcap::ui::CameraManager cameras;
    // Peor caso entre todas las cámaras detectadas (3 bytes por píxel): permite
    // RGB24 en la MockCamera y el ROI máximo de una ASI (p. ej. 1936×1096×3).
    const std::size_t frame_bytes = cameras.max_frame_bytes();

    planetcap::core::FrameRingBuffer ring(64, frame_bytes);
    planetcap::core::NullWriter null_writer;
    planetcap::core::SerWriter ser_writer;
    planetcap::core::PreviewBuffer preview(frame_bytes);
    planetcap::core::CaptureEngine engine(*cameras.current(), ring, null_writer, 100, 200,
                                          &preview);

    planetcap::ui::MainWindow window(cameras, ring, ser_writer, null_writer, preview, engine,
                                     theme_manager);
    window.show();

    if (!engine.start()) {
        return 1;
    }

    QObject::connect(&app, &QCoreApplication::aboutToQuit, [&] {
        engine.stop();
        cameras.close_current();
        ser_writer.close();
    });

    if (smoke) {
        QTimer::singleShot(500, &app, &QCoreApplication::quit);
    }

    return app.exec();
}
