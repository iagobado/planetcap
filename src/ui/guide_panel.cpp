#include "guide_panel.hpp"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QPushButton>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardItem>
#include <QStandardItemModel>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace planetcap::ui {

namespace {

constexpr int kCalibTimerMs = 120;
constexpr int kCalibWaitTicks = 3;
constexpr uint32_t kMinIntervalMs = 100;
constexpr uint32_t kMaxIntervalMs = 5000;

// Filas del combo de origen (orden de inserción).
constexpr int kOriginMockRow = 0;
constexpr int kOriginSt4Row = 1;
constexpr int kOriginIndiRow = 2;
constexpr int kOriginDisabledRow = 3;

} // namespace

GuidePanel::GuidePanel(QWidget* parent) : QWidget(parent) {
    // --- Origen de guiado (Mock activo; ST4/INDI deshabilitados hasta Fase 3/4) ---
    origin_combo_ = new QComboBox(this);
    auto* origin_model = new QStandardItemModel(origin_combo_);
    const auto add_origin = [origin_model](const QString& text, core::GuideOrigin origin,
                                           bool enabled) {
        auto* item = new QStandardItem(text);
        item->setData(static_cast<int>(origin), Qt::UserRole);
        item->setFlags(enabled ? (Qt::ItemIsEnabled | Qt::ItemIsSelectable) : Qt::NoItemFlags);
        origin_model->appendRow(item);
    };
    add_origin(QStringLiteral("Mock (simulación)"), core::GuideOrigin::Mock, true);
    add_origin(QStringLiteral("ST4 (Fase 3/4)"), core::GuideOrigin::St4, false);
    add_origin(QStringLiteral("INDI (Fase 3/4)"), core::GuideOrigin::Indi, false);
    add_origin(QStringLiteral("Desactivado"), core::GuideOrigin::Disabled, true);
    origin_combo_->setModel(origin_model);
    origin_combo_->setCurrentIndex(kOriginMockRow);
    origin_combo_->setAccessibleName(QStringLiteral("Origen de guiado"));
    origin_combo_->setAccessibleDescription(
        QStringLiteral("Selecciona el origen de los pulsos de guiado"));
    origin_combo_->setToolTip(
        QStringLiteral("Origen de guiado: simulación (Mock) o hardware (ST4/INDI, Fase 3/4)"));

    // --- Etiquetas de estado ---
    status_label_ = new QLabel(QStringLiteral("Error: — px · Último pulso: — ms"), this);
    status_label_->setAccessibleName(QStringLiteral("Estado de guiado"));
    status_label_->setToolTip(
        QStringLiteral("Error del centroide respecto al centro del ROI y último pulso emitido"));

    calib_label_ = new QLabel(QStringLiteral("Calibración: sin calibrar"), this);
    calib_label_->setAccessibleName(QStringLiteral("Resultado de calibración"));
    calib_label_->setToolTip(QStringLiteral("Respuesta medida de la montura (px/s y ángulo)"));

    // --- Botones de calibración / auto-guiado / aparcado ---
    calibrate_button_ = new QPushButton(QStringLiteral("Calibrar"), this);
    calibrate_button_->setAccessibleName(QStringLiteral("Calibrar guiado"));
    calibrate_button_->setAccessibleDescription(
        QStringLiteral("Ejecuta la secuencia Este/Oeste/Norte/Sur para medir la respuesta"));
    calibrate_button_->setToolTip(
        QStringLiteral("Calibra la respuesta de la montura (secuencia E/O/N/S)"));
    connect(calibrate_button_, &QPushButton::clicked, this, [this] { startCalibration(); });

    auto_button_ = new QPushButton(QStringLiteral("Activar auto-guiado"), this);
    auto_button_->setCheckable(true);
    auto_button_->setAccessibleName(QStringLiteral("Auto-guiado"));
    auto_button_->setAccessibleDescription(
        QStringLiteral("Mantiene el planeta centrado emitiendo pulsos correctivos"));
    auto_button_->setToolTip(QStringLiteral("Activa/desactiva el auto-guiado por centroide"));
    connect(auto_button_, &QPushButton::toggled, this,
            [this](bool checked) { onAutoToggled(checked); });

    park_button_ = new QPushButton(QStringLiteral("Aparcar"), this);
    park_button_->setEnabled(false);
    park_button_->setAccessibleName(QStringLiteral("Aparcar montura"));
    park_button_->setAccessibleDescription(
        QStringLiteral("Aparcado de montura no disponible hasta Fase 3/4 (libindi)"));
    park_button_->setToolTip(QStringLiteral("Aparcar montura (Fase 3/4, requiere libindi)"));

    // --- Botones manuales N/S/E/O en disposición de cruz ---
    const auto make_manual = [this](const QString& text, const QString& name, const QString& tip,
                                    camera::GuideDirection dir) {
        auto* button = new QPushButton(text, this);
        button->setAccessibleName(name);
        button->setAccessibleDescription(tip);
        button->setToolTip(tip);
        connect(button, &QPushButton::clicked, this, [this, dir] {
            emitPulse(dir, currentConfig().manual_pulse_ms);
        });
        return button;
    };
    north_button_ = make_manual(QStringLiteral("N"), QStringLiteral("Pulso Norte"),
                                QStringLiteral("Pulso manual hacia el Norte (Shift+↑)"),
                                camera::GuideDirection::North);
    south_button_ = make_manual(QStringLiteral("S"), QStringLiteral("Pulso Sur"),
                                QStringLiteral("Pulso manual hacia el Sur (Shift+↓)"),
                                camera::GuideDirection::South);
    east_button_ = make_manual(QStringLiteral("E"), QStringLiteral("Pulso Este"),
                               QStringLiteral("Pulso manual hacia el Este (Shift+→)"),
                               camera::GuideDirection::East);
    west_button_ = make_manual(QStringLiteral("O"), QStringLiteral("Pulso Oeste"),
                               QStringLiteral("Pulso manual hacia el Oeste (Shift+←)"),
                               camera::GuideDirection::West);

    auto* manual_grid = new QGridLayout;
    manual_grid->addWidget(north_button_, 0, 1);
    manual_grid->addWidget(west_button_, 1, 0);
    manual_grid->addWidget(east_button_, 1, 2);
    manual_grid->addWidget(south_button_, 2, 1);

    // --- Parámetros de guiado ---
    const auto make_double = [this](const QString& name, const QString& tip, double min, double max,
                                    double step, double value, int decimals,
                                    const QString& suffix) {
        auto* spin = new QDoubleSpinBox(this);
        spin->setRange(min, max);
        spin->setSingleStep(step);
        spin->setDecimals(decimals);
        spin->setValue(value);
        spin->setSuffix(suffix);
        spin->setAccessibleName(name);
        spin->setAccessibleDescription(tip);
        spin->setToolTip(tip);
        return spin;
    };
    aggressiveness_spin_ =
        make_double(QStringLiteral("Agresividad"),
                    QStringLiteral("Porcentaje de corrección aplicado (0-100)"), 0.0, 100.0, 5.0,
                    100.0, 0, QStringLiteral(" %"));
    dead_zone_spin_ =
        make_double(QStringLiteral("Zona muerta"),
                    QStringLiteral("Error en píxeles por debajo del cual no se pulsa"), 0.0, 20.0,
                    0.1, 0.5, 1, QStringLiteral(" px"));

    const auto make_int = [this](const QString& name, const QString& tip, int min, int max,
                                 int step, int value, const QString& suffix) {
        auto* spin = new QSpinBox(this);
        spin->setRange(min, max);
        spin->setSingleStep(step);
        spin->setValue(value);
        spin->setSuffix(suffix);
        spin->setAccessibleName(name);
        spin->setAccessibleDescription(tip);
        spin->setToolTip(tip);
        return spin;
    };
    max_pulse_spin_ =
        make_int(QStringLiteral("Pulso máximo"),
                 QStringLiteral("Duración máxima por pulso en milisegundos"), 10, 5000, 10, 500,
                 QStringLiteral(" ms"));
    interval_spin_ =
        make_int(QStringLiteral("Intervalo"),
                 QStringLiteral("Cadencia entre correcciones en milisegundos"),
                 static_cast<int>(kMinIntervalMs), static_cast<int>(kMaxIntervalMs), 100, 1000,
                 QStringLiteral(" ms"));
    manual_pulse_spin_ =
        make_int(QStringLiteral("Pulso manual"),
                 QStringLiteral("Duración del pulso manual y de calibración en milisegundos"), 10,
                 2000, 10, 200, QStringLiteral(" ms"));

    const auto make_row = [this](const QString& label_text, QWidget* field) {
        auto* label = new QLabel(label_text, this);
        label->setBuddy(field);
        auto* row = new QHBoxLayout;
        row->addWidget(label);
        row->addWidget(field, 1);
        return row;
    };

    // --- Layout ---
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(make_row(QStringLiteral("&Origen:"), origin_combo_));
    layout->addWidget(calibrate_button_);
    layout->addWidget(calib_label_);
    layout->addWidget(auto_button_);
    layout->addWidget(status_label_);
    layout->addLayout(manual_grid);
    layout->addWidget(park_button_);
    layout->addLayout(make_row(QStringLiteral("&Agresividad:"), aggressiveness_spin_));
    layout->addLayout(make_row(QStringLiteral("&Zona muerta:"), dead_zone_spin_));
    layout->addLayout(make_row(QStringLiteral("Pulso &máximo:"), max_pulse_spin_));
    layout->addLayout(make_row(QStringLiteral("&Intervalo:"), interval_spin_));
    layout->addLayout(make_row(QStringLiteral("Pulso ma&nual:"), manual_pulse_spin_));
    layout->addStretch(1);

    // --- Timers (máquina de estados de calibración y auto-guiado) ---
    calibrate_timer_ = new QTimer(this);
    calibrate_timer_->setInterval(kCalibTimerMs);
    connect(calibrate_timer_, &QTimer::timeout, this, [this] { onCalibTimer(); });

    auto_timer_ = new QTimer(this);
    auto_timer_->setInterval(static_cast<int>(core::GuiderConfig{}.pulse_interval_ms));
    connect(auto_timer_, &QTimer::timeout, this, [this] { onAutoTimer(); });

    // Si cambia el intervalo con el auto-guiado activo, reinicia el timer.
    connect(interval_spin_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int value) {
        if (auto_running_) {
            auto_timer_->start(std::max(static_cast<int>(kMinIntervalMs), value));
        }
    });

    // Conectar el combo tras fijar el índice inicial para no disparar el slot.
    connect(origin_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { onOriginChanged(); });

    // Orden lógico de tabulación.
    QWidget::setTabOrder(origin_combo_, calibrate_button_);
    QWidget::setTabOrder(calibrate_button_, auto_button_);
    QWidget::setTabOrder(auto_button_, north_button_);
    QWidget::setTabOrder(north_button_, west_button_);
    QWidget::setTabOrder(west_button_, east_button_);
    QWidget::setTabOrder(east_button_, south_button_);
    QWidget::setTabOrder(south_button_, park_button_);
    QWidget::setTabOrder(park_button_, aggressiveness_spin_);
    QWidget::setTabOrder(aggressiveness_spin_, dead_zone_spin_);
    QWidget::setTabOrder(dead_zone_spin_, max_pulse_spin_);
    QWidget::setTabOrder(max_pulse_spin_, interval_spin_);
    QWidget::setTabOrder(interval_spin_, manual_pulse_spin_);

    // Atajos directos de pulso manual: Shift + flechas (N arriba, S abajo, E
    // derecha, O izquierda). Contexto WidgetWithChildrenShortcut: solo se
    // activan cuando el foco está dentro de esta pestaña, evitando colisiones
    // con la navegación de los spin boxes y con los atajos globales (Espacio).
    const auto add_manual_shortcut = [this](int key, camera::GuideDirection dir) {
        auto* shortcut = new QShortcut(QKeySequence(Qt::SHIFT | key), this);
        shortcut->setContext(Qt::WidgetWithChildrenShortcut);
        connect(shortcut, &QShortcut::activated, this, [this, dir] {
            if (origin_ == core::GuideOrigin::Mock) {
                emitPulse(dir, currentConfig().manual_pulse_ms);
            }
        });
    };
    add_manual_shortcut(Qt::Key_Up, camera::GuideDirection::North);
    add_manual_shortcut(Qt::Key_Down, camera::GuideDirection::South);
    add_manual_shortcut(Qt::Key_Right, camera::GuideDirection::East);
    add_manual_shortcut(Qt::Key_Left, camera::GuideDirection::West);

    updateControlsEnabled();
}

