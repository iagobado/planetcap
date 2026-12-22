// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "planetcap/camera/icamera.hpp"
#include "planetcap/core/capture_engine.hpp"
#include "planetcap/core/capture_paths.hpp"
#include "planetcap/core/ring_buffer.hpp"
#include "planetcap/core/sequence.hpp"
#include "planetcap/core/ser_writer.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>

namespace planetcap::core {

// Estado global del SequenceRunner (sondeable desde otro hilo).
enum class SequenceState {
    Idle,       // Sin ejecutar todavía
    Running,    // Ejecutando la secuencia
    Completed,  // Todos los vídeos capturados
    Stopped,    // Abortado por stop_token
    Failed      // Error de validación, de cámara o de E/S
};

// Ejecuta una CaptureSequence de forma automática: para cada paso configura la
// cámara, genera la ruta en disco, abre un SerWriter, lanza el CaptureEngine y
// espera a que se cumpla el límite (frames o duración), con una pausa opcional
// entre vídeos.
//
// Precondiciones:
// - `camera`, `ring` y `engine` viven más que el runner.
// - `ring.max_frame_bytes()` cubre el frame de cada paso (se comprueba por paso).
//
// Concurrencia:
// - `run()` es bloqueante y debe ejecutarse en un único hilo (el de control).
//   Para abortarlo desde otro hilo, pasar un std::stop_token (p. ej. desde un
//   std::jthread + std::stop_source en el llamador).
// - Los getters numéricos/de estado usan std::atomic (release/acquire) y los
//   getters de texto se protegen con un std::mutex interno (plano de control,
//   no es el hot path). Pueden llamarse desde la UI mientras `run()` avanza.
// - Posee su propio SerWriter; no comparte el writer de la UI.
class SequenceRunner {
public:
    SequenceRunner(camera::ICamera& camera,
                   FrameRingBuffer& ring,
                   CaptureEngine& engine,
                   std::string base_dir = capture_base_dir(),
                   uint32_t poll_interval_ms = 10)
        : camera_(camera),
          ring_(ring),
          engine_(engine),
          base_dir_(std::move(base_dir)),
          poll_interval_ms_(poll_interval_ms) {}

    SequenceRunner(const SequenceRunner&) = delete;
    SequenceRunner& operator=(const SequenceRunner&) = delete;

    // Ejecuta toda la secuencia. Devuelve true solo si se completó entera.
    // Honra `stop_token` entre pasos y durante cada vídeo/pausa (parada ordenada:
    // detiene el engine y cierra el SER para no corromper la cabecera).
    bool run(const CaptureSequence& sequence, std::stop_token stop_token = {});

    [[nodiscard]] SequenceState state() const noexcept {
        return state_.load(std::memory_order_acquire);
    }
    [[nodiscard]] std::size_t current_step() const noexcept {
        return current_step_.load(std::memory_order_acquire);
    }
    [[nodiscard]] std::size_t total_steps() const noexcept {
        return total_steps_.load(std::memory_order_acquire);
    }
    [[nodiscard]] uint64_t current_frames_written() const noexcept {
        return current_frames_written_.load(std::memory_order_acquire);
    }
    [[nodiscard]] uint32_t current_elapsed_ms() const noexcept {
        return current_elapsed_ms_.load(std::memory_order_acquire);
    }
    [[nodiscard]] std::string last_output_path() const {
        std::lock_guard<std::mutex> lock(state_mu_);
        return last_output_path_;
    }
    [[nodiscard]] std::string error() const {
        std::lock_guard<std::mutex> lock(state_mu_);
        return error_;
    }
    [[nodiscard]] const std::string& base_dir() const noexcept { return base_dir_; }

private:
    enum class StepOutcome { Completed, Aborted, Failed };

    void set_error(std::string message);
    bool fail(std::string message);
    bool sleep_interruptible(uint32_t milliseconds, std::stop_token stop_token) const;
    StepOutcome run_step(const CaptureStep& step, std::size_t index,
                         std::stop_token stop_token);

