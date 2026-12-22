// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "main_window.hpp"

#include "adc_panel.hpp"
#include "camera_manager.hpp"
#include "focus_panel.hpp"
#include "grab_panel.hpp"
#include "guide_panel.hpp"
#include "histogram_widget.hpp"
#include "indi_server_manager.hpp"
#include "mount_profile_dialog.hpp"
#include "mount_profile_store.hpp"
#include "preview_widget.hpp"

#include "planetcap/camera/mock_camera.hpp"
#include "planetcap/camera/mock_mount_guider.hpp"
#include "planetcap/core/capture_paths.hpp"
#include "planetcap/core/sequence.hpp"
#include "planetcap/core/sequence_runner.hpp"

#ifdef PLANETCAP_HAS_INDI
#include "indi_mount_guider.hpp"
#endif

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QButtonGroup>
#include <QCloseEvent>
#include <QComboBox>
#include <QEvent>
#include <QFrame>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSlider>
#include <QSplitter>
#include <QStatusBar>
#include <QStyle>
#include <QStringList>
#include <QTabBar>
#include <QTabWidget>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <system_error>
#include <utility>

namespace planetcap::ui {

MainWindow::MainWindow(CameraManager& cameras,
                       core::FrameRingBuffer& ring,
                       core::SerWriter& ser,
                       core::NullWriter& null_writer,
                       core::PreviewBuffer& preview,
                       core::CaptureEngine& engine,
                       ThemeManager& theme,
                       QWidget* parent)
    : QMainWindow(parent),
      cameras_(cameras),
      camera_(cameras.current()),
      ring_(ring),
      ser_(ser),
      null_writer_(null_writer),
      preview_(preview),
      engine_(engine),
      theme_(theme) {
    setWindowTitle(QStringLiteral("PlanetCap — Preview"));
    resize(1100, 720);
    // Minimo razonable para portatiles (p. ej. 1024x700): por debajo de esto el
    // panel derecho se desbordaria; se permite redimensionar a lo grande.
    setMinimumSize(840, 560);

    preview_widget_ = new PreviewWidget(this);
    histogram_widget_ = new HistogramWidget(this);
    control_panel_ = new ControlPanel(*camera_, this);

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
    focus_panel_ = new FocusPanel(right);
    adc_panel_ = new AdcPanel(right);
    guide_panel_ = new GuidePanel(right);
    // Cada pestana se envuelve en un QScrollArea sin marco con scroll vertical
    // automatico (sin barra horizontal): en ventanas pequenas nunca se cortan
    // controles y siempre se puede desplazar el contenido si falta altura.
    const auto wrap_in_scroll = [](QWidget* content) {
        auto* scroll = new QScrollArea;
        scroll->setWidget(content);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        return scroll;
    };

    auto* tabs = new QTabWidget(right);
    tabs->setDocumentMode(true);
    tabs->addTab(wrap_in_scroll(grab_panel_), QStringLiteral("Grab"));
    tabs->addTab(wrap_in_scroll(focus_panel_), QStringLiteral("Foco"));
    tabs->addTab(wrap_in_scroll(adc_panel_), QStringLiteral("ADC"));
    tabs->addTab(wrap_in_scroll(guide_panel_), QStringLiteral("Guía"));
    tabs->setAccessibleName(QStringLiteral("Herramientas"));
    right_layout->addWidget(tabs, 1);

    // Orden de foco explícito del panel derecho: ControlPanel (… -> Snapshot
    // PNG) -> barra de pestañas (Grab / Foco / ADC / Guía). El QTabWidget encadena
    // internamente la barra con el contenido de la pestaña activa, de modo que
    // Tab baja a los controles interiores y, agotada la página, vuelve a la
    // barra de pestañas.
    QWidget::setTabOrder(control_panel_->lastFocusWidget(), tabs->tabBar());

    // La MockCamera vive siempre en CameraManager (aunque no esté activa): los
    // callbacks de simulación apuntan a ella de forma estable y
    // configureCameraUi() decide su visibilidad según la cámara activa.
    camera::MockCamera* mock = cameras_.mock_camera();
    if (mock != nullptr) {
        mount_guider_ = std::make_unique<camera::MockMountGuider>(*mock, 10.0, 0.0);
        focus_panel_->setOnBlurChanged(
            [mock](uint32_t radius) { mock->set_blur_radius(radius); });
        guide_panel_->setOnDriftEnabled(
            [mock](bool enabled) { mock->set_drift_enabled(enabled); });
        adc_panel_->setColorModeChecked(mock->get_pixel_format() == camera::PixelFormat::RGB24);
        adc_panel_->setOnDispersionChanged(
            [mock](int32_t px) { mock->set_dispersion_px(px); });
        adc_panel_->setOnColorModeChanged([this](bool on) { applyColorMode(on); });
    }

    // Enrutado de pulsos según el origen activo (Mock, ST4 o INDI).
    guide_panel_->setOnPulse([this](camera::GuideDirection dir, uint32_t ms) {
        const core::GuideOrigin origin = guide_panel_->origin();
        if (origin == core::GuideOrigin::St4) {
            if (core::IMountGuider* st4 = cameras_.st4_guider(); st4 != nullptr) {
                (void)st4->pulse(dir, ms);
            }
            return;
        }
#ifdef PLANETCAP_HAS_INDI
        if (origin == core::GuideOrigin::Indi) {
            if (indi_guider_) {
                (void)indi_guider_->pulse(dir, ms);
            }
            return;
        }
#endif
        if (origin == core::GuideOrigin::Mock) {
            if (mount_guider_ && cameras_.current_mock() != nullptr) {
                (void)mount_guider_->pulse(dir, ms);
            }
        }
    });
    guide_panel_->setOnOriginChanged([this](core::GuideOrigin origin) {
        if (origin == core::GuideOrigin::Indi) {
            statusBar()->showMessage(
                QStringLiteral("Origen INDI: conecta la montura en la pestaña Guía"), 4000);
        } else if (origin == core::GuideOrigin::St4) {
            statusBar()->showMessage(
                QStringLiteral("Origen ST4: pulsos por el puerto ST4 de la cámara"), 4000);
        }
    });

    // Perfiles de montura persistentes en AppConfigLocation (QStandardPaths).
    mount_profiles_ = loadMountProfiles();
    guide_panel_->setMountProfiles(mount_profiles_);
    guide_panel_->setOnEditProfiles([this] { editMountProfiles(); });
    guide_panel_->setOnPark([this] { parkMount(); });

#ifdef PLANETCAP_HAS_INDI
    indi_server_ = std::make_unique<IndiServerManager>();
    indi_guider_ = std::make_unique<indi::IndiMountGuider>();
    guide_panel_->setIndiAvailable(true);
    guide_panel_->setOnIndiConnect([this](const core::MountProfile& profile) {
        connectIndi(profile);
    });
    guide_panel_->setOnIndiDisconnect([this] { disconnectIndi(); });
    guide_panel_->setOnIndiServerStart([this](const core::MountProfile& profile) {
        startIndiServer(profile);
    });
    guide_panel_->setOnIndiServerStop([this] { stopIndiServer(); });
#else
    guide_panel_->setIndiAvailable(false);
#endif
    // Aplica a la UI todo lo dependiente de la cámara activa (controles Mock,
    // modo color, disponibilidad de ST4/INDI, ROI y sliders).
    configureCameraUi();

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
    // El preview conserva la prioridad (stretch 3:1) y ningun panel puede
    // colapsarse; con minimos razonables el preview no queda aplastado y el
    // panel derecho no se corta al redimensionar.
    splitter->setChildrenCollapsible(false);
    preview_widget_->setMinimumSize(320, 240);
    right->setMinimumWidth(300);
    setCentralWidget(splitter);

    // Barra superior con el selector de cámara y el conmutador de tema
    // (Oscuro <-> Rojo nocturno).
    auto* toolbar = addToolBar(QStringLiteral("Principal"));
    toolbar->setMovable(false);

    toolbar->addWidget(new QLabel(QStringLiteral("Cámara:"), toolbar));
    camera_combo_ = new QComboBox(toolbar);
    camera_combo_->setAccessibleName(QStringLiteral("Selector de cámara"));
    camera_combo_->setAccessibleDescription(
        QStringLiteral("Selecciona la cámara activa (Mock o ZWO ASI detectada)"));
    camera_combo_->setToolTip(
        QStringLiteral("Cámara activa (Mock o ZWO ASI detectada); no se puede cambiar grabando"));
    for (const CameraDescriptor& desc : cameras_.descriptors()) {
        camera_combo_->addItem(QString::fromStdString(desc.name));
    }
    camera_combo_->setCurrentIndex(static_cast<int>(cameras_.current_index()));
    connect(camera_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int index) { onCameraSelected(index); });
    toolbar->addWidget(camera_combo_);

