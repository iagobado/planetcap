// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "planetcap/core/ring_buffer.hpp"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace planetcap::core {

// Buffer de "último frame" (latest-wins) para vista previa, de doble slot.
//
// - Productor (hilo consumidor del CaptureEngine): try_publish() copia el frame
//   a un slot libre. Nunca bloquea: si no hay slot libre descarta la
//   actualización y devuelve false.
// - Lector (hilo GUI): try_read() copia el último frame completo a su buffer.
//   Si el slot publicado está siendo reescrito, devuelve false (el lector
//   conserva el frame anterior).
//
// Cada slot se accede únicamente tras adquirir su flag `busy` mediante CAS, de
// modo que productor y lector nunca tocan el mismo slot a la vez: no hay data
// races pese a no usar std::mutex.
//
// Thread-safety: SPSC (un solo productor y un solo lector concurrentes).
// Allocation-free: no reserva memoria después del constructor.
class PreviewBuffer {
public:
    explicit PreviewBuffer(std::size_t max_frame_bytes)
        : max_frame_bytes_(max_frame_bytes),
          headers_{},
          sizes_{0, 0},
          storage_(2 * max_frame_bytes) {}

    [[nodiscard]] std::size_t max_frame_bytes() const noexcept { return max_frame_bytes_; }

    // Publica el frame como el más reciente. Devuelve false si el frame no cabe
    // o si no existe un slot libre.
    bool try_publish(const FrameHeader& header, std::span<const uint8_t> data) noexcept {
        if (data.size() > max_frame_bytes_) {
            return false;
        }

        std::size_t slot = 0;
        if (!claim_write_slot(slot)) {
            return false;
        }

        headers_[slot] = header;
        sizes_[slot] = data.size();
        std::copy_n(data.data(), data.size(), slot_ptr(slot));

        // Liberar el slot (release) y publicarlo como el más reciente.
        busy_[slot].store(false, std::memory_order_release);
        published_.store(slot, std::memory_order_release);
        return true;
    }

    // Copia el último frame publicado a `out_data`.
    // Devuelve false si no hay ningún frame publicado, si el slot está siendo
    // escrito por el productor o si `out_data` es demasiado pequeño.
    bool try_read(FrameHeader& out_header, std::span<uint8_t> out_data) noexcept {
        const std::size_t slot = published_.load(std::memory_order_acquire);
        if (slot == kNoSlot) {
            return false;
        }

        bool expected = false;
        if (!busy_[slot].compare_exchange_strong(expected, true, std::memory_order_acquire)) {
            return false; // El productor está reescribiendo este slot.
        }

        out_header = headers_[slot];
        const std::size_t nbytes = sizes_[slot];
        const bool fits = out_data.size() >= nbytes;
        if (fits) {
            std::copy_n(slot_ptr(slot), nbytes, out_data.data());
        }

        busy_[slot].store(false, std::memory_order_release);
        return fits;
    }

private:
    static constexpr std::size_t kNoSlot = std::numeric_limits<std::size_t>::max();

    bool claim_write_slot(std::size_t& out_slot) noexcept {
        // Preferir el slot distinto del publicado para minimizar colisiones con el lector.
        const std::size_t current = published_.load(std::memory_order_relaxed);
        const std::size_t first = (current == 0) ? 1 : 0;
        if (try_claim(first)) {
            out_slot = first;
            return true;
        }
        const std::size_t second = 1 - first;
        if (try_claim(second)) {
            out_slot = second;
            return true;
        }
        return false;
    }

    bool try_claim(std::size_t slot) noexcept {
        bool expected = false;
        return busy_[slot].compare_exchange_strong(expected, true, std::memory_order_acquire);
    }

    uint8_t* slot_ptr(std::size_t index) noexcept {
        return storage_.data() + (index * max_frame_bytes_);
    }

    const uint8_t* slot_ptr(std::size_t index) const noexcept {
        return storage_.data() + (index * max_frame_bytes_);
    }

    std::size_t max_frame_bytes_;
    FrameHeader headers_[2];
    std::size_t sizes_[2];
    std::vector<uint8_t> storage_; // 2 * max_frame_bytes_
    std::atomic<bool> busy_[2]{};
    std::atomic<std::size_t> published_{kNoSlot};
};

} // namespace planetcap::core
