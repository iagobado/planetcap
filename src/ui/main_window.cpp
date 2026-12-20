#include "main_window.hpp"

#include "grab_panel.hpp"
#include "histogram_widget.hpp"
#include "preview_widget.hpp"

#include "planetcap/core/capture_paths.hpp"
#include "planetcap/core/sequence.hpp"
#include "planetcap/core/sequence_runner.hpp"

#include <QCloseEvent>
#include <QKeySequence>
#include <QLabel>
#include <QPushButton>
#include <QShortcut>
#include <QSplitter>
#include <QStatusBar>
#include <QTabWidget>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWidget>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <stop_token>
#include <string>
#include <system_error>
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
    right_layout->addWidget(histogram_widget_);

    grab_panel_ = new GrabPanel(right);
    auto* tabs = new QTabWidget(right);
    tabs->setDocumentMode(true);
    tabs->addTab(grab_panel_, QStringLiteral("Grab"));
    tabs->setAccessibleName(QStringLiteral("Herramientas"));
    right_layout->addWidget(tabs, 1);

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

    // Barra de estado persistente con el progreso de la cola/secuencia.
    queue_label_ = new QLabel(QStringLiteral("Cola: —"), this);
    statusBar()->addWidget(queue_label_);

    // Sondeo periódico del SequenceRunner mientras corre una secuencia.
    sequence_poll_timer_.setInterval(200);
    connect(&sequence_poll_timer_, &QTimer::timeout, this, [this] { onSequencePoll(); });

    controller_->start();
}

MainWindow::~MainWindow() {
    if (sequence_thread_.joinable()) {
        sequence_thread_.request_stop();
        sequence_thread_.join();
    }
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (sequence_thread_.joinable()) {
        sequence_thread_.request_stop();
        sequence_thread_.join();
    }
    QMainWindow::closeEvent(event);
}

void MainWindow::startRecording() {
    if (active_capture_ != ActiveCapture::None) {
        return;
    }
    if (grab_panel_->mode() == GrabPanel::GrabMode::Libre) {
        startLibreRecording();
    } else {
        startSequence();
    }
}

void MainWindow::stopRecording() {
    if (active_capture_ == ActiveCapture::None) {
        return;
    }
    if (active_capture_ == ActiveCapture::Sequence) {
        stopSequence();
    } else {
        stopLibreRecording();
    }
}

void MainWindow::toggleRecording() {
    if (active_capture_ == ActiveCapture::None) {
        startRecording();
    } else {
        stopRecording();
    }
}

void MainWindow::startLibreRecording() {
    if (grab_panel_->target().isEmpty()) {
        statusBar()->showMessage(QStringLiteral("Indica el nombre del planeta/objetivo"), 4000);
        return;
    }

    engine_.stop();

    const camera::Roi roi = camera_.get_roi();
    const auto now = std::chrono::system_clock::now();
    const std::string base = grab_panel_->baseDir().toStdString();
    const std::string target = grab_panel_->target().toStdString();

    const std::string dir = core::build_output_dir(base, target, now);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        rec_label_->setText(QStringLiteral("Error: no se pudo crear %1")
                                .arg(QString::fromStdString(dir)));
        (void)engine_.start();
        return;
    }

    const std::string path = core::build_output_path(base, target, 0, now);
    if (!ser_.open(path, roi.width, roi.height, 8, core::SerColorId::Mono)) {
        rec_label_->setText(QStringLiteral("Error: no se pudo abrir %1")
                                .arg(QString::fromStdString(path)));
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

    active_capture_ = ActiveCapture::Libre;
    recording_path_ = QString::fromStdString(path);
    grab_panel_->setBusy(true);
    control_panel_->setRecording(true);
    rec_label_->setText(QStringLiteral("Grabando: %1").arg(recording_path_));
    statusBar()->showMessage(QStringLiteral("Grabación libre iniciada"), 3000);
}

void MainWindow::stopLibreRecording() {
    engine_.stop();
    engine_.set_writer(&null_writer_);
    ser_.close();
    (void)engine_.start();

    active_capture_ = ActiveCapture::None;
    grab_panel_->setBusy(false);
    control_panel_->setRecording(false);
    rec_label_->setText(QStringLiteral("Guardado: %1").arg(recording_path_));
    statusBar()->showMessage(QStringLiteral("Grabación guardada"), 3000);
}

