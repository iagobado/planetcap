// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "planetcap/camera/icamera.hpp"
#include "planetcap/core/mount_guider.hpp"
#include "planetcap/core/mount_profile.hpp"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace planetcap::indi {

// Montura INDI sobre libindi: traduce los pulsos de guiado a
// `TELESCOPE_TIMED_GUIDE_NS` / `TELESCOPE_TIMED_GUIDE_WE` (PulseGuide) y el
// aparcado a `TELESCOPE_PARK` (PARK/UNPARK).
//
// Ciclo de vida:
// - connect() valida el perfil, crea el cliente INDI (subclase interna de
//   INDI::BaseClient) y lanza un std::jthread que ejecuta connectServer()
//   (bloqueante hasta el timeout de conexión, 2 s). El cliente detecta la
//   propiedad CONNECTION del dispositivo, envía CONNECT=On y espera a que el
//   driver defina las propiedades de guiado (el driver INDI no define
//   TELESCOPE_TIMED_GUIDE_*/TELESCOPE_PARK hasta estar conectado al hardware).
//   El estado se notifica por callback (Connecting desde el hilo llamante;
//   Connected/Disconnected desde el worker).
// - pulse()/park() no bloquean: comprueban el estado atómico, toman un mutex
//   interno y envían la propiedad INDI completa (ambos elementos del eje o
//   PARK/UNPARK) para que el driver no vea valores obsoletos del eje opuesto.
// - disconnect() y el destructor unen el worker ANTES de cerrar/destruir el
//   cliente INDI, de modo que cerrar la app durante un intento de conexión no
//   deja el worker tocando memoria liberada.
//
// Concurrencia: pulse()/park()/is_connected() pueden llamarse desde cualquier
// hilo (se usan desde el hilo GUI). connect()/disconnect() deben serializarse
// por el llamador (hilo GUI). El callback de estado NO se invoca con el mutex
// interno tomado, pero Connected/Disconnected llegan desde el hilo worker (o
// el lector de libindi si cae indiserver): la UI debe reenviarlos a su hilo
// con Qt::QueuedConnection.
//
// Nota: pulse()/park() reservan memoria (construyen la propiedad INDI); no son
// *allocation-free* ni se usan en el hot path de captura.
class IndiMountGuider final : public core::IMountGuider {
public:
    enum class ConnectionState { Disconnected, Connecting, Connected };
    using StateCallback = std::function<void(ConnectionState, const std::string&)>;

    IndiMountGuider();
    ~IndiMountGuider() override;

    IndiMountGuider(const IndiMountGuider&) = delete;
    IndiMountGuider& operator=(const IndiMountGuider&) = delete;
    IndiMountGuider(IndiMountGuider&&) = delete;
    IndiMountGuider& operator=(IndiMountGuider&&) = delete;

    // Inicia la conexión asíncrona. Devuelve false si el perfil no es válido o
    // si ya hay una conexión/intento en curso.
    bool connect(const core::MountProfile& profile, StateCallback on_state = {});

    // Desconecta y libera el cliente INDI. Si hay un intento de conexión en
    // curso, espera a que termine (acotado por el timeout de 2 s).
    void disconnect();

    [[nodiscard]] core::GuideOrigin origin() const noexcept override;
    bool pulse(camera::GuideDirection direction, uint32_t duration_ms) override;
    bool park() override;
    [[nodiscard]] bool is_connected() const noexcept override;
    [[nodiscard]] ConnectionState state() const noexcept;

    // Copia del último perfil usado (bajo mutex).
    [[nodiscard]] core::MountProfile profile() const;

private:
    // Cliente INDI concreto (definido en el .cpp): recibe las notificaciones de
    // propiedades en el hilo lector de libindi y coordina CONNECTION=Connect.
    class Client;

    void run_connect(std::stop_token st);
    void notify(ConnectionState state, const std::string& detail) const;
    // Invocado por Client desde el hilo lector si se pierde indiserver.
    void on_reader_disconnected(int exit_code);

    // Se declara client_ ANTES que worker_ para que, al destruir miembros, el
    // jthread se una primero (además el destructor lo une explícitamente).
    std::unique_ptr<Client> client_;
    mutable std::mutex mu_;
    core::MountProfile profile_;
    StateCallback on_state_;
    std::atomic<bool> connected_{false};
    std::atomic<int> state_{static_cast<int>(ConnectionState::Disconnected)};
    std::jthread worker_;
};

} // namespace planetcap::indi
