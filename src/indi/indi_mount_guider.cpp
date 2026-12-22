// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "indi_mount_guider.hpp"

#include <baseclient.h>
#include <basedevice.h>
#include <indipropertynumber.h>
#include <indipropertyswitch.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <utility>

namespace planetcap::indi {

namespace {

constexpr uint32_t kConnectTimeoutSeconds = 2;
// Espera máxima a que el driver confirme CONNECTION=Ok y defina las
// propiedades de guiado (el EQMod real tarda en abrir el puerto serie).
constexpr uint32_t kDeviceConnectTimeoutMs = 6000;
constexpr double kMaxGuideMs = 60000.0; // límite de TIMED_GUIDE_* en indiguiderinterface

} // namespace

// Cliente INDI concreto: las notificaciones (newProperty/updateProperty/
// serverDisconnected) llegan desde el hilo lector de libindi.
//
// Los drivers INDI (Telescope base) solo definen TELESCOPE_PARK y
// TELESCOPE_TIMED_GUIDE_* cuando su propiedad CONNECTION está en Connect, así
// que al descubrir el dispositivo se envía CONNECTION=Connect y se espera a
// que el driver lo confirme (CONNECTION en estado Ok) y defina las propiedades
// de guiado.
class IndiMountGuider::Client final : public INDI::BaseClient {
public:
    explicit Client(IndiMountGuider& owner) : owner_(owner) {}

    // Llama el worker tras connectServer(): espera a que el dispositivo esté
    // conectado y las propiedades de guiado definidas.
    bool wait_ready(std::stop_token st, uint32_t timeout_ms, std::string& error_out) {
        std::unique_lock<std::mutex> lock(wait_mu_);
        const auto deadline =
            std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
        while (!ready_) {
            if (failed_) {
                error_out = error_;
                return false;
            }
            if (st.stop_requested()) {
                return false;
            }
            if (std::chrono::steady_clock::now() >= deadline) {
                return false;
            }
            wait_cv_.wait_for(lock, std::chrono::milliseconds(50));
        }
        return true;
    }

    [[nodiscard]] bool has_park_property() const noexcept {
        return has_park_.load(std::memory_order_acquire);
    }

protected:
    void newProperty(INDI::Property property) override {
        if (!matches_device(property) || property.getName() == nullptr) {
            return;
        }
        const std::string name = property.getName();
        if (name == "CONNECTION") {
            request_connection();
            return;
        }
        if (name == "TELESCOPE_PARK") {
            has_park_.store(true, std::memory_order_release);
            return;
        }
        if (name == "TELESCOPE_TIMED_GUIDE_NS" || name == "TELESCOPE_TIMED_GUIDE_WE") {
            has_guide_.store(true, std::memory_order_release);
            signal_if_ready();
        }
    }

    void updateProperty(INDI::Property property) override {
        if (!matches_device(property) || property.getType() != INDI_SWITCH ||
            property.getName() == nullptr) {
            return;
        }
        if (std::string(property.getName()) != "CONNECTION") {
            return;
        }
        INDI::PropertySwitch sw(property);
        if (!sw.isValid()) {
            return;
        }
        const auto* connect = sw.findWidgetByName("CONNECT");
        if (connect == nullptr) {
            return;
        }
        if (sw.getState() == IPS_ALERT) {
            fail("El driver INDI no pudo conectar el dispositivo (CONNECTION en estado Alert)");
            return;
        }
        if (connect->getState() == ISS_ON && sw.getState() == IPS_OK) {
            connection_ok_ = true;
            signal_if_ready();
        }
    }

    void serverDisconnected(int exit_code) override {
        if (exit_code != 0) {
            fail("Conexión con indiserver perdida");
        }
        owner_.on_reader_disconnected(exit_code);
    }

private:
    [[nodiscard]] bool matches_device(const INDI::Property& property) const {
        const char* dev = property.getDeviceName();
        return dev != nullptr && owner_.profile_.device == dev;
    }

    void request_connection() {
        if (requested_.exchange(true, std::memory_order_acq_rel)) {
            return;
        }
        // Propiedad CONNECTION construida desde cero (elementos CONNECT y
        // DISCONNECT) para no depender del orden de parseo del XML.
        INDI::PropertySwitch sw(2);
        sw.fill(owner_.profile_.device.c_str(), "CONNECTION", "Connection", "Main Control", IP_RW,
                ISR_1OFMANY, 60, IPS_IDLE);
        sw[0].setName("CONNECT");
        sw[0].setLabel("Connect");
        sw[0].setState(ISS_ON);
        sw[1].setName("DISCONNECT");
        sw[1].setLabel("Disconnect");
        sw[1].setState(ISS_OFF);
        sendNewSwitch(sw);
    }

    void fail(const std::string& message) {
        {
            std::lock_guard<std::mutex> lock(wait_mu_);
            failed_ = true;
            if (error_.empty()) {
                error_ = message;
            }
        }
        wait_cv_.notify_all();
    }

