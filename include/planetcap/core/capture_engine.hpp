// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "planetcap/camera/icamera.hpp"
#include "planetcap/core/frame_writer.hpp"
#include "planetcap/core/preview_buffer.hpp"
#include "planetcap/core/ring_buffer.hpp"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <mutex>
#include <new>
#include <span>
#include <thread>
#include <vector>

namespace planetcap::core {

// Motor de captura SPSC: un hilo productor (ICamera::grab_frame → FrameRingBuffer)
// y un hilo consumidor (FrameRingBuffer → SerWriter).
//
// Precondiciones de start():
// - `camera` (el activo), `ring` y `writer` viven más que el motor.
// - camera.is_open() y el llamador ya invocó start_capture().
// - writer.is_open(). El llamador cierra el writer después de stop().
// - El ROI y el formato no cambian mientras el motor está en marcha.
// - ring.max_frame_bytes() cubre width * height * bytes_per_pixel.
// - Nadie más llama a grab_frame, try_push, try_pop, write_frame ni close
//   hasta que stop() haya retornado.
//
// Thread-safety:
// - start()/stop() se serializan entre sí y deben llamarse desde un hilo
//   que no sea el productor ni el consumidor.
// - El productor no toma mutex. Su bucle no reserva memoria (allocation-free):
//   los buffers se dimensionan en start(), antes de lanzar los hilos.
// - stop() es idempotente. Espera a que grab_frame retorne, une al productor
//   y deja que el consumidor vacíe el ring antes de retornar.
// - La cámara debe respetar grab_timeout_ms. Este motor no llama a stop_capture():
//   ICamera no garantiza que esa llamada sea segura frente a grab_frame.
class CaptureEngine {
public:
    CaptureEngine(camera::ICamera& camera,
                  FrameRingBuffer& ring,
                  IFrameWriter& writer,
                  uint32_t grab_timeout_ms = 100,
                  uint32_t idle_sleep_us = 200,
                  PreviewBuffer* preview = nullptr)
        : ring_(ring),
          preview_(preview),
          grab_timeout_ms_(grab_timeout_ms),
          idle_sleep_us_(idle_sleep_us) {
        camera_.store(&camera, std::memory_order_release);
        writer_.store(&writer, std::memory_order_release);
    }

    CaptureEngine(const CaptureEngine&) = delete;
    CaptureEngine& operator=(const CaptureEngine&) = delete;

    ~CaptureEngine() { stop(); }

    // Intercambia el escritor activo (p. ej. NullWriter ↔ SerWriter) de forma
    // segura sin std::mutex: el hilo consumidor lo observa con acquire en cada
    // frame. `writer` puede ser nullptr para capturar sin escribir (solo preview).
    // Debe llamarse desde el hilo de control; para abrir/cerrar el SER con
    // seguridad, hacerlo con el motor parado (stop() -> swap -> start()).
    void set_writer(IFrameWriter* writer) noexcept {
        writer_.store(writer, std::memory_order_release);
    }

    [[nodiscard]] IFrameWriter* writer() const noexcept {
        return writer_.load(std::memory_order_acquire);
    }

    // Intercambia la cámara activa (p. ej. al seleccionar otra cámara en la UI)
    // de forma segura sin std::mutex: el productor la observa con acquire.
    // Debe llamarse con el motor parado (stop() -> swap de cámara ->
    // set_camera() -> start()); la nueva cámara debe estar abierta/capturando y
    // su frame máximo debe caber en el ring y en scratch_.
    void set_camera(camera::ICamera* camera) noexcept {
        camera_.store(camera, std::memory_order_release);
    }

    [[nodiscard]] camera::ICamera* camera() const noexcept {
        return camera_.load(std::memory_order_acquire);
    }