void GuidePanel::setTheme(Theme /*theme*/) {
    // Sin dibujo propio con QPainter: los colores los aplica el QSS global.
}

void GuidePanel::addCentroid(const std::optional<core::Centroid>& centroid) {
    last_centroid_ = centroid;
}

void GuidePanel::setRoi(uint32_t width, uint32_t height) {
    roi_width_ = width;
    roi_height_ = height;
}

void GuidePanel::setOnPulse(std::function<void(camera::GuideDirection, uint32_t)> cb) {
    on_pulse_ = std::move(cb);
}

void GuidePanel::setOnOriginChanged(std::function<void(core::GuideOrigin)> cb) {
    on_origin_changed_ = std::move(cb);
}

void GuidePanel::setOnDriftEnabled(std::function<void(bool)> cb) {
    on_drift_enabled_ = std::move(cb);
}

void GuidePanel::setOriginAvailability(bool mock_enabled, bool st4_enabled, bool indi_enabled) {
    auto* model = qobject_cast<QStandardItemModel*>(origin_combo_->model());
    if (model == nullptr) {
        return;
    }
    const auto set_enabled = [model](int row, bool enabled) {
        if (QStandardItem* item = model->item(row); item != nullptr) {
            item->setFlags(enabled ? (Qt::ItemIsEnabled | Qt::ItemIsSelectable) : Qt::NoItemFlags);
        }
    };
    set_enabled(kOriginMockRow, mock_enabled);
    set_enabled(kOriginSt4Row, st4_enabled);
    set_enabled(kOriginIndiRow, indi_enabled);
    set_enabled(kOriginDisabledRow, true);
    if (!mock_enabled && origin_ == core::GuideOrigin::Mock) {
        origin_combo_->setCurrentIndex(kOriginDisabledRow);
    }
}

