#include "main_window.hpp"
#include "theme_manager.hpp"

#include "planetcap/camera/mock_camera.hpp"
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

    planetcap::camera::MockCamera camera(640, 480);
    camera.open();
    camera.start_capture();

    const planetcap::camera::Roi roi = camera.get_roi();
    // 3 bytes por píxel: el asistente ADC puede pedir a la MockCamera frames
    // RGB24 en caliente, así que ring y preview se dimensionan para el peor caso.
    const std::size_t frame_bytes =
        static_cast<std::size_t>(roi.width) * roi.height * 3U;

    planetcap::core::FrameRingBuffer ring(64, frame_bytes);
    planetcap::core::NullWriter null_writer;
    planetcap::core::SerWriter ser_writer;
    planetcap::core::PreviewBuffer preview(frame_bytes);
    planetcap::core::CaptureEngine engine(camera, ring, null_writer, 100, 200, &preview);

    planetcap::ui::MainWindow window(camera, ring, ser_writer, null_writer, preview, engine,
                                     theme_manager);
    window.show();

    if (!engine.start()) {
        return 1;
    }

    QObject::connect(&app, &QCoreApplication::aboutToQuit, [&] {
        engine.stop();
        camera.stop_capture();
        ser_writer.close();
    });

    if (smoke) {
        QTimer::singleShot(500, &app, &QCoreApplication::quit);
    }

    return app.exec();
}
