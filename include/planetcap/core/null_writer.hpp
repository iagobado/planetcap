// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "planetcap/core/frame_writer.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace planetcap::core {

// Escritor nulo: implementación de IFrameWriter que descarta los frames sin
// realizar E/S. Se usa para previsualizar sin grabar y en tests.
//
// Thread-safety: no es thread-safe; igual que cualquier IFrameWriter debe ser
// invocado por un único hilo (el consumidor del CaptureEngine).
// Allocation-free: write_frame/close no reservan memoria.
class NullWriter final : public IFrameWriter {
public:
    NullWriter() = default;

    // Arranca abierto para poder usarse sin llamar a open() (preview sin grabación).
    bool open(const std::string& /*filepath*/,
              uint32_t /*width*/,
              uint32_t /*height*/,
              uint32_t /*pixel_depth*/,
              SerColorId /*color_id*/,
              std::string_view /*observer*/ = "PlanetCap",
              std::string_view /*instrument*/ = "",
              std::string_view /*telescope*/ = "") override {
        is_open_ = true;
        frame_count_ = 0;
        return true;
    }

    bool write_frame(const FrameHeader& /*header*/,
                     std::span<const uint8_t> /*data*/) override {
        if (!is_open_) {
            return false;
        }
        ++frame_count_;
        return true;
    }

    void close() override { is_open_ = false; }

    [[nodiscard]] bool is_open() const noexcept override { return is_open_; }

    [[nodiscard]] uint32_t frame_count() const noexcept override { return frame_count_; }

private:
    bool is_open_{true};
    uint32_t frame_count_{0};
};

} // namespace planetcap::core
