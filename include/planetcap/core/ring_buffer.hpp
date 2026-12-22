// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace planetcap::core {

struct FrameHeader {
    uint64_t sequence_id{0};
    int64_t timestamp_ns{0};
    uint32_t width{0};
    uint32_t height{0};
    uint32_t bytes_per_pixel{1};
};

// Ring Buffer SPSC (Single-Producer, Single-Consumer) pre-asignado.
// No realiza ninguna reserva dinámica de memoria durante try_push / try_pop.
class FrameRingBuffer {
public:
    FrameRingBuffer(std::size_t capacity_frames, std::size_t max_frame_bytes)
        : capacity_(capacity_frames + 1), // 1 slot extra para distinguir lleno de vacío
          max_frame_bytes_(max_frame_bytes),
          headers_(capacity_),
          storage_(capacity_ * max_frame_bytes) {}

    // Productor: reserva un slot para escribir un nuevo frame.
    // Devuelve false si el buffer está lleno (frame dropeado).
    bool try_push(const FrameHeader& header, std::span<const uint8_t> data) noexcept {
        if (data.size() > max_frame_bytes_) {
            return false;
        }

        const std::size_t write = write_index_.load(std::memory_order_relaxed);
        const std::size_t next = (write + 1) % capacity_;

        if (next == read_index_.load(std::memory_order_acquire)) {
            dropped_frames_.fetch_add(1, std::memory_order_relaxed);
            return false; // Buffer lleno
        }

        headers_[write] = header;
        uint8_t* dst = slot_ptr(write);
        std::copy_n(data.data(), data.size(), dst);

        write_index_.store(next, std::memory_order_release);
        return true;
    }

    // Consumidor: lee el frame más antiguo disponible.
    // Devuelve false si el buffer está vacío.
    bool try_pop(FrameHeader& out_header, std::span<uint8_t> out_data) noexcept {
        const std::size_t read = read_index_.load(std::memory_order_relaxed);

        if (read == write_index_.load(std::memory_order_acquire)) {
            return false; // Buffer vacío
        }

        out_header = headers_[read];
        const std::size_t copy_size = std::min(out_data.size(), max_frame_bytes_);
        const uint8_t* src = slot_ptr(read);
        std::copy_n(src, copy_size, out_data.data());

        read_index_.store((read + 1) % capacity_, std::memory_order_release);
        return true;
    }

    [[nodiscard]] std::size_t size() const noexcept {
        const std::size_t write = write_index_.load(std::memory_order_acquire);
        const std::size_t read = read_index_.load(std::memory_order_acquire);
        return (write >= read) ? (write - read) : (capacity_ - read + write);
    }

    [[nodiscard]] uint64_t dropped_frames() const noexcept {
        return dropped_frames_.load(std::memory_order_relaxed);
    }

    // Tamaño máximo de payload por slot. Fijo tras la construcción.
    [[nodiscard]] std::size_t max_frame_bytes() const noexcept { return max_frame_bytes_; }

    // Capacidad útil en frames (excluye el slot centinela interno). Fija tras
    // la construcción. Útil para calcular el % de ocupación (size()/capacity()).
    [[nodiscard]] std::size_t capacity() const noexcept { return capacity_ - 1; }

private:
    uint8_t* slot_ptr(std::size_t index) noexcept {
        return storage_.data() + (index * max_frame_bytes_);
    }

    const uint8_t* slot_ptr(std::size_t index) const noexcept {
        return storage_.data() + (index * max_frame_bytes_);
    }

    std::size_t capacity_;
    std::size_t max_frame_bytes_;
    std::vector<FrameHeader> headers_;
    std::vector<uint8_t> storage_;

    std::atomic<std::size_t> write_index_{0};
    std::atomic<std::size_t> read_index_{0};
    std::atomic<uint64_t> dropped_frames_{0};
};

} // namespace planetcap::core