    void signal_if_ready() {
        if (!connection_ok_ || !has_guide_.load(std::memory_order_acquire)) {
            return;
        }
        {
            std::lock_guard<std::mutex> lock(wait_mu_);
            ready_ = true;
        }
        wait_cv_.notify_all();
    }

    IndiMountGuider& owner_;
    std::mutex wait_mu_;
    std::condition_variable wait_cv_;
    bool ready_{false};
    bool failed_{false};
    bool connection_ok_{false};
    std::string error_;
    // Atómicos: has_park_ lo lee park() desde el hilo GUI.
    std::atomic<bool> requested_{false};
    std::atomic<bool> has_guide_{false};
    std::atomic<bool> has_park_{false};
};

IndiMountGuider::IndiMountGuider() = default;

IndiMountGuider::~IndiMountGuider() {
    // Unir el worker ANTES de destruir el cliente INDI: si la app se cierra
    // durante connectServer(), el hilo debe terminar antes de liberar client_.
    if (worker_.joinable()) {
        worker_.request_stop();
        worker_.join();
    }
    connected_.store(false, std::memory_order_release);
    if (client_ != nullptr) {
        if (client_->isServerConnected()) {
            (void)client_->disconnectServer();
        }
        client_.reset();
    }
}

bool IndiMountGuider::connect(const core::MountProfile& profile, StateCallback on_state) {
    if (!core::valid_mount_profile(profile)) {
        return false;
    }
    int expected = static_cast<int>(ConnectionState::Disconnected);
    if (!state_.compare_exchange_strong(expected, static_cast<int>(ConnectionState::Connecting),
                                        std::memory_order_acq_rel)) {
        return false;
    }
    // Recoger un worker anterior ya terminado (estado era Disconnected).
    if (worker_.joinable()) {
        worker_.join();
    }
    {
        std::lock_guard<std::mutex> lock(mu_);
        profile_ = profile;
        on_state_ = std::move(on_state);
        client_ = std::make_unique<Client>(*this);
        client_->setServer(profile_.host.c_str(), static_cast<unsigned int>(profile_.port));
        client_->setConnectionTimeout(kConnectTimeoutSeconds, 0);
        client_->watchDevice(profile_.device.c_str());
    }
    notify(ConnectionState::Connecting, std::string{});
    worker_ = std::jthread([this](std::stop_token st) { run_connect(st); });
    return true;
}

void IndiMountGuider::disconnect() {
    if (worker_.joinable()) {
        worker_.request_stop();
        worker_.join();
    }
    const int previous =
        state_.exchange(static_cast<int>(ConnectionState::Disconnected), std::memory_order_acq_rel);
    connected_.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (client_ != nullptr) {
            if (client_->isServerConnected()) {
                (void)client_->disconnectServer();
            }
            client_.reset();
        }
    }
    if (previous == static_cast<int>(ConnectionState::Connecting) ||
        previous == static_cast<int>(ConnectionState::Connected)) {
        notify(ConnectionState::Disconnected, std::string{});
    }
}

void IndiMountGuider::run_connect(std::stop_token st) {
    Client* client = nullptr;
    {
        std::lock_guard<std::mutex> lock(mu_);
        client = client_.get();
    }

    const bool ok = (client != nullptr) && client->connectServer();

    if (st.stop_requested()) {
        // Cierre/desconexión durante el intento: no notificar (disconnect()
        // avisará desde el hilo llamante).
        if (ok && client != nullptr) {
            (void)client->disconnectServer();
        }
        connected_.store(false, std::memory_order_release);
        state_.store(static_cast<int>(ConnectionState::Disconnected), std::memory_order_release);
        return;
    }

    if (!ok) {
        connected_.store(false, std::memory_order_release);
        state_.store(static_cast<int>(ConnectionState::Disconnected), std::memory_order_release);
        notify(ConnectionState::Disconnected, "No se pudo conectar con el servidor INDI");
        return;
    }

    // connectServer() solo abre el TCP con indiserver: esperar a que el driver
    // acepte CONNECTION=Connect y defina las propiedades de guiado.
    std::string wait_error;
    const bool ready = client->wait_ready(st, kDeviceConnectTimeoutMs, wait_error);
    if (st.stop_requested() || !ready) {
        if (!st.stop_requested() && client->isServerConnected()) {
            (void)client->disconnectServer();
        }
        connected_.store(false, std::memory_order_release);
        state_.store(static_cast<int>(ConnectionState::Disconnected), std::memory_order_release);
        if (!st.stop_requested()) {
            if (wait_error.empty()) {
                wait_error = "No se pudo conectar el dispositivo INDI '" + profile().device +
                             "' (¿driver arrancado y accesible?)";
            }
            notify(ConnectionState::Disconnected, wait_error);
        }
        return;
    }

    connected_.store(true, std::memory_order_release);
    state_.store(static_cast<int>(ConnectionState::Connected), std::memory_order_release);
    notify(ConnectionState::Connected, std::string{});
}