    auto* refresh_camera_button = new QToolButton(toolbar);
    refresh_camera_button->setText(QStringLiteral("Actualizar"));
    refresh_camera_button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    refresh_camera_button->setAccessibleName(QStringLiteral("Actualizar cámaras"));
    refresh_camera_button->setAccessibleDescription(
        QStringLiteral("Vuelve a detectar cámaras ZWO ASI conectadas"));
    refresh_camera_button->setToolTip(
        QStringLiteral("Re-detectar cámaras ZWO ASI (no disponible grabando)"));
    toolbar->addWidget(refresh_camera_button);
    connect(refresh_camera_button, &QToolButton::clicked, this, [this] { refreshCameras(); });
    toolbar->addSeparator();

    theme_button_ = new QPushButton(QStringLiteral("Rojo nocturno"), toolbar);
    theme_button_->setCheckable(true);
    theme_button_->setAccessibleName(QStringLiteral("Conmutador de tema"));
    theme_button_->setAccessibleDescription(
        QStringLiteral("Alterna entre el tema oscuro y el rojo nocturno"));
    theme_button_->setToolTip(QStringLiteral("Alternar tema oscuro / rojo nocturno (tecla T)"));
    toolbar->addWidget(theme_button_);
    connect(theme_button_, &QPushButton::clicked, this, [this] { theme_.toggle(); });

