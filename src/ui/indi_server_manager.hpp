// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include <QProcess>
#include <QString>
#include <QStringList>

namespace planetcap::ui {

// Gestiona un proceso indiserver lanzado por PlanetCap.
//
// Regla clave: solo se detiene el indiserver que ha arrancado esta clase
// (`owns_server_`). Si el usuario conecta a un indiserver externo (lanzado a
// mano o por systemd), stop()/el destructor no lo tocan.
//
// Uso: hilo GUI. start() busca `indiserver` en PATH y espera a que arranque
// (waitForStarted, acotado); stop() termina con SIGTERM y, si no responde en
// 2 s, con SIGKILL. No es thread-safe.
class IndiServerManager {
public:
    IndiServerManager();
    ~IndiServerManager();

    IndiServerManager(const IndiServerManager&) = delete;
    IndiServerManager& operator=(const IndiServerManager&) = delete;

    // Lanza `indiserver <drivers...>`. Devuelve false si no se encuentra el
    // binario, si no hay driver o si el proceso no arranca; en ese caso
    // `error` (si no es nulo) recibe el motivo.
    bool start(const QStringList& drivers, QString* error = nullptr);

    // Detiene el indiserver lanzado por PlanetCap (nunca uno externo).
    void stop();

    [[nodiscard]] bool isRunning() const;
    [[nodiscard]] bool ownsServer() const noexcept;
    [[nodiscard]] QString lastError() const;
    [[nodiscard]] qint64 pid() const;

private:
    QProcess process_;
    bool owns_server_{false};
    QString last_error_;
};

} // namespace planetcap::ui