    camera::ICamera& camera_;
    FrameRingBuffer& ring_;
    CaptureEngine& engine_;
    std::string base_dir_;
    uint32_t poll_interval_ms_;
    SerWriter ser_;

    mutable std::mutex state_mu_;
    std::string error_;
    std::string last_output_path_;

    std::atomic<SequenceState> state_{SequenceState::Idle};
    std::atomic<std::size_t> current_step_{0};
    std::atomic<std::size_t> total_steps_{0};
    std::atomic<uint64_t> current_frames_written_{0};
    std::atomic<uint32_t> current_elapsed_ms_{0};
};

inline void SequenceRunner::set_error(std::string message) {
    std::lock_guard<std::mutex> lock(state_mu_);
    error_ = std::move(message);
}

inline bool SequenceRunner::fail(std::string message) {
    set_error(std::move(message));
    state_.store(SequenceState::Failed, std::memory_order_release);
    return false;
}

inline bool SequenceRunner::sleep_interruptible(uint32_t milliseconds,
                                                std::stop_token stop_token) const {
    const auto end = std::chrono::steady_clock::now() +
                     std::chrono::milliseconds(milliseconds);
    const auto chunk =
        std::chrono::milliseconds(std::max<uint32_t>(poll_interval_ms_, 1));
    while (std::chrono::steady_clock::now() < end) {
        if (stop_token.stop_requested()) {
            return false;
        }
        std::this_thread::sleep_for(chunk);
    }
    return !stop_token.stop_requested();
}

inline SequenceRunner::StepOutcome SequenceRunner::run_step(
    const CaptureStep& step, std::size_t index, std::stop_token stop_token) {
    if (stop_token.stop_requested()) {
        return StepOutcome::Aborted;
    }

    const auto spec_opt = pixel_format_spec(step.pixel_format);
    if (!spec_opt.has_value()) {
        set_error("paso " + std::to_string(index) + ": pixel_format no soportado para SER");
        return StepOutcome::Failed;
    }
    const PixelFormatSpec spec = *spec_opt;

    // Comprobar que el frame cabe en el ring (sin desbordar size_t).
    const std::size_t width = step.roi.width;
    const std::size_t height = step.roi.height;
    const std::size_t bytes_per_row = width * spec.bytes_per_pixel;
    if (bytes_per_row == 0 || bytes_per_row > ring_.max_frame_bytes() ||
        height > ring_.max_frame_bytes() / bytes_per_row) {
        set_error("paso " + std::to_string(index) + ": el ROI excede el FrameRingBuffer");
        return StepOutcome::Failed;
    }

    // Aplicar la configuración de cámara del paso.
    if (!camera_.set_pixel_format(step.pixel_format)) {
        set_error("paso " + std::to_string(index) + ": set_pixel_format falló");
        return StepOutcome::Failed;
    }
    if (!camera_.set_roi(step.roi)) {
        set_error("paso " + std::to_string(index) + ": set_roi falló");
        return StepOutcome::Failed;
    }
    if (!camera_.set_exposure_us(step.exposure_us)) {
        set_error("paso " + std::to_string(index) + ": set_exposure_us falló");
        return StepOutcome::Failed;
    }
    if (!camera_.set_gain(step.gain)) {
        set_error("paso " + std::to_string(index) + ": set_gain falló");
        return StepOutcome::Failed;
    }

    // Ruta automática: {base}/{target}/{YYYY-MM-DD}/{target}_{HHMMSS}_{index:03d}.ser
    const auto now = std::chrono::system_clock::now();
    const std::string dir = build_output_dir(base_dir_, step.target, now);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        set_error("paso " + std::to_string(index) + ": no se pudo crear la carpeta " + dir);
        return StepOutcome::Failed;
    }
    const std::string path = build_output_path(base_dir_, step.target, index, now);
    {
        std::lock_guard<std::mutex> lock(state_mu_);
        last_output_path_ = path;
    }