    // Controles de preview: zoom (Fit/100%/200%), retícula y ROI máximo.
    toolbar->addSeparator();
    zoom_group_ = new QButtonGroup(this);
    zoom_group_->setExclusive(true);

    auto make_zoom_button = [this, toolbar](const QString& text, const QString& accel,
                                            const QString& tip) {
        auto* button = new QToolButton(toolbar);
        button->setText(text);
        button->setCheckable(true);
        button->setToolButtonStyle(Qt::ToolButtonTextOnly);
        button->setAccessibleName(accel);
        button->setToolTip(tip);
        zoom_group_->addButton(button);
        toolbar->addWidget(button);
        return button;
    };
    zoom_fit_button_ = make_zoom_button(QStringLiteral("Fit"), QStringLiteral("Zoom ajustar"),
                                        QStringLiteral("Ajustar el frame al área de preview"));
    zoom_100_button_ =
        make_zoom_button(QStringLiteral("100%"), QStringLiteral("Zoom al 100 por ciento"),
                         QStringLiteral("Escala 1:1 (un píxel de frame por píxel lógico)"));
    zoom_200_button_ =
        make_zoom_button(QStringLiteral("200%"), QStringLiteral("Zoom al 200 por ciento"),
                         QStringLiteral("Escala 2:1 (ampliación 2×)"));
    zoom_fit_button_->setChecked(true);

    connect(zoom_fit_button_, &QToolButton::clicked, this,
            [this] { preview_widget_->setZoomMode(PreviewWidget::ZoomMode::Fit); });
    connect(zoom_100_button_, &QToolButton::clicked, this,
            [this] { preview_widget_->setZoomMode(PreviewWidget::ZoomMode::Percent100); });
    connect(zoom_200_button_, &QToolButton::clicked, this,
            [this] { preview_widget_->setZoomMode(PreviewWidget::ZoomMode::Percent200); });

    reticle_button_ = new QToolButton(toolbar);
    reticle_button_->setText(QStringLiteral("Retícula"));
    reticle_button_->setCheckable(true);
    reticle_button_->setToolButtonStyle(Qt::ToolButtonTextOnly);
    reticle_button_->setAccessibleName(QStringLiteral("Mostrar retícula"));
    reticle_button_->setToolTip(QStringLiteral("Muestra u oculta la cruceta central"));
    toolbar->addWidget(reticle_button_);
    connect(reticle_button_, &QToolButton::toggled, this,
            [this](bool on) { preview_widget_->setReticleVisible(on); });

    roi_max_button_ = new QToolButton(toolbar);
    roi_max_button_->setText(QStringLiteral("ROI Máx"));
    roi_max_button_->setToolButtonStyle(Qt::ToolButtonTextOnly);
    roi_max_button_->setAccessibleName(QStringLiteral("Restablecer ROI máximo"));
    roi_max_button_->setToolTip(QStringLiteral(
        "Vuelve al ROI completo del sensor (arrastrar en el preview selecciona ROI)"));
    toolbar->addWidget(roi_max_button_);
    connect(roi_max_button_, &QToolButton::clicked, this, [this] { applyFullRoi(); });

    // Selección de ROI arrastrando con el ratón sobre el preview.
    preview_widget_->setOnRoiSelected([this](int x, int y, int w, int h) {
        applyRoi(x, y, w, h);
    });

    // Orden lógico de tabulación para los nuevos controles de la barra superior.
    QWidget::setTabOrder(camera_combo_, refresh_camera_button);
    QWidget::setTabOrder(refresh_camera_button, theme_button_);
    QWidget::setTabOrder(theme_button_, zoom_fit_button_);
    QWidget::setTabOrder(zoom_fit_button_, zoom_100_button_);
    QWidget::setTabOrder(zoom_100_button_, zoom_200_button_);
    QWidget::setTabOrder(zoom_200_button_, reticle_button_);
    QWidget::setTabOrder(reticle_button_, roi_max_button_);

    theme_.setOnThemeChanged([this](Theme t) { updateTheme(t); });
    updateTheme(theme_.current());

    controller_ = new PreviewController(
        preview_, ring_, engine_, *preview_widget_, *histogram_widget_,
        [this](const PreviewController::Stats& stats) { onStats(stats); },
        [this](double focus) {
            has_focus_ = true;
            last_focus_value_ = focus;
            focus_panel_->addSample(focus);
        },
        [this](const std::optional<core::Centroid>& centroid) {
            guide_panel_->addCentroid(centroid);
        },
        [this](const std::optional<core::AdcSeparation>& separation) {
            adc_panel_->setSample(separation);
        });

    control_panel_->setOnRecord([this] { startRecording(); });
    control_panel_->setOnStop([this] { stopRecording(); });
    control_panel_->setOnSnapshot([this] { takeSnapshot(); });

