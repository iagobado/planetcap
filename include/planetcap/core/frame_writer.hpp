// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "planetcap/core/ring_buffer.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace planetcap::core {

// Identificador de color/patrón de Bayer del formato SER (ver especificación SER v3).
enum class SerColorId : int32_t {
    Mono = 0,
    BayerRGGB = 8,
    BayerGRBG = 9,
    BayerGBRG = 10,
    BayerBGGR = 11,
    BayerCYYM = 16,
    BayerYCMY = 17,
    BayerYMCY = 18,
    BayerMYYC = 19,
    RGB = 100,
    BGR = 101
};

// Interfaz abstracta de un consumidor de frames (p. ej. escritor SER o un
// sumidero nulo). Permite que CaptureEngine no dependa de una implementación
// concreta y que se pueda intercambiar el destino en caliente (Rec/Stop).
//
// Contrato:
// - open() deja el destino listo para recibir frames; si ya estaba abierto,
//   reinicia su estado (frame_count).
// - write_frame() escribe/copía un frame. Lo invoca el hilo consumidor del
//   CaptureEngine; no debe ser thread-safe frente a close()/open().
// - close() libera recursos (p. ej. vuelca la cabecera SER) y es idempotente.
// - is_open()/frame_count() son observables sin bloquear.
//
// Thread-safety: las implementaciones NO son thread-safe entre sí; el
// propietario debe garantizar que solo un hilo llama a write_frame/close a la
// vez (en CaptureEngine, el hilo consumidor).
class IFrameWriter {
public:
    virtual ~IFrameWriter() = default;

    virtual bool open(const std::string& filepath,
                      uint32_t width,
                      uint32_t height,
                      uint32_t pixel_depth,
                      SerColorId color_id,
                      std::string_view observer = "PlanetCap",
                      std::string_view instrument = "",
                      std::string_view telescope = "") = 0;

    virtual bool write_frame(const FrameHeader& header, std::span<const uint8_t> data) = 0;

    virtual void close() = 0;

    [[nodiscard]] virtual bool is_open() const = 0;

    [[nodiscard]] virtual uint32_t frame_count() const = 0;

    // Opcional: reserva capacidad para evitar realocaciones dentro de
    // write_frame. Implementación por defecto: no-op.
    virtual void reserve_frames(uint32_t /*frame_count*/) {}
};

} // namespace planetcap::core
