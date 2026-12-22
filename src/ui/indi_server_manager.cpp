// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "indi_server_manager.hpp"

#include <QStandardPaths>

namespace planetcap::ui {

namespace {

constexpr int kStartTimeoutMs = 3000;
constexpr int kTerminateTimeoutMs = 2000;
constexpr int kKillTimeoutMs = 1000;

} // namespace

IndiServerManager::IndiServerManager() {
    process_.setProcessChannelMode(QProcess::MergedChannels);
    QObject::connect(&process_, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                     &process_, [this](int, QProcess::ExitStatus) { owns_server_ = false; });
}

IndiServerManager::~IndiServerManager() {
    stop();
}

bool IndiServerManager::start(const QStringList& drivers, QString* error) {
    last_error_.clear();
    const auto fail = [this, error](const QString& message) {
        last_error_ = message;
        if (error != nullptr) {
            *error = message;
        }
        return false;
    };

    if (isRunning()) {
        return true;
    }
    if (drivers.isEmpty()) {
        return fail(QStringLiteral("El perfil no define un driver INDI para indiserver"));
    }
    const QString program = QStandardPaths::findExecutable(QStringLiteral("indiserver"));
    if (program.isEmpty()) {
        return fail(QStringLiteral("indiserver no encontrado en PATH"));
    }

    process_.setProgram(program);
    process_.setArguments(drivers);
    process_.start();
    if (!process_.waitForStarted(kStartTimeoutMs)) {
        const QString message = QStringLiteral("No se pudo iniciar indiserver: %1")
                                    .arg(process_.errorString());
        process_.kill();
        owns_server_ = false;
        return fail(message);
    }
    owns_server_ = true;
    return true;
}

void IndiServerManager::stop() {
    // Nunca detener un indiserver externo que no hayamos lanzado nosotros.
    if (!owns_server_) {
        return;
    }
    if (process_.state() != QProcess::NotRunning) {
        process_.terminate();
        if (!process_.waitForFinished(kTerminateTimeoutMs)) {
            process_.kill();
            (void)process_.waitForFinished(kKillTimeoutMs);
        }
    }
    owns_server_ = false;
}

bool IndiServerManager::isRunning() const {
    return owns_server_ && process_.state() != QProcess::NotRunning;
}

bool IndiServerManager::ownsServer() const noexcept {
    return owns_server_;
}

QString IndiServerManager::lastError() const {
    return last_error_;
}

qint64 IndiServerManager::pid() const {
    return process_.processId();
}

} // namespace planetcap::ui