    // Lanza los dos hilos. `max_frames == 0` no limita la captura.
    // Un frame cuenta para el límite cuando grab_frame lo entrega con tamaño válido,
    // aunque el ring lo dropee. Devuelve false si ya hay una sesión sin stop(),
    // si la cámara o el writer no están abiertos, o si no se puede reservar memoria.
    [[nodiscard]] bool start(uint64_t max_frames = 0) {
        std::lock_guard<std::mutex> lock(control_mu_);
        if (producer_.joinable() || consumer_.joinable()) {
            return false;
        }
        camera::ICamera* active_camera = camera_.load(std::memory_order_acquire);
        IFrameWriter* active_writer = writer_.load(std::memory_order_acquire);
        if (active_camera == nullptr || !active_camera->is_open() || ring_.max_frame_bytes() == 0) {
            return false;
        }
        if (active_writer != nullptr && !active_writer->is_open()) {
            return false;
        }

        try {
            scratch_.resize(ring_.max_frame_bytes());
            pop_.resize(ring_.max_frame_bytes());
        } catch (const std::bad_alloc&) {
            return false;
        }

        if (max_frames > 0 && active_writer != nullptr) {
            const uint64_t need = static_cast<uint64_t>(active_writer->frame_count()) + max_frames;
            if (need <= std::numeric_limits<uint32_t>::max()) {
                active_writer->reserve_frames(static_cast<uint32_t>(need));
            }
        }

        max_frames_ = max_frames;
        grabbed_frames_.store(0, std::memory_order_relaxed);
        written_frames_.store(0, std::memory_order_relaxed);
        grab_errors_.store(0, std::memory_order_relaxed);
        write_errors_.store(0, std::memory_order_relaxed);
        dropped_baseline_.store(ring_.dropped_frames(), std::memory_order_relaxed);
        producer_done_.store(false, std::memory_order_relaxed);
        consumer_done_.store(false, std::memory_order_release);
        running_.store(true, std::memory_order_release);

        try {
            producer_ = std::thread([this] { produce(); });
            consumer_ = std::thread([this] { consume(); });
        } catch (...) {
            running_.store(false, std::memory_order_release);
            if (producer_.joinable()) {
                producer_.join();
            } else {
                producer_done_.store(true, std::memory_order_release);
            }
            if (consumer_.joinable()) {
                consumer_.join();
            }
            consumer_done_.store(true, std::memory_order_release);
            return false;
        }

        return true;
    }

    // Detiene al productor, vacía el ring hacia el SER y une ambos hilos.
    void stop() {
        std::lock_guard<std::mutex> lock(control_mu_);
        running_.store(false, std::memory_order_release);
        if (producer_.joinable()) {
            producer_.join();
        }
        if (consumer_.joinable()) {
            consumer_.join();
        }
    }

    // True desde start() hasta que el consumidor ha terminado de vaciar el ring.
    // Tras un fin por max_frames sigue haciendo falta stop() para unir los hilos.
    [[nodiscard]] bool is_running() const noexcept {
        return !consumer_done_.load(std::memory_order_acquire);
    }

    [[nodiscard]] uint64_t grabbed_frames() const noexcept {
        return grabbed_frames_.load(std::memory_order_relaxed);
    }

    [[nodiscard]] uint64_t written_frames() const noexcept {
        return written_frames_.load(std::memory_order_relaxed);
    }

    [[nodiscard]] uint64_t grab_errors() const noexcept {
        return grab_errors_.load(std::memory_order_relaxed);
    }

    [[nodiscard]] uint64_t write_errors() const noexcept {
        return write_errors_.load(std::memory_order_relaxed);
    }

