// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "asi_st4_guider.hpp"

#include "asi_camera.hpp"

#include <ASICamera2.h>

#include <chrono>

namespace planetcap::asi {

namespace {

ASI_GUIDE_DIRECTION to_sdk_guide_direction(camera::GuideDirection direction) noexcept {
    switch (to_asi_guide_direction(direction)) {
        case AsiGuideDir::North:
            return ASI_GUIDE_NORTH;
        case AsiGuideDir::South:
            return ASI_GUIDE_SOUTH;
        case AsiGuideDir::East:
            return ASI_GUIDE_EAST;
        case AsiGuideDir::West:
            return ASI_GUIDE_WEST;
    }
    return ASI_GUIDE_NORTH;
}

} // namespace

AsiSt4Guider::AsiSt4Guider(int camera_id) : camera_id_(camera_id) {
    worker_ = std::jthread([this](std::stop_token st) { run(st); });
    ready_.store(true, std::memory_order_release);
}

AsiSt4Guider::~AsiSt4Guider() {
    ready_.store(false, std::memory_order_release);
    worker_.request_stop();
    {
        std::lock_guard<std::mutex> lock(mu_);
    }
    cv_.notify_all();
    {
        std::lock_guard<std::mutex> lock(stop_mu_);
    }
    stop_cv_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
}

bool AsiSt4Guider::pulse(camera::GuideDirection direction, uint32_t duration_ms) {
    if (duration_ms == 0 || !ready_.load(std::memory_order_acquire)) {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (count_ >= kMaxQueuedPulses) {
            dropped_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        queue_[(head_ + count_) % kMaxQueuedPulses] = Pulse{direction, duration_ms};
        ++count_;
    }
    cv_.notify_one();
    return true;
}

bool AsiSt4Guider::is_connected() const noexcept {
    return ready_.load(std::memory_order_acquire);
}

void AsiSt4Guider::run(std::stop_token st) {
    while (true) {
        Pulse pulse{};
        {
            std::unique_lock<std::mutex> lock(mu_);
            cv_.wait(lock, [&] { return st.stop_requested() || count_ > 0; });
            if (st.stop_requested()) {
                return;
            }
            pulse = queue_[head_];
            head_ = (head_ + 1) % kMaxQueuedPulses;
            --count_;
        }

        const ASI_GUIDE_DIRECTION dir = to_sdk_guide_direction(pulse.direction);
        if (ASIPulseGuideOn(camera_id_, dir) != ASI_SUCCESS) {
            dropped_.fetch_add(1, std::memory_order_relaxed);
            continue;
        }
        // Espera cancelable: al cerrar la app no se espera la duración completa
        // del pulso, pero SIEMPRE se envía el Off para no dejar la línea activa.
        {
            std::unique_lock<std::mutex> lock(stop_mu_);
            (void)stop_cv_.wait_for(lock, std::chrono::milliseconds(pulse.duration_ms),
                                    [&] { return st.stop_requested(); });
        }
        (void)ASIPulseGuideOff(camera_id_, dir);
        if (st.stop_requested()) {
            return;
        }
    }
}

} // namespace planetcap::asi