void GuidePanel::shutdown() {
    abortCalibration(QStringLiteral("cancelada al cerrar"));
    stopAutoguide();
    calibrate_timer_->stop();
    auto_timer_->stop();
    if (on_drift_enabled_) {
        on_drift_enabled_(true);
    }
}

void GuidePanel::onOriginChanged() {
    const auto origin = static_cast<core::GuideOrigin>(origin_combo_->currentData().toInt());
    if (origin == origin_) {
        return;
    }
    origin_ = origin;
    if (origin_ != core::GuideOrigin::Mock) {
        // Cambiar a Desactivado (o a un origen sin hardware) aborta cualquier
        // calibración o auto-guiado en curso y detiene los timers.
        abortCalibration(QStringLiteral("cancelada (origen desactivado)"));
        stopAutoguide();
    }
    updateControlsEnabled();
    updateMockDrift();
    if (on_origin_changed_) {
        on_origin_changed_(origin_);
    }
}

void GuidePanel::onAutoToggled(bool checked) {
    if (checked) {
        if (origin_ != core::GuideOrigin::Mock) {
            QSignalBlocker blocker(auto_button_);
            auto_button_->setChecked(false);
            return;
        }
        auto_running_ = true;
        auto_button_->setText(QStringLiteral("Desactivar auto-guiado"));
        auto_timer_->start(
            static_cast<int>(std::max(kMinIntervalMs, currentConfig().pulse_interval_ms)));
        updateMockDrift();
    } else {
        auto_running_ = false;
        auto_timer_->stop();
        auto_button_->setText(QStringLiteral("Activar auto-guiado"));
        updateMockDrift();
    }
}

