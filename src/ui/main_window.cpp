#include "main_window.hpp"

#include "histogram_widget.hpp"
#include "preview_widget.hpp"

#include <QDateTime>
#include <QDir>
#include <QKeySequence>
#include <QLabel>
#include <QPushButton>
#include <QShortcut>
#include <QSplitter>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWidget>

#include <cstdint>
#include <utility>

namespace planetcap::ui {

MainWindow::MainWindow(camera::ICamera& camera,
                       core::FrameRingBuffer& ring,
                       core::SerWriter& ser,
                       core::NullWriter& null_writer,
                       core::PreviewBuffer& preview,
                       core::CaptureEngine& engine,
                       ThemeManager& theme,
                       QWidget* parent)
    : QMainWindow(parent),
      camera_(camera),
      ring_(ring),
      ser_(ser),
      null_writer_(null_writer),
      preview_(preview),
      engine_(engine),
      theme_(theme) {
    setWindowTitle(QStringLiteral("PlanetCap — Preview"));
    resize(1100, 720);

    preview_widget_ = new PreviewWidget(this);
    histogram_widget_ = new HistogramWidget(this);
    control_panel_ = new ControlPanel(camera_, this);

    fps_label_ = new QLabel(QStringLiteral("Captura: — FPS   Render: — FPS"), this);
    ring_label_ = new QLabel(QStringLiteral("Ring: —"), this);
    drop_label_ = new QLabel(QStringLiteral("Dropped: 0   Errores grab/write: 0/0"), this);
    rec_label_ = new QLabel(QStringLiteral("Estado: preview (sin grabar)"), this);

    auto* right = new QWidget(this);
    auto* right_layout = new QVBoxLayout(right);
    right_layout->addWidget(control_panel_);
    right_layout->addWidget(new QLabel(QStringLiteral("Histograma (Mono8)"), right));
    right_layout->addWidget(histogram_widget_, 1);
    right_layout->addWidget(fps_label_);
    right_layout->addWidget(ring_label_);
    right_layout->addWidget(drop_label_);
    right_layout->addWidget(rec_label_);

    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->addWidget(preview_widget_);
    splitter->addWidget(right);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({780, 320});
    setCentralWidget(splitter);

    // Barra superior con el conmutador de tema (Oscuro <-> Rojo nocturno).
    auto* toolbar = addToolBar(QStringLiteral("Principal"));
    toolbar->setMovable(false);
    theme_button_ = new QPushButton(QStringLiteral("Rojo nocturno"), toolbar);
    theme_button_->setCheckable(true);
    theme_button_->setAccessibleName(QStringLiteral("Conmutador de tema"));
    theme_button_->setAccessibleDescription(
        QStringLiteral("Alterna entre el tema oscuro y el rojo nocturno"));
    theme_button_->setToolTip(QStringLiteral("Alternar tema oscuro / rojo nocturno (tecla T)"));
    toolbar->addWidget(theme_button_);
    connect(theme_button_, &QPushButton::clicked, this, [this] { theme_.toggle(); });

    theme_.setOnThemeChanged([this](Theme t) { updateTheme(t); });
    updateTheme(theme_.current());

    controller_ = new PreviewController(
        preview_, ring_, engine_, *preview_widget_, *histogram_widget_,
        [this](const PreviewController::Stats& stats) { onStats(stats); });

    control_panel_->setOnRecord([this] { startRecording(); });
    control_panel_->setOnStop([this] { stopRecording(); });
    control_panel_->setOnSnapshot([this] { takeSnapshot(); });

    // Atajos de teclado: Espacio/R -> Rec/Stop, S -> Snapshot, T -> tema.
    auto* rec_space_shortcut = new QShortcut(QKeySequence(Qt::Key_Space), this);
    connect(rec_space_shortcut, &QShortcut::activated, this, [this] { toggleRecording(); });
    auto* rec_r_shortcut = new QShortcut(QKeySequence(Qt::Key_R), this);
    connect(rec_r_shortcut, &QShortcut::activated, this, [this] { toggleRecording(); });
    auto* snapshot_shortcut = new QShortcut(QKeySequence(Qt::Key_S), this);
    connect(snapshot_shortcut, &QShortcut::activated, this, [this] { takeSnapshot(); });
    auto* theme_shortcut = new QShortcut(QKeySequence(Qt::Key_T), this);
    connect(theme_shortcut, &QShortcut::activated, this, [this] { theme_.toggle(); });

    controller_->start();
}

void MainWindow::startRecording() {
    if (recording_) {
        return;
    }

    engine_.stop();

    const camera::Roi roi = camera_.get_roi();
    const QString path = QDir::current().filePath(
        QStringLiteral("planetcap_%1.ser")
            .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"))));

    if (!ser_.open(path.toStdString(), roi.width, roi.height, 8, core::SerColorId::Mono)) {
        rec_label_->setText(QStringLiteral("Error: no se pudo abrir %1").arg(path));
        (void)engine_.start();
        return;
    }

    engine_.set_writer(&ser_);
    if (!engine_.start()) {
        engine_.set_writer(&null_writer_);
        ser_.close();
        rec_label_->setText(QStringLiteral("Error: no se pudo reiniciar la captura"));
        (void)engine_.start();
        return;
    }

    recording_ = true;
    recording_path_ = path;
    control_panel_->setRecording(true);
    rec_label_->setText(QStringLiteral("Grabando: %1").arg(path));
}

void MainWindow::stopRecording() {
    if (!recording_) {
        return;
    }

    engine_.stop();
    engine_.set_writer(&null_writer_);
    ser_.close();
    (void)engine_.start();

    recording_ = false;
    control_panel_->setRecording(false);
    rec_label_->setText(QStringLiteral("Guardado: %1").arg(recording_path_));
}

void MainWindow::toggleRecording() {
    if (recording_) {
        stopRecording();
    } else {
        startRecording();
    }
}

void MainWindow::takeSnapshot() {
    const QString path = controller_->snapshot();
    if (!path.isEmpty()) {
        rec_label_->setText(QStringLiteral("Snapshot: %1").arg(path));
    }
}

void MainWindow::updateTheme(Theme theme) {
    const bool night = (theme == Theme::NightRed);
    if (theme_button_ != nullptr) {
        theme_button_->setChecked(night);
    }
    histogram_widget_->setTheme(theme);
    preview_widget_->setTheme(theme);
}

void MainWindow::onStats(const PreviewController::Stats& stats) {
    fps_label_->setText(QStringLiteral("Captura: %1 FPS   Render: %2 FPS")
                            .arg(stats.capture_fps, 0, 'f', 1)
                            .arg(stats.render_fps, 0, 'f', 1));
    ring_label_->setText(QStringLiteral("Ring: %1 % (%2/%3)")
                             .arg(stats.ring_usage_percent, 0, 'f', 1)
                             .arg(static_cast<qulonglong>(stats.ring_size))
                             .arg(static_cast<qulonglong>(stats.ring_capacity)));
    drop_label_->setText(QStringLiteral("Dropped: %1   Errores grab/write: %2/%3")
                             .arg(static_cast<qulonglong>(stats.dropped))
                             .arg(static_cast<qulonglong>(stats.grab_errors))
                             .arg(static_cast<qulonglong>(stats.write_errors)));
}

} // namespace planetcap::ui
