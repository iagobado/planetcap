#pragma once

#include "planetcap/core/ring_buffer.hpp"
#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace planetcap::core {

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

class SerWriter {
public:
    SerWriter() = default;
    ~SerWriter() { close(); }

    SerWriter(const SerWriter&) = delete;
    SerWriter& operator=(const SerWriter&) = delete;

    // Abre el archivo SER y reserva los 178 bytes de cabecera inicial
    bool open(const std::string& filepath,
              uint32_t width,
              uint32_t height,
              uint32_t pixel_depth,
              SerColorId color_id,
              std::string_view observer = "PlanetCap",
              std::string_view instrument = "",
              std::string_view telescope = "") {
        close();

        file_.open(filepath, std::ios::binary | std::ios::out | std::ios::trunc);
        if (!file_.is_open()) {
            return false;
        }

        width_ = width;
        height_ = height;
        pixel_depth_ = pixel_depth;
        color_id_ = color_id;
        frame_count_ = 0;
        timestamps_.clear();
        observer_ = observer;
        instrument_ = instrument;
        telescope_ = telescope;

        // Escribir cabecera provisional de 178 bytes
        if (!write_header()) {
            close();
            return false;
        }

        is_open_ = true;
        return true;
    }

    // Escribe un frame en crudo y guarda su timestamp (en ticks SER de 100ns)
    bool write_frame(const FrameHeader& header, std::span<const uint8_t> data) {
        if (!is_open_) {
            return false;
        }

        file_.write(reinterpret_cast<const char*>(data.data()),
                    static_cast<std::streamsize>(data.size()));
        if (!file_.good()) {
            return false;
        }

        // Convertimos nanosegundos a ticks de 100ns (formato estándar SER)
        timestamps_.push_back(header.timestamp_ns / 100);
        ++frame_count_;
        return true;
    }

    // Añade los timestamps al final, actualiza frame_count en la cabecera y cierra
    void close() {
        if (!is_open_) {
            return;
        }

        // 1. Escribir el bloque de timestamps al final (tráiler SER v3)
        for (int64_t ts : timestamps_) {
            file_.write(reinterpret_cast<const char*>(&ts), sizeof(ts));
        }

        // 2. Volver al inicio y actualizar la cabecera con el frame_count real
        file_.seekp(0, std::ios::beg);
        write_header();

        file_.close();
        is_open_ = false;
    }

    [[nodiscard]] bool is_open() const noexcept { return is_open_; }
    [[nodiscard]] uint32_t frame_count() const noexcept { return frame_count_; }

    // Reserva capacidad para al menos `frame_count` timestamps.
    // Llamar desde el hilo que posee el writer, antes de write_frame concurrente.
    // No es thread-safe con write_frame ni close.
    void reserve_frames(uint32_t frame_count) { timestamps_.reserve(frame_count); }

private:
    static constexpr std::size_t kHeaderSize = 178;

    static void put_i32(std::array<char, kHeaderSize>& buf, std::size_t offset, int32_t val) {
        std::memcpy(buf.data() + offset, &val, sizeof(val));
    }

    static void put_u32(std::array<char, kHeaderSize>& buf, std::size_t offset, uint32_t val) {
        std::memcpy(buf.data() + offset, &val, sizeof(val));
    }

    static void put_i64(std::array<char, kHeaderSize>& buf, std::size_t offset, int64_t val) {
        std::memcpy(buf.data() + offset, &val, sizeof(val));
    }

    static void put_str(std::array<char, kHeaderSize>& buf, std::size_t offset,
                        std::string_view text, std::size_t max_len) {
        const std::size_t n = std::min(text.size(), max_len);
        std::memcpy(buf.data() + offset, text.data(), n);
    }

    bool write_header() {
        std::array<char, kHeaderSize> hdr{}; // Inicializado a ceros

        // Identificador obligatorio de 14 bytes: "LUCAM-RECORDER"
        put_str(hdr, 0, "LUCAM-RECORDER", 14);
        put_i32(hdr, 14, 0); // LuID
        put_i32(hdr, 18, static_cast<int32_t>(color_id_));
        put_i32(hdr, 22, 0); // LittleEndian (0 = little-endian en especificación SER v3)
        put_u32(hdr, 26, width_);
        put_u32(hdr, 30, height_);
        put_u32(hdr, 34, pixel_depth_);
        put_u32(hdr, 38, frame_count_);
        put_str(hdr, 42, observer_, 40);
        put_str(hdr, 82, instrument_, 40);
        put_str(hdr, 122, telescope_, 40);
        put_i64(hdr, 162, 0); // DateTime (local)
        put_i64(hdr, 170, 0); // DateTime_UTC

        file_.write(hdr.data(), static_cast<std::streamsize>(hdr.size()));
        return file_.good();
    }

    std::ofstream file_;
    bool is_open_{false};
    uint32_t width_{0};
    uint32_t height_{0};
    uint32_t pixel_depth_{8};
    SerColorId color_id_{SerColorId::Mono};
    uint32_t frame_count_{0};
    std::string observer_;
    std::string instrument_;
    std::string telescope_;
    std::vector<int64_t> timestamps_;
};

} // namespace planetcap::core