void GuidePanel::startCalibration() {
    if (origin_ != core::GuideOrigin::Mock || calibrating_) {
        return;
    }
    if (!last_centroid_.has_value()) {
        calib_label_->setText(QStringLiteral("Calibración: sin señal de centroide"));
        return;
    }
    if (auto_running_) {
        stopAutoguide();
    }
    calibrating_ = true;
    calibration_ = {};
    calib_measurement_ = {};
    // calib_index_ = -1: esperando a fijar la línea base con la deriva ya
    // congelada y el preview refrescado (evita un delta contaminado por la
    // oscilación aleatoria previa a la congelación).
    calib_index_ = -1;
    calibrate_button_->setEnabled(false);
    updateMockDrift();
    calib_label_->setText(QStringLiteral("Calibración: midiendo E/O/N/S…"));
    calib_wait_ticks_ = kCalibWaitTicks;
    calibrate_timer_->start();
}

void GuidePanel::abortCalibration(const QString& reason) {
    if (!calibrating_) {
        return;
    }
    calibrating_ = false;
    calibrate_timer_->stop();
    calibration_ = {};
    calibrate_button_->setEnabled(origin_ == core::GuideOrigin::Mock);
    calib_label_->setText(QStringLiteral("Calibración: %1").arg(reason));
    updateMockDrift();
}