    // Frames dropeados por el ring durante la sesión actual (desde el último start()).
    [[nodiscard]] uint64_t dropped_frames() const noexcept {
        const uint64_t total = ring_.dropped_frames();
        const uint64_t baseline = dropped_baseline_.load(std::memory_order_relaxed);
        return (total >= baseline) ? (total - baseline) : 0;
    }

private:
    static std::size_t frame_payload_bytes(const FrameHeader& header) noexcept {
        const std::size_t width = header.width;
        const std::size_t height = header.height;
        const std::size_t bytes_per_pixel = header.bytes_per_pixel;
        if (width == 0 || height == 0 || bytes_per_pixel == 0) {
            return 0;
        }
        if (height > (std::numeric_limits<std::size_t>::max() / width)) {
            return 0;
        }
        const std::size_t pixels = width * height;
        if (bytes_per_pixel > (std::numeric_limits<std::size_t>::max() / pixels)) {
            return 0;
        }
        return pixels * bytes_per_pixel;
    }

    void idle_wait() const {
        if (idle_sleep_us_ == 0) {
            std::this_thread::yield();
            return;
        }
        std::this_thread::sleep_for(std::chrono::microseconds(idle_sleep_us_));
    }

    void produce() {
        FrameHeader header{};
        uint64_t accepted = 0;
        camera::ICamera* active_camera = camera_.load(std::memory_order_acquire);
        if (active_camera == nullptr) {
            running_.store(false, std::memory_order_release);
            producer_done_.store(true, std::memory_order_release);
            return;
        }

        while (running_.load(std::memory_order_acquire)) {
            if (!active_camera->grab_frame(header, scratch_, grab_timeout_ms_)) {
                continue;
            }

            const std::size_t nbytes = frame_payload_bytes(header);
            if (nbytes == 0 || nbytes > scratch_.size()) {
                grab_errors_.fetch_add(1, std::memory_order_relaxed);
                continue;
            }

            ring_.try_push(header, std::span<const uint8_t>(scratch_.data(), nbytes));
            grabbed_frames_.fetch_add(1, std::memory_order_relaxed);
            ++accepted;
            if (max_frames_ != 0 && accepted >= max_frames_) {
                break;
            }
        }

        running_.store(false, std::memory_order_release);
        producer_done_.store(true, std::memory_order_release);
    }

    void consume() {
        FrameHeader header{};

        while (true) {
            if (!ring_.try_pop(header, pop_)) {
                if (!producer_done_.load(std::memory_order_acquire)) {
                    idle_wait();
                    continue;
                }
                if (!ring_.try_pop(header, pop_)) {
                    break;
                }
            }

            const std::size_t nbytes = frame_payload_bytes(header);
            if (nbytes == 0 || nbytes > pop_.size()) {
                write_errors_.fetch_add(1, std::memory_order_relaxed);
                continue;
            }

            const std::span<const uint8_t> payload(pop_.data(), nbytes);
            if (preview_ != nullptr) {
                preview_->try_publish(header, payload);
            }
            IFrameWriter* active_writer = writer_.load(std::memory_order_acquire);
            if (active_writer == nullptr) {
                continue;
            }
            if (active_writer->write_frame(header, payload)) {
                written_frames_.fetch_add(1, std::memory_order_relaxed);
            } else {
                write_errors_.fetch_add(1, std::memory_order_relaxed);
            }
        }

        consumer_done_.store(true, std::memory_order_release);
    }

    std::atomic<camera::ICamera*> camera_{nullptr};
    FrameRingBuffer& ring_;
    std::atomic<IFrameWriter*> writer_{nullptr};
    PreviewBuffer* preview_;
    uint32_t grab_timeout_ms_;
    uint32_t idle_sleep_us_;
    uint64_t max_frames_{0};

    std::vector<uint8_t> scratch_;
    std::vector<uint8_t> pop_;

    std::atomic<bool> running_{false};
    std::atomic<bool> producer_done_{true};
    std::atomic<bool> consumer_done_{true};
    std::atomic<uint64_t> grabbed_frames_{0};
    std::atomic<uint64_t> written_frames_{0};
    std::atomic<uint64_t> grab_errors_{0};
    std::atomic<uint64_t> write_errors_{0};
    std::atomic<uint64_t> dropped_baseline_{0};

    std::thread producer_;
    std::thread consumer_;
    std::mutex control_mu_;
};

} // namespace planetcap::core
