#include "main_window.hpp"
#include "theme.hpp"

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
    planetcap::ui::apply_dark_theme(app);

    bool smoke = false;
    for (int i = 1; i < argc; ++i) {
        if (QString::fromLocal8Bit(argv[i]) == QStringLiteral("--smoke")) {
            smoke = true;
        }
    }

    planetcap::camera::MockCamera camera(640, 480);
    camera.open();
    camera.start_capture();

    const planetcap::camera::Roi roi = camera.get_roi();
    const std::size_t frame_bytes = static_cast<std::size_t>(roi.width) * roi.height;

    planetcap::core::FrameRingBuffer ring(64, frame_bytes);
    planetcap::core::NullWriter null_writer;
    planetcap::core::SerWriter ser_writer;
    planetcap::core::PreviewBuffer preview(frame_bytes);
    planetcap::core::CaptureEngine engine(camera, ring, null_writer, 100, 200, &preview);

    planetcap::ui::MainWindow window(camera, ring, ser_writer, null_writer, preview, engine);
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