    if (!ser_.open(path, step.roi.width, step.roi.height, spec.pixel_depth_bits,
                   spec.color_id, step.observer, step.instrument, step.telescope)) {
        set_error("paso " + std::to_string(index) + ": no se pudo abrir " + path);
        return StepOutcome::Failed;
    }
    engine_.set_writer(&ser_);

    if (!engine_.start(step.frame_limit)) {
        ser_.close();
        engine_.set_writer(nullptr);
        set_error("paso " + std::to_string(index) + ": CaptureEngine::start falló");
        return StepOutcome::Failed;
    }

    const auto step_start = std::chrono::steady_clock::now();
    StepOutcome outcome = StepOutcome::Completed;
    const auto poll = std::chrono::milliseconds(std::max<uint32_t>(poll_interval_ms_, 1));
    while (true) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - step_start);
        current_elapsed_ms_.store(static_cast<uint32_t>(elapsed.count()),
                                  std::memory_order_release);
        current_frames_written_.store(engine_.written_frames(),
                                      std::memory_order_release);

        if (stop_token.stop_requested()) {
            outcome = StepOutcome::Aborted;
            break;
        }
        if (step.frame_limit > 0 && !engine_.is_running()) {
            outcome = StepOutcome::Completed;
            break;
        }
        if (step.duration_ms > 0 &&
            elapsed.count() >= static_cast<long long>(step.duration_ms)) {
            outcome = StepOutcome::Completed;
            break;
        }
        std::this_thread::sleep_for(poll);
    }

    // Parada ordenada: drena el ring y cierra el SER (cabecera consistente).
    engine_.stop();
    ser_.close();
    engine_.set_writer(nullptr);
    current_frames_written_.store(engine_.written_frames(), std::memory_order_release);
    return outcome;
}

inline bool SequenceRunner::run(const CaptureSequence& sequence,
                                std::stop_token stop_token) {
    {
        std::lock_guard<std::mutex> lock(state_mu_);
        error_.clear();
        last_output_path_.clear();
    }
    total_steps_.store(sequence.size(), std::memory_order_release);
    current_step_.store(0, std::memory_order_release);
    current_frames_written_.store(0, std::memory_order_release);
    current_elapsed_ms_.store(0, std::memory_order_release);
    state_.store(SequenceState::Running, std::memory_order_release);

    if (const auto err = sequence.validate(); err.has_value()) {
        return fail(*err);
    }

    if (!camera_.is_open() && !camera_.open()) {
        return fail("no se pudo abrir la cámara");
    }
    if (!camera_.start_capture()) {
        return fail("no se pudo iniciar la captura de la cámara");
    }

    const auto& steps = sequence.steps();
    bool completed = true;
    for (std::size_t i = 0; i < steps.size(); ++i) {
        current_step_.store(i, std::memory_order_release);
        const StepOutcome outcome = run_step(steps[i], i, stop_token);
        if (outcome == StepOutcome::Failed) {
            completed = false;
            state_.store(SequenceState::Failed, std::memory_order_release);
            break;
        }
        if (outcome == StepOutcome::Aborted) {
            completed = false;
            state_.store(SequenceState::Stopped, std::memory_order_release);
            break;
        }
        // Pausa opcional entre un vídeo y el siguiente (no tras el último).
        if (i + 1 < steps.size() && sequence.pause_between_ms() > 0) {
            if (!sleep_interruptible(sequence.pause_between_ms(), stop_token)) {
                completed = false;
                state_.store(SequenceState::Stopped, std::memory_order_release);
                break;
            }
        }
    }

    camera_.stop_capture();

    if (completed) {
        current_step_.store(steps.size(), std::memory_order_release);
        state_.store(SequenceState::Completed, std::memory_order_release);
    }
    return completed;
}

} // namespace planetcap::core