void IndiMountGuider::on_reader_disconnected(int exit_code) {
    connected_.store(false, std::memory_order_release);
    state_.store(static_cast<int>(ConnectionState::Disconnected), std::memory_order_release);
    if (exit_code == 0) {
        return; // desconexión solicitada por nosotros (disconnect/destructor)
    }
    // Servidor caído: notificar sin bloquear (try_lock); si disconnect() tiene
    // el mutex en ese instante, se omite el aviso (la UI ya está desconectando).
    StateCallback cb;
    {
        std::unique_lock<std::mutex> lock(mu_, std::try_to_lock);
        if (!lock.owns_lock()) {
            return;
        }
        cb = on_state_;
    }
    if (cb) {
        cb(ConnectionState::Disconnected, "Conexión con indiserver perdida");
    }
}

void IndiMountGuider::notify(ConnectionState state, const std::string& detail) const {
    StateCallback cb;
    {
        std::lock_guard<std::mutex> lock(mu_);
        cb = on_state_;
    }
    if (cb) {
        cb(state, detail);
    }
}

core::GuideOrigin IndiMountGuider::origin() const noexcept {
    return core::GuideOrigin::Indi;
}

bool IndiMountGuider::pulse(camera::GuideDirection direction, uint32_t duration_ms) {
    if (duration_ms == 0 || !connected_.load(std::memory_order_acquire)) {
        return false;
    }
    const double ms = std::min(static_cast<double>(duration_ms), kMaxGuideMs);

    bool ns_axis = false;
    bool first_element = false; // true = N (eje NS) u O (eje WE)
    switch (direction) {
        case camera::GuideDirection::North:
            ns_axis = true;
            first_element = true;
            break;
        case camera::GuideDirection::South:
            ns_axis = true;
            first_element = false;
            break;
        case camera::GuideDirection::West:
            ns_axis = false;
            first_element = true;
            break;
        case camera::GuideDirection::East:
            ns_axis = false;
            first_element = false;
            break;
    }

    std::lock_guard<std::mutex> lock(mu_);
    if (client_ == nullptr || !client_->isServerConnected()) {
        connected_.store(false, std::memory_order_release);
        state_.store(static_cast<int>(ConnectionState::Disconnected), std::memory_order_release);
        return false;
    }

    INDI::PropertyNumber prop(2);
    if (ns_axis) {
        prop.fill(profile_.device.c_str(), "TELESCOPE_TIMED_GUIDE_NS", "Guide N/S", "Guide", IP_RW,
                  0, IPS_IDLE);
        prop[0].setName("TIMED_GUIDE_N");
        prop[0].setLabel("North (ms)");
        prop[1].setName("TIMED_GUIDE_S");
        prop[1].setLabel("South (ms)");
    } else {
        prop.fill(profile_.device.c_str(), "TELESCOPE_TIMED_GUIDE_WE", "Guide E/W", "Guide", IP_RW,
                  0, IPS_IDLE);
        prop[0].setName("TIMED_GUIDE_W");
        prop[0].setLabel("West (ms)");
        prop[1].setName("TIMED_GUIDE_E");
        prop[1].setLabel("East (ms)");
    }
    for (int i = 0; i < 2; ++i) {
        prop[i].setFormat("%.0f");
        prop[i].setMin(0.0);
        prop[i].setMax(kMaxGuideMs);
        prop[i].setStep(10.0);
        prop[i].setValue(0.0);
    }
    prop[first_element ? 0 : 1].setValue(ms);
    client_->sendNewNumber(prop);
    return true;
}

bool IndiMountGuider::park() {
    if (!connected_.load(std::memory_order_acquire)) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mu_);
    if (client_ == nullptr || !client_->isServerConnected()) {
        connected_.store(false, std::memory_order_release);
        state_.store(static_cast<int>(ConnectionState::Disconnected), std::memory_order_release);
        return false;
    }
    // El driver puede no exponer TELESCOPE_PARK (montura sin aparcado).
    if (!client_->has_park_property()) {
        return false;
    }

    INDI::PropertySwitch prop(2);
    prop.fill(profile_.device.c_str(), "TELESCOPE_PARK", "Parking", "Main Control", IP_RW,
              ISR_1OFMANY, 0, IPS_IDLE);
    prop[0].setName("PARK");
    prop[0].setLabel("Park(ed)");
    prop[0].setState(ISS_ON);
    prop[1].setName("UNPARK");
    prop[1].setLabel("UnPark(ed)");
    prop[1].setState(ISS_OFF);
    client_->sendNewSwitch(prop);
    return true;
}

bool IndiMountGuider::is_connected() const noexcept {
    return connected_.load(std::memory_order_acquire);
}

IndiMountGuider::ConnectionState IndiMountGuider::state() const noexcept {
    return static_cast<ConnectionState>(state_.load(std::memory_order_acquire));
}

core::MountProfile IndiMountGuider::profile() const {
    std::lock_guard<std::mutex> lock(mu_);
    return profile_;
}

} // namespace planetcap::indi