void GuidePanel::issueCalibPulse() {
    static constexpr camera::GuideDirection kDirs[4] = {
        camera::GuideDirection::East,
        camera::GuideDirection::West,
        camera::GuideDirection::North,
        camera::GuideDirection::South,
    };
    calib_pulse_ms_ = currentConfig().manual_pulse_ms;
    emitPulse(kDirs[calib_index_], calib_pulse_ms_);
    calib_wait_ticks_ = kCalibWaitTicks;
}

void GuidePanel::onCalibTimer() {
    if (!calibrating_) {
        calibrate_timer_->stop();
        return;
    }
    if (calib_wait_ticks_ > 0) {
        --calib_wait_ticks_;
        return;
    }
    if (!last_centroid_.has_value()) {
        abortCalibration(QStringLiteral("sin señal"));
        return;
    }
    if (calib_index_ < 0) {
        // Primera medición: fijar la línea base cuando la deriva ya está
        // congelada y el preview ha refrescado, y lanzar el primer pulso (Este).
        calib_last_ = {last_centroid_->x, last_centroid_->y};
        calib_index_ = 0;
        issueCalibPulse();
        return;
    }
    const core::GuideVector now{last_centroid_->x, last_centroid_->y};
    const core::GuideVector delta{now.x - calib_last_.x, now.y - calib_last_.y};
    calib_last_ = now;
    switch (calib_index_) {
        case 0:
            calib_measurement_.east = delta;
            calib_measurement_.east_ms = calib_pulse_ms_;
            break;
        case 1:
            calib_measurement_.west = delta;
            calib_measurement_.west_ms = calib_pulse_ms_;
            break;
        case 2:
            calib_measurement_.north = delta;
            calib_measurement_.north_ms = calib_pulse_ms_;
            break;
        case 3:
            calib_measurement_.south = delta;
            calib_measurement_.south_ms = calib_pulse_ms_;
            break;
        default:
            break;
    }
    if (calib_index_ < 3) {
        ++calib_index_;
        issueCalibPulse();
        return;
    }
    // Fin de la secuencia: derivar tasa y ángulo.
    calibrating_ = false;
    calibrate_timer_->stop();
    calibrate_button_->setEnabled(origin_ == core::GuideOrigin::Mock);
    updateMockDrift();
    const auto cal = core::calibrate_guider(calib_measurement_);
    if (cal.has_value()) {
        calibration_ = *cal;
        calib_label_->setText(QStringLiteral("Calibración: RA %1 px/s · DEC %2 px/s · θ %3°")
                                  .arg(cal->ra_rate_px_s, 0, 'f', 2)
                                  .arg(cal->dec_rate_px_s, 0, 'f', 2)
                                  .arg(cal->angle_deg, 0, 'f', 1));
    } else {
        calibration_ = {};
        calib_label_->setText(QStringLiteral("Calibración: fallida (sin respuesta)"));
    }
}