    // Atajos de teclado: Espacio/R -> Rec/Stop, S -> Snapshot, T -> tema.
    // Se gestionan con un event filter (ver eventFilter) en lugar de QShortcut
    // para no robar la tecla a un widget interactivo con foco: p. ej. con foco
    // en un botón N/S/E/O, Espacio debe pulsarlo y no iniciar/parar la
    // grabación.
    qApp->installEventFilter(this);

    // Barra de estado persistente con el progreso de la cola/secuencia.
    queue_label_ = new QLabel(QStringLiteral("Cola: —"), this);
    statusBar()->addWidget(queue_label_);

    // Indicadores globales permanentes a la derecha: grabación/secuencia,
    // nitidez (foco) y estado de guiado. Se refrescan con un QTimer suave para
    // no repintar texto en cada frame (~30 Hz) y solo se actualiza lo que cambia.
    rec_status_label_ = new QLabel(this);
    rec_status_label_->setAccessibleName(QStringLiteral("Estado de grabación"));
    rec_status_label_->setToolTip(
        QStringLiteral("Grabación: libre, cronómetro de grabación o paso de secuencia"));
    focus_status_label_ = new QLabel(this);
    focus_status_label_->setAccessibleName(QStringLiteral("Valor de nitidez"));
    focus_status_label_->setToolTip(
        QStringLiteral("Valor actual de nitidez (Tenengrad) del frame"));
    guide_status_label_ = new QLabel(this);
    guide_status_label_->setAccessibleName(QStringLiteral("Estado de guiado"));
    guide_status_label_->setToolTip(
        QStringLiteral("Guiado: OFF, CAL (calibrando) u ON con error en px"));
    statusBar()->addPermanentWidget(rec_status_label_);
    statusBar()->addPermanentWidget(focus_status_label_);
    statusBar()->addPermanentWidget(guide_status_label_);

    // Sondeo periódico del SequenceRunner mientras corre una secuencia.
    sequence_poll_timer_.setInterval(200);
    connect(&sequence_poll_timer_, &QTimer::timeout, this, [this] { onSequencePoll(); });

    // Refresco suave de los indicadores globales de la barra de estado.
    status_poll_timer_.setInterval(500);
    connect(&status_poll_timer_, &QTimer::timeout, this,
            [this] { updateStatusIndicator(); });
    status_poll_timer_.start();
    updateStatusIndicator();

    controller_->start();
}

MainWindow::~MainWindow() {
    if (guide_panel_ != nullptr) {
        guide_panel_->shutdown();
    }
    if (sequence_thread_.joinable()) {
        sequence_thread_.request_stop();
        sequence_thread_.join();
    }
    shutdownIndi();
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (guide_panel_ != nullptr) {
        guide_panel_->shutdown();
    }
    if (sequence_thread_.joinable()) {
        sequence_thread_.request_stop();
        sequence_thread_.join();
    }
    shutdownIndi();
    QMainWindow::closeEvent(event);
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() != QEvent::KeyPress) {
        return QMainWindow::eventFilter(watched, event);
    }
    // No interceptar teclas si esta ventana no es la activa (p. ej. un
    // QFileDialog abierto encima): los diálogos deben recibir sus teclas.
    if (QApplication::activeWindow() != this) {
        return QMainWindow::eventFilter(watched, event);
    }
    auto* key_event = static_cast<QKeyEvent*>(event);
    if (key_event->isAutoRepeat()) {
        return QMainWindow::eventFilter(watched, event);
    }
    const int key = key_event->key();
    if (key != Qt::Key_Space && key != Qt::Key_R && key != Qt::Key_S && key != Qt::Key_T) {
        return QMainWindow::eventFilter(watched, event);
    }
    // Si el foco está en un control que consume la tecla, se le deja pasar
    // (Espacio activa el botón enfocado, las letras se escriben en su campo).
    if (hasInteractiveFocus()) {
        return QMainWindow::eventFilter(watched, event);
    }
    if (key == Qt::Key_Space || key == Qt::Key_R) {
        toggleRecording();
    } else if (key == Qt::Key_S) {
        takeSnapshot();
    } else {
        theme_.toggle();
    }
    return true;
}

bool MainWindow::hasInteractiveFocus() const {
    const QWidget* focused = QApplication::focusWidget();
    if (focused == nullptr) {
        return false;
    }
    return qobject_cast<const QAbstractButton*>(focused) != nullptr ||
           qobject_cast<const QLineEdit*>(focused) != nullptr ||
           qobject_cast<const QAbstractSpinBox*>(focused) != nullptr ||
           qobject_cast<const QComboBox*>(focused) != nullptr ||
           qobject_cast<const QSlider*>(focused) != nullptr ||
           qobject_cast<const QTabBar*>(focused) != nullptr ||
           qobject_cast<const QAbstractItemView*>(focused) != nullptr;
}