core::CaptureSequence MainWindow::buildSequence() const {
    core::CaptureSequence seq;

    const bool is_sequence = (grab_panel_->mode() == GrabPanel::GrabMode::Sequence);
    const int count = is_sequence ? grab_panel_->videoCount() : 1;
    const camera::Roi roi = camera_.get_roi();
    const uint32_t exposure_us = camera_.get_exposure_us();
    const int32_t gain = camera_.get_gain();
    const camera::PixelFormat format = camera_.get_pixel_format();
    const bool frames = grab_panel_->limitIsFrames();
    const int value = grab_panel_->limitValue();
    const std::string target = grab_panel_->target().toStdString();

    for (int i = 0; i < count; ++i) {
        core::CaptureStep step;
        step.target = target;
        step.roi = roi;
        step.exposure_us = exposure_us;
        step.gain = gain;
        step.pixel_format = format;
        step.observer = "PlanetCap";
        if (frames) {
            step.frame_limit = static_cast<uint64_t>(value);
        } else {
            step.duration_ms = static_cast<uint32_t>(value) * 1000U;
        }
        seq.add_step(std::move(step));
    }

    if (is_sequence) {
        seq.set_pause_between_ms(static_cast<uint32_t>(grab_panel_->pauseSeconds()) * 1000U);
    }
    return seq;
}

QString MainWindow::formatElapsed(uint32_t elapsed_ms) {
    const uint32_t total_seconds = elapsed_ms / 1000U;
    const uint32_t minutes = total_seconds / 60U;
    const uint32_t seconds = total_seconds % 60U;
    return QStringLiteral("%1:%2")
        .arg(minutes, 2, 10, QLatin1Char('0'))
        .arg(seconds, 2, 10, QLatin1Char('0'));
}

void MainWindow::startSequence() {
    if (grab_panel_->target().isEmpty()) {
        statusBar()->showMessage(QStringLiteral("Indica el nombre del planeta/objetivo"), 4000);
        return;
    }

    core::CaptureSequence seq = buildSequence();
    if (const auto err = seq.validate(); err.has_value()) {
        statusBar()->showMessage(
            QStringLiteral("Secuencia inválida: %1").arg(QString::fromStdString(*err)), 4000);
        return;
    }

    // Ceder el motor al SequenceRunner: detener el preview primero.
    engine_.stop();

    const std::string base = grab_panel_->baseDir().toStdString();
    runner_ = std::make_unique<core::SequenceRunner>(camera_, ring_, engine_, base, 20);

    const qulonglong total = static_cast<qulonglong>(seq.size());
    active_capture_ = ActiveCapture::Sequence;
    grab_panel_->setBusy(true);
    control_panel_->setRecording(true);
    queue_label_->setText(QStringLiteral("Cola: 1/%1 (00:00)").arg(total));
    statusBar()->showMessage(QStringLiteral("Secuencia iniciada"), 3000);

    sequence_thread_ = std::jthread([this, seq = std::move(seq)](std::stop_token st) {
        runner_->run(seq, st);
    });

    sequence_poll_timer_.start();
}

void MainWindow::stopSequence() {
    if (sequence_thread_.joinable()) {
        sequence_thread_.request_stop();
    }
    queue_label_->setText(QStringLiteral("Cola: deteniendo…"));
    statusBar()->showMessage(QStringLiteral("Deteniendo secuencia…"), 3000);
}

void MainWindow::onSequencePoll() {
    if (!runner_) {
        sequence_poll_timer_.stop();
        return;
    }

    const core::SequenceState state = runner_->state();
    if (state == core::SequenceState::Running || state == core::SequenceState::Idle) {
        const std::size_t step = runner_->current_step();
        const std::size_t total = runner_->total_steps();
        const uint32_t elapsed_ms = runner_->current_elapsed_ms();
        queue_label_->setText(QStringLiteral("Cola: %1/%2 (%3)")
                                  .arg(static_cast<qulonglong>(step + 1))
                                  .arg(static_cast<qulonglong>(total))
                                  .arg(formatElapsed(elapsed_ms)));
        return;
    }

    // Secuencia terminada (Completed / Stopped / Failed): unir hilo y limpiar.
    sequence_poll_timer_.stop();
    const std::string error = runner_->error();
    const std::string last_path = runner_->last_output_path();
    if (sequence_thread_.joinable()) {
        sequence_thread_.join();
    }
    runner_.reset();

    // Reanudar el preview.
    camera_.start_capture();
    engine_.set_writer(&null_writer_);
    (void)engine_.start();

    active_capture_ = ActiveCapture::None;
    grab_panel_->setBusy(false);
    control_panel_->setRecording(false);

    if (state == core::SequenceState::Completed) {
        queue_label_->setText(QStringLiteral("Cola: completada"));
        rec_label_->setText(QStringLiteral("Guardado: %1").arg(QString::fromStdString(last_path)));
        statusBar()->showMessage(QStringLiteral("Secuencia completada"), 5000);
    } else if (state == core::SequenceState::Stopped) {
        queue_label_->setText(QStringLiteral("Cola: detenida"));
        statusBar()->showMessage(QStringLiteral("Secuencia detenida"), 5000);
    } else {
        queue_label_->setText(QStringLiteral("Cola: error"));
        statusBar()->showMessage(
            QStringLiteral("Error: %1").arg(QString::fromStdString(error)), 8000);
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