void GuidePanel::onAutoTimer() {
    if (!auto_running_ || origin_ != core::GuideOrigin::Mock) {
        return;
    }
    if (!last_centroid_.has_value() || roi_width_ == 0 || roi_height_ == 0) {
        status_label_->setText(QStringLiteral("Error: — px · Último pulso: — ms"));
        return;
    }
    const double target_x = static_cast<double>(roi_width_) * 0.5;
    const double target_y = static_cast<double>(roi_height_) * 0.5;
    const double err_x = last_centroid_->x - target_x;
    const double err_y = last_centroid_->y - target_y;

    const core::GuiderConfig cfg = currentConfig();
    const core::GuideCorrection corr =
        calibration_.valid ? core::compute_guide_correction(err_x, err_y, calibration_, cfg)
                           : core::compute_guide_correction_fallback(err_x, err_y, cfg);

    const int32_t ra_abs = (corr.ra_ms < 0) ? -corr.ra_ms : corr.ra_ms;
    const int32_t dec_abs = (corr.dec_ms < 0) ? -corr.dec_ms : corr.dec_ms;
    if (corr.ra_ms != 0) {
        emitPulse(corr.ra_ms > 0 ? camera::GuideDirection::East : camera::GuideDirection::West,
                  static_cast<uint32_t>(ra_abs));
    }
    if (corr.dec_ms != 0) {
        emitPulse(corr.dec_ms > 0 ? camera::GuideDirection::North : camera::GuideDirection::South,
                  static_cast<uint32_t>(dec_abs));
    }
    const uint32_t last_ms = static_cast<uint32_t>(std::max(ra_abs, dec_abs));
    status_label_->setText(QStringLiteral("Error: %1 px · Último pulso: %2 ms")
                               .arg(std::hypot(err_x, err_y), 0, 'f', 2)
                               .arg(last_ms));
}

void GuidePanel::stopAutoguide() {
    auto_running_ = false;
    auto_timer_->stop();
    if (auto_button_->isChecked()) {
        QSignalBlocker blocker(auto_button_);
        auto_button_->setChecked(false);
    }
    auto_button_->setText(QStringLiteral("Activar auto-guiado"));
    updateMockDrift();
}

void GuidePanel::updateControlsEnabled() {
    const bool mock = (origin_ == core::GuideOrigin::Mock);
    calibrate_button_->setEnabled(mock && !calibrating_);
    auto_button_->setEnabled(mock);
    north_button_->setEnabled(mock);
    south_button_->setEnabled(mock);
    east_button_->setEnabled(mock);
    west_button_->setEnabled(mock);
}

void GuidePanel::updateMockDrift() {
    if (on_drift_enabled_) {
        // Congela la oscilación simulada mientras se calibra o auto-guía, para
        // que el desplazamiento medido sea solo el provocado por los pulsos.
        on_drift_enabled_(!(calibrating_ || auto_running_));
    }
}

void GuidePanel::emitPulse(camera::GuideDirection dir, uint32_t ms) {
    if (ms == 0 || !on_pulse_) {
        return;
    }
    on_pulse_(dir, ms);
}

core::GuiderConfig GuidePanel::currentConfig() const {
    core::GuiderConfig cfg;
    cfg.aggressiveness_percent = aggressiveness_spin_->value();
    cfg.dead_zone_px = dead_zone_spin_->value();
    cfg.max_pulse_ms = static_cast<uint32_t>(std::max(1, max_pulse_spin_->value()));
    cfg.pulse_interval_ms =
        static_cast<uint32_t>(std::max(static_cast<int>(kMinIntervalMs), interval_spin_->value()));
    cfg.manual_pulse_ms = static_cast<uint32_t>(std::max(1, manual_pulse_spin_->value()));
    return cfg;
}

} // namespace planetcap::ui