void MainWindow::startRecording() {
    if (active_capture_ != ActiveCapture::None) {
        return;
    }
    // El modo color RGB8 es solo para probar el asistente ADC: la grabación
    // libre abre el SER como Mono8, así que se exige volver a Mono8.
    if (camera_->get_pixel_format() != camera::PixelFormat::Mono8) {
        statusBar()->showMessage(
            QStringLiteral("Desactiva \"Modo color (RGB8)\" para grabar"), 4000);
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

    const camera::Roi roi = camera_->get_roi();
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
    libre_start_tp_ = std::chrono::steady_clock::now();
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
    maybeParkOnFinish();
}

core::CaptureSequence MainWindow::buildSequence() const {
    core::CaptureSequence seq;

    const bool is_sequence = (grab_panel_->mode() == GrabPanel::GrabMode::Sequence);
    const int count = is_sequence ? grab_panel_->videoCount() : 1;
    const camera::Roi roi = camera_->get_roi();
    const uint32_t exposure_us = camera_->get_exposure_us();
    const int32_t gain = camera_->get_gain();
    const camera::PixelFormat format = camera_->get_pixel_format();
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

void MainWindow::updateStatusIndicator() {
    // --- Grabación / secuencia ---
    bool recording = false;
    QString rec_text = QStringLiteral("Rec: libre");
    if (active_capture_ == ActiveCapture::Libre) {
        recording = true;
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - libre_start_tp_);
        // Acota a 32 bits (~99 h) para reutilizar formatElapsed().
        const auto ms = static_cast<uint32_t>(
            std::clamp<long long>(elapsed.count(), 0, 359999000LL));
        rec_text = QStringLiteral("Rec: %1").arg(formatElapsed(ms));
    } else if (active_capture_ == ActiveCapture::Sequence) {
        recording = true;
        std::size_t step = 1;
        std::size_t total = 1;
        if (runner_) {
            total = std::max<std::size_t>(1, runner_->total_steps());
            step = std::min(runner_->current_step() + 1, total);
        }
        rec_text = QStringLiteral("Sec: %1/%2")
                       .arg(static_cast<qulonglong>(step))
                       .arg(static_cast<qulonglong>(total));
    }
    if (last_rec_status_ != rec_text) {
        last_rec_status_ = rec_text;
        rec_status_label_->setText(rec_text);
    }
    if (rec_status_label_->property("recording").toBool() != recording) {
        rec_status_label_->setProperty("recording", recording);
        rec_status_label_->style()->unpolish(rec_status_label_);
        rec_status_label_->style()->polish(rec_status_label_);
    }

    // --- Foco ---
    const QString focus_text =
        has_focus_ ? QStringLiteral("Foco: %1").arg(last_focus_value_, 0, 'f', 1)
                   : QStringLiteral("Foco: —");
    if (last_focus_status_ != focus_text) {
        last_focus_status_ = focus_text;
        focus_status_label_->setText(focus_text);
    }

    // --- Guiado ---
    QString guide_text;
    if (guide_panel_->isCalibrating()) {
        guide_text = QStringLiteral("Guía: CAL");
    } else if (guide_panel_->isAutoGuiding()) {
        guide_text = QStringLiteral("Guía: ON (err %1 px)")
                         .arg(guide_panel_->lastErrorPx(), 0, 'f', 2);
    } else {
        guide_text = QStringLiteral("Guía: OFF");
    }
    if (last_guide_status_ != guide_text) {
        last_guide_status_ = guide_text;
        guide_status_label_->setText(guide_text);
    }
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
    runner_ = std::make_unique<core::SequenceRunner>(*camera_, ring_, engine_, base, 20);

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
    camera_->start_capture();
    engine_.set_writer(&null_writer_);
    (void)engine_.start();

    active_capture_ = ActiveCapture::None;
    grab_panel_->setBusy(false);
    control_panel_->setRecording(false);

    if (state == core::SequenceState::Completed) {
        queue_label_->setText(QStringLiteral("Cola: completada"));
        rec_label_->setText(QStringLiteral("Guardado: %1").arg(QString::fromStdString(last_path)));
        statusBar()->showMessage(QStringLiteral("Secuencia completada"), 5000);
        maybeParkOnFinish();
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
    focus_panel_->setTheme(theme);
    adc_panel_->setTheme(theme);
    guide_panel_->setTheme(theme);
}

void MainWindow::applyRoi(int x, int y, int w, int h) {
    if (active_capture_ != ActiveCapture::None) {
        statusBar()->showMessage(
            QStringLiteral("No se puede cambiar el ROI durante la grabación"), 3000);
        return;
    }
    if (w <= 0 || h <= 0) {
        return;
    }

    // Redondeo a múltiplos de 2 (compatibilidad futura con sensores Bayer reales).
    x &= ~1;
    y &= ~1;
    w = (w + 1) & ~1;
    h = (h + 1) & ~1;

    const camera::CameraInfo info = camera_->info();
    const int max_w = static_cast<int>(info.max_width);
    const int max_h = static_cast<int>(info.max_height);
    if (max_w < 2 || max_h < 2) {
        return;
    }

    // Las coordenadas recibidas son locales al frame mostrado; se traducen a
    // coordenadas absolutas del sensor sumando el desplazamiento del ROI actual.
    const camera::Roi cur = camera_->get_roi();
    int ax = static_cast<int>(cur.x) + x;
    int ay = static_cast<int>(cur.y) + y;
    ax = std::clamp(ax, 0, max_w - 2);
    ay = std::clamp(ay, 0, max_h - 2);
    ax &= ~1;
    ay &= ~1;
    int aw = std::min(w, max_w - ax);
    int ah = std::min(h, max_h - ay);
    aw &= ~1;
    ah &= ~1;
    if (aw < 2 || ah < 2) {
        return;
    }

    camera::Roi next{};
    next.x = static_cast<uint32_t>(ax);
    next.y = static_cast<uint32_t>(ay);
    next.width = static_cast<uint32_t>(aw);
    next.height = static_cast<uint32_t>(ah);

    // El ROI es inmutable mientras corre la captura (MockCamera::set_roi escribe
    // roi_ no atómico que grab_frame lee en el hilo productor): detener el
    // motor, cambiar el ROI y reiniciar siguiendo el patrón de grabación.
    engine_.stop();
    if (!camera_->set_roi(next)) {
        (void)engine_.start();
        statusBar()->showMessage(QStringLiteral("ROI no válido"), 3000);
        return;
    }
    // Releer el ROI real: la cámara puede ajustarlo (ASI exige ancho %8 y alto %2).
    const camera::Roi applied = camera_->get_roi();
    (void)engine_.start();

    control_panel_->setRoiLabel(applied);
    guide_panel_->setRoi(applied.width, applied.height);
    statusBar()->showMessage(QStringLiteral("ROI: %1×%2 @ (%3,%4)")
                                 .arg(applied.width)
                                 .arg(applied.height)
                                 .arg(applied.x)
                                 .arg(applied.y),
                             3000);
}

void MainWindow::applyFullRoi() {
    if (active_capture_ != ActiveCapture::None) {
        statusBar()->showMessage(
            QStringLiteral("No se puede cambiar el ROI durante la grabación"), 3000);
        return;
    }
    const camera::CameraInfo info = camera_->info();
    camera::Roi full{};
    full.x = 0;
    full.y = 0;
    full.width = info.max_width;
    full.height = info.max_height;

    engine_.stop();
    if (!camera_->set_roi(full)) {
        (void)engine_.start();
        statusBar()->showMessage(QStringLiteral("No se pudo restablecer el ROI máximo"), 3000);
        return;
    }
    const camera::Roi applied = camera_->get_roi();
    (void)engine_.start();

    control_panel_->setRoiLabel(applied);
    guide_panel_->setRoi(applied.width, applied.height);
    statusBar()->showMessage(QStringLiteral("ROI máximo restablecido"), 3000);
}

void MainWindow::applyColorMode(bool color) {
    if (active_capture_ != ActiveCapture::None) {
        statusBar()->showMessage(
            QStringLiteral("No se puede cambiar el modo color durante la grabación"), 3000);
        // Revierte el checkbox sin re-disparar el callback (QSignalBlocker).
        adc_panel_->setColorModeChecked(!color);
        return;
    }

    // El formato de píxel lo lee el hilo productor en grab_frame: cambiarlo
    // requiere detener el motor, igual que applyRoi().
    engine_.stop();
    const bool ok = camera_->set_pixel_format(
        color ? camera::PixelFormat::RGB24 : camera::PixelFormat::Mono8);
    (void)engine_.start();

    const bool rgb = (camera_->get_pixel_format() == camera::PixelFormat::RGB24);
    adc_panel_->setColorAvailable(rgb);
    adc_panel_->setColorModeChecked(rgb);
    if (!ok) {
        statusBar()->showMessage(QStringLiteral("No se pudo cambiar el formato de píxel"), 3000);
        return;
    }
    statusBar()->showMessage(
        color ? QStringLiteral("Modo color RGB8 activado para el asistente ADC")
              : QStringLiteral("Modo Mono8 restablecido"),
        3000);
}

void MainWindow::configureCameraUi() {
    camera::ICamera* cam = camera_;
    if (cam == nullptr) {
        return;
    }
    const bool is_mock = (cameras_.current_mock() != nullptr);
    camera::MockCamera* mock_storage = cameras_.mock_camera();
    const camera::CameraInfo info = cam->info();
    const bool rgb = (cam->get_pixel_format() == camera::PixelFormat::RGB24);

    // Controles de simulación: solo con la MockCamera activa.
    focus_panel_->showBlurSlider(
        is_mock, (is_mock && mock_storage != nullptr) ? mock_storage->get_blur_radius() : 0U);
    adc_panel_->showTestControls(
        is_mock, (is_mock && mock_storage != nullptr) ? mock_storage->get_dispersion_px() : 0);
    // Modo color ADC: Mock (simulación) o cámara real en color (p. ej. ASI462MC).
    adc_panel_->showColorModeControl(is_mock || info.is_color);
    adc_panel_->setColorModeChecked(rgb);
    adc_panel_->setColorAvailable(rgb);

    control_panel_->set_camera(*cam);
    const camera::Roi roi = cam->get_roi();
    guide_panel_->setRoi(roi.width, roi.height);

#ifdef PLANETCAP_HAS_INDI
    const bool indi_available = (indi_guider_ != nullptr);
#else
    const bool indi_available = false;
#endif
    const bool st4_available = (cameras_.st4_guider() != nullptr);
    guide_panel_->setOriginAvailability(is_mock, st4_available, indi_available);
}

void MainWindow::onCameraSelected(int index) {
    if (index < 0) {
        return;
    }
    const std::size_t target = static_cast<std::size_t>(index);
    if (target == cameras_.current_index()) {
        return;
    }
    if (active_capture_ != ActiveCapture::None) {
        {
            QSignalBlocker blocker(camera_combo_);
            camera_combo_->setCurrentIndex(static_cast<int>(cameras_.current_index()));
        }
        statusBar()->showMessage(
            QStringLiteral("No se puede cambiar de cámara durante la grabación/secuencia"), 4000);
        return;
    }

    engine_.stop();
    std::string error;
    const bool ok = cameras_.open_index(target, &error);
    camera_ = cameras_.current();
    engine_.set_camera(camera_);
    const bool restarted = engine_.start();

    if (!ok) {
        {
            QSignalBlocker blocker(camera_combo_);
            camera_combo_->setCurrentIndex(static_cast<int>(cameras_.current_index()));
        }
        configureCameraUi();
        statusBar()->showMessage(
            QStringLiteral("No se pudo cambiar de cámara: %1").arg(QString::fromStdString(error)),
            6000);
        return;
    }
    configureCameraUi();
    if (!restarted) {
        statusBar()->showMessage(
            QStringLiteral("Cámara cambiada, pero no se pudo reiniciar la captura"), 6000);
        return;
    }
    statusBar()->showMessage(
        QStringLiteral("Cámara: %1")
            .arg(QString::fromStdString(cameras_.descriptors()[target].name)),
        4000);
}

void MainWindow::refreshCameras() {
    if (active_capture_ != ActiveCapture::None) {
        statusBar()->showMessage(
            QStringLiteral("No se puede actualizar la lista durante la grabación/secuencia"),
            4000);
        return;
    }
    const std::size_t before = cameras_.descriptors().size();
    std::string error;
    if (!cameras_.refresh(&error)) {
        statusBar()->showMessage(
            QStringLiteral("No se pudo actualizar cámaras: %1").arg(QString::fromStdString(error)),
            6000);
        return;
    }
    const std::vector<CameraDescriptor>& descriptors = cameras_.descriptors();
    {
        QSignalBlocker blocker(camera_combo_);
        camera_combo_->clear();
        for (const CameraDescriptor& desc : descriptors) {
            camera_combo_->addItem(QString::fromStdString(desc.name));
        }
        camera_combo_->setCurrentIndex(static_cast<int>(cameras_.current_index()));
    }
    if (descriptors.size() > before) {
        statusBar()->showMessage(
            QStringLiteral("Cámaras detectadas: %1")
                .arg(static_cast<qulonglong>(descriptors.size())),
            4000);
    } else {
        statusBar()->showMessage(QStringLiteral("Sin cámaras nuevas detectadas"), 3000);
    }
    configureCameraUi();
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

void MainWindow::connectIndi(const core::MountProfile& profile) {
#ifdef PLANETCAP_HAS_INDI
    if (!indi_guider_) {
        return;
    }
    if (!core::valid_mount_profile(profile)) {
        guide_panel_->setIndiState(GuidePanel::IndiState::Disconnected,
                                   QStringLiteral("perfil inválido"));
        statusBar()->showMessage(QStringLiteral("Perfil INDI inválido"), 4000);
        return;
    }
    const bool started = indi_guider_->connect(
        profile, [this](indi::IndiMountGuider::ConnectionState state,
                        const std::string& detail) {
            IndiUiState ui_state = IndiUiState::Disconnected;
            switch (state) {
                case indi::IndiMountGuider::ConnectionState::Connecting:
                    ui_state = IndiUiState::Connecting;
                    break;
                case indi::IndiMountGuider::ConnectionState::Connected:
                    ui_state = IndiUiState::Connected;
                    break;
                case indi::IndiMountGuider::ConnectionState::Disconnected:
                    ui_state = IndiUiState::Disconnected;
                    break;
            }
            // El callback llega desde el hilo worker (Connected/Disconnected):
            // se reenvía al hilo GUI antes de tocar widgets.
            QMetaObject::invokeMethod(
                this, [this, ui_state, detail] { onIndiStateChanged(ui_state, detail); },
                Qt::QueuedConnection);
        });
    if (!started && indi_guider_->state() == indi::IndiMountGuider::ConnectionState::Disconnected) {
        guide_panel_->setIndiState(GuidePanel::IndiState::Disconnected,
                                   QStringLiteral("no se pudo iniciar la conexión"));
    }
#else
    (void)profile;
    statusBar()->showMessage(QStringLiteral("Binario compilado sin soporte INDI"), 4000);
#endif
}

void MainWindow::disconnectIndi() {
#ifdef PLANETCAP_HAS_INDI
    if (indi_guider_) {
        indi_guider_->disconnect();
    }
#endif
    guide_panel_->setIndiState(GuidePanel::IndiState::Disconnected);
    grab_panel_->setParkAvailable(false);
}

void MainWindow::onIndiStateChanged(IndiUiState state, const std::string& detail) {
    const QString detail_text = QString::fromStdString(detail);
    switch (state) {
        case IndiUiState::Connecting:
            guide_panel_->setIndiState(GuidePanel::IndiState::Connecting);
            break;
        case IndiUiState::Connected:
            guide_panel_->setIndiState(GuidePanel::IndiState::Connected);
            grab_panel_->setParkAvailable(true);
            statusBar()->showMessage(QStringLiteral("Montura INDI conectada"), 4000);
            break;
        case IndiUiState::Disconnected:
            guide_panel_->setIndiState(GuidePanel::IndiState::Disconnected, detail_text);
            grab_panel_->setParkAvailable(false);
            if (!detail.empty()) {
                statusBar()->showMessage(QStringLiteral("INDI: %1").arg(detail_text), 5000);
            }
            break;
    }
}

void MainWindow::startIndiServer(const core::MountProfile& profile) {
#ifdef PLANETCAP_HAS_INDI
    if (!indi_server_) {
        return;
    }
    QStringList drivers;
    if (!profile.indi_driver.empty()) {
        drivers << QString::fromStdString(profile.indi_driver);
    }
    QString error;
    if (!indi_server_->start(drivers, &error)) {
        guide_panel_->setIndiServerRunning(false);
        statusBar()->showMessage(error, 6000);
        return;
    }
    guide_panel_->setIndiServerRunning(true);
    statusBar()->showMessage(
        QStringLiteral("indiserver iniciado (%1)").arg(drivers.join(QStringLiteral(" "))), 4000);
#else
    (void)profile;
#endif
}

void MainWindow::stopIndiServer() {
    bool stopped = false;
#ifdef PLANETCAP_HAS_INDI
    if (indi_guider_ && indi_guider_->is_connected()) {
        disconnectIndi();
    }
    if (indi_server_) {
        stopped = indi_server_->ownsServer();
        indi_server_->stop();
    }
#endif
    guide_panel_->setIndiServerRunning(false);
    if (stopped) {
        statusBar()->showMessage(QStringLiteral("indiserver detenido"), 3000);
    }
}

void MainWindow::editMountProfiles() {
    MountProfileDialog dialog(mount_profiles_, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    mount_profiles_ = dialog.profiles();
    guide_panel_->setMountProfiles(mount_profiles_);
    if (!saveMountProfiles(mount_profiles_)) {
        statusBar()->showMessage(
            QStringLiteral("No se pudieron guardar los perfiles INDI en disco"), 5000);
    } else {
        statusBar()->showMessage(QStringLiteral("Perfiles INDI guardados"), 3000);
    }
}

void MainWindow::parkMount() {
#ifdef PLANETCAP_HAS_INDI
    if (!indi_guider_ || !indi_guider_->is_connected()) {
        statusBar()->showMessage(QStringLiteral("Aparcar: no hay montura INDI conectada"), 4000);
        return;
    }
    if (indi_guider_->park()) {
        statusBar()->showMessage(QStringLiteral("Aparcando montura (INDI Park)…"), 4000);
    } else {
        statusBar()->showMessage(QStringLiteral("No se pudo enviar TELESCOPE_PARK"), 4000);
    }
#else
    statusBar()->showMessage(QStringLiteral("Binario compilado sin soporte INDI"), 4000);
#endif
}

void MainWindow::maybeParkOnFinish() {
    if (!grab_panel_->parkOnFinish()) {
        return;
    }
#ifdef PLANETCAP_HAS_INDI
    if (!indi_guider_ || !indi_guider_->is_connected()) {
        statusBar()->showMessage(
            QStringLiteral("Aparcar al terminar omitido: sin montura INDI conectada"), 4000);
        return;
    }
    if (indi_guider_->park()) {
        statusBar()->showMessage(QStringLiteral("Aparcando montura (INDI Park)…"), 4000);
    }
#endif
}

void MainWindow::shutdownIndi() {
#ifdef PLANETCAP_HAS_INDI
    if (indi_guider_) {
        indi_guider_->disconnect();
    }
    if (indi_server_) {
        indi_server_->stop();
    }
#endif
    if (guide_panel_ != nullptr) {
        guide_panel_->setIndiServerRunning(false);
#ifdef PLANETCAP_HAS_INDI
        if (indi_guider_) {
            guide_panel_->setIndiState(GuidePanel::IndiState::Disconnected);
        }
#endif
    }
    if (grab_panel_ != nullptr) {
        grab_panel_->setParkAvailable(false);
    }
}

} // namespace planetcap::ui
