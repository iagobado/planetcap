// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "planetcap/camera/icamera.hpp"
#include "planetcap/camera/mock_camera.hpp"
#include "planetcap/core/capture_engine.hpp"
#include "planetcap/core/ring_buffer.hpp"
#include "planetcap/core/ser_writer.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

namespace {

struct Options {
    uint32_t width{320};
    uint32_t height{240};
    double seconds{3.0};
    std::size_t ring_frames{128};
    uint32_t target_fps{300};
    bool mock_camera{false};
    std::string output{"bench_capture.ser"};
    bool keep_output{false};
};

void print_usage() {
    std::cout << "Uso: planetcap_bench [opciones]\n"
                 "  --width N            ancho del frame (defecto 320)\n"
                 "  --height N           alto del frame (defecto 240)\n"
                 "  --seconds S          duracion, 0 < S <= 30 (defecto 3)\n"
                 "  --ring-frames N      slots utiles del ring (defecto 128)\n"
                 "  --target-fps N       ritmo de BenchCamera; 0 = sin limite (defecto 300)\n"
                 "  --camera bench|mock  fuente de frames (defecto bench)\n"
                 "  --output PATH        SER de salida (defecto bench_capture.ser)\n"
                 "  --keep               conserva el SER al terminar\n"
                 "  --help               muestra esta ayuda\n"
                 "\n"
                 "Mide FPS producidos, FPS escritos en SER, frames dropeados y RAM\n"
                 "(VmRSS / VmHWM). El SER se borra al salir salvo que se pase --keep.\n"
                 "BenchCamera copia un frame precalculado y, si target-fps > 0, espera\n"
                 "el periodo. No simula una exposicion de hardware.\n";
}

bool parse_u32(const char* text, uint32_t& out, bool allow_zero) {
    if (text == nullptr || text[0] == '\0') {
        return false;
    }
    char* end = nullptr;
    const unsigned long value = std::strtoul(text, &end, 10);
    if (end == text || *end != '\0' || value > std::numeric_limits<uint32_t>::max()) {
        return false;
    }
    if (!allow_zero && value == 0) {
        return false;
    }
    out = static_cast<uint32_t>(value);
    return true;
}

bool parse_size(const char* text, std::size_t& out) {
    uint32_t value = 0;
    if (!parse_u32(text, value, false)) {
        return false;
    }
    out = value;
    return true;
}

bool parse_seconds(const char* text, double& out) {
    if (text == nullptr || text[0] == '\0') {
        return false;
    }
    char* end = nullptr;
    const double value = std::strtod(text, &end);
    if (end == text || *end != '\0' || value <= 0.0 || value > 30.0) {
        return false;
    }
    out = value;
    return true;
}

const char* next_arg(int& index, int argc, char** argv, const char* option) {
    if (index + 1 >= argc) {
        std::cerr << "Falta el valor de " << option << '\n';
        return nullptr;
    }
    ++index;
    return argv[index];
}

bool parse_args(int argc, char** argv, Options& options, bool& show_help) {
    show_help = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            show_help = true;
            print_usage();
            return true;
        }
        if (arg == "--keep") {
            options.keep_output = true;
            continue;
        }
        if (arg == "--width") {
            const char* value = next_arg(i, argc, argv, "--width");
            if (value == nullptr) {
                return false;
            }
            if (!parse_u32(value, options.width, false)) {
                std::cerr << "Ancho no valido\n";
                return false;
            }
            continue;
        }
        if (arg == "--height") {
            const char* value = next_arg(i, argc, argv, "--height");
            if (value == nullptr) {
                return false;
            }
            if (!parse_u32(value, options.height, false)) {
                std::cerr << "Alto no valido\n";
                return false;
            }
            continue;
        }
        if (arg == "--seconds") {
            const char* value = next_arg(i, argc, argv, "--seconds");
            if (value == nullptr) {
                return false;
            }
            if (!parse_seconds(value, options.seconds)) {
                std::cerr << "Duracion no valida (0 < segundos <= 30)\n";
                return false;
            }
            continue;
        }
        if (arg == "--ring-frames") {
            const char* value = next_arg(i, argc, argv, "--ring-frames");
            if (value == nullptr) {
                return false;
            }
            if (!parse_size(value, options.ring_frames)) {
                std::cerr << "Capacidad del ring no valida\n";
                return false;
            }
            continue;
        }
        if (arg == "--target-fps") {
            const char* value = next_arg(i, argc, argv, "--target-fps");
            if (value == nullptr) {
                return false;
            }
            if (!parse_u32(value, options.target_fps, true)) {
                std::cerr << "target-fps no valido\n";
                return false;
            }
            continue;
        }
        if (arg == "--camera") {
            const char* value = next_arg(i, argc, argv, "--camera");
            if (value == nullptr) {
                return false;
            }
            if (std::strcmp(value, "bench") == 0) {
                options.mock_camera = false;
            } else if (std::strcmp(value, "mock") == 0) {
                options.mock_camera = true;
            } else {
                std::cerr << "Camara no valida: usa bench o mock\n";
                return false;
            }
            continue;
        }
        if (arg == "--output") {
            const char* value = next_arg(i, argc, argv, "--output");
            if (value == nullptr || value[0] == '\0') {
                std::cerr << "Ruta de salida vacia\n";
                return false;
            }
            options.output = value;
            continue;
        }
        std::cerr << "Opcion desconocida: " << arg << '\n';
        print_usage();
        return false;
    }
    return true;
}

// Cámara de benchmark: copia un frame precalculado. grab_frame no reserva memoria.
// Si target_fps > 0, el productor espera el periodo entre frames.
// Solo el hilo productor puede llamar a grab_frame mientras la captura está activa.
class BenchCamera final : public planetcap::camera::ICamera {
public:
    BenchCamera(uint32_t width, uint32_t height, uint32_t target_fps)
        : info_{
              .name = "PlanetCap Bench Camera",
              .max_width = width,
              .max_height = height,
              .is_color = false,
              .has_st4_port = false
          },
          roi_{.x = 0, .y = 0, .width = width, .height = height},
          pattern_(static_cast<std::size_t>(width) * height) {
        if (target_fps > 0) {
            frame_period_ = std::chrono::nanoseconds(1'000'000'000LL / target_fps);
        }
        for (std::size_t i = 0; i < pattern_.size(); ++i) {
            pattern_[i] = static_cast<uint8_t>(i & 0xFF);
        }
    }

    [[nodiscard]] planetcap::camera::CameraInfo info() const override { return info_; }

    bool open() override {
        is_open_ = true;
        return true;
    }

    void close() override {
        stop_capture();
        is_open_ = false;
    }

    [[nodiscard]] bool is_open() const override { return is_open_; }

    bool set_roi(const planetcap::camera::Roi& roi) override {
        return roi.x == roi_.x && roi.y == roi_.y && roi.width == roi_.width && roi.height == roi_.height;
    }

    [[nodiscard]] planetcap::camera::Roi get_roi() const override { return roi_; }

    bool set_exposure_us(uint32_t exposure_us) override {
        exposure_us_ = exposure_us;
        return true;
    }

    [[nodiscard]] uint32_t get_exposure_us() const override { return exposure_us_; }

    bool set_gain(int32_t gain) override {
        gain_ = gain;
        return true;
    }

    [[nodiscard]] int32_t get_gain() const override { return gain_; }

    bool set_pixel_format(planetcap::camera::PixelFormat format) override {
        if (format != planetcap::camera::PixelFormat::Mono8) {
            return false;
        }
        format_ = format;
        return true;
    }

    [[nodiscard]] planetcap::camera::PixelFormat get_pixel_format() const override { return format_; }

    bool start_capture() override {
        if (!is_open_) {
            return false;
        }
        pacing_started_ = false;
        capturing_ = true;
        return true;
    }

    void stop_capture() override { capturing_ = false; }

    bool grab_frame(planetcap::core::FrameHeader& out_header,
                    std::span<uint8_t> out_buffer,
                    uint32_t /*timeout_ms*/) override {
        if (!capturing_) {
            return false;
        }
        if (out_buffer.size() < pattern_.size()) {
            return false;
        }

        if (frame_period_.count() > 0) {
            const auto now = std::chrono::steady_clock::now();
            if (!pacing_started_) {
                pacing_started_ = true;
                next_frame_ = now;
            }
            if (now < next_frame_) {
                std::this_thread::sleep_until(next_frame_);
            }
            next_frame_ += frame_period_;
            const auto after = std::chrono::steady_clock::now();
            if (next_frame_ < after) {
                next_frame_ = after;
            }
        }

        std::memcpy(out_buffer.data(), pattern_.data(), pattern_.size());

        const auto timestamp = std::chrono::steady_clock::now().time_since_epoch();
        out_header = planetcap::core::FrameHeader{
            .sequence_id = ++sequence_id_,
            .timestamp_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(timestamp).count(),
            .width = roi_.width,
            .height = roi_.height,
            .bytes_per_pixel = 1
        };
        return true;
    }

private:
    planetcap::camera::CameraInfo info_;
    planetcap::camera::Roi roi_;
    planetcap::camera::PixelFormat format_{planetcap::camera::PixelFormat::Mono8};
    uint32_t exposure_us_{1000};
    int32_t gain_{0};
    bool is_open_{false};
    bool capturing_{false};
    bool pacing_started_{false};
    std::chrono::nanoseconds frame_period_{0};
    std::chrono::steady_clock::time_point next_frame_{};
    uint64_t sequence_id_{0};
    std::vector<uint8_t> pattern_;
};

uint64_t proc_status_kib(std::string_view key) {
    std::ifstream status("/proc/self/status");
    if (!status) {
        return 0;
    }
    std::string line;
    while (std::getline(status, line)) {
        if (line.size() <= key.size() || line.compare(0, key.size(), key) != 0 || line[key.size()] != ':') {
            continue;
        }
        return std::strtoull(line.c_str() + key.size() + 1, nullptr, 10);
    }
    return 0;
}

std::string cpu_model() {
    std::ifstream cpuinfo("/proc/cpuinfo");
    std::string line;
    while (std::getline(cpuinfo, line)) {
        constexpr std::string_view kPrefix = "model name";
        if (line.compare(0, kPrefix.size(), kPrefix) != 0) {
            continue;
        }
        const auto colon = line.find(':');
        if (colon == std::string::npos) {
            break;
        }
        const auto first = line.find_first_not_of(" \t", colon + 1);
        if (first == std::string::npos) {
            break;
        }
        return line.substr(first);
    }
    return "desconocido";
}

struct OutputCleanup {
    std::string path;
    bool keep{false};
    bool created{false};

    ~OutputCleanup() {
        if (created && !keep) {
            std::error_code error;
            std::filesystem::remove(path, error);
        }
    }
};

} // namespace

int main(int argc, char** argv) {
    Options options;
    bool show_help = false;
    if (!parse_args(argc, argv, options, show_help)) {
        return 2;
    }
    if (show_help) {
        return 0;
    }

    const std::uint64_t frame_bytes =
        static_cast<std::uint64_t>(options.width) * static_cast<std::uint64_t>(options.height);
    constexpr std::uint64_t kMaxRingBytes = 512ull << 20;
    if (options.ring_frames > 4096 || frame_bytes == 0 ||
        options.ring_frames > (kMaxRingBytes / frame_bytes)) {
        std::cerr << "Resolucion o ring fuera de rango (maximo 512 MiB de payload)\n";
        return 2;
    }

    if (options.mock_camera && options.target_fps > 0) {
        std::cerr << "Aviso: --target-fps solo aplica a --camera bench; MockCamera no se ritma\n";
    }

    OutputCleanup output{options.output, options.keep_output, false};

    std::unique_ptr<planetcap::camera::ICamera> camera;
    if (options.mock_camera) {
        camera = std::make_unique<planetcap::camera::MockCamera>(options.width, options.height);
    } else {
        camera = std::make_unique<BenchCamera>(options.width, options.height, options.target_fps);
    }

    planetcap::core::FrameRingBuffer ring(options.ring_frames, static_cast<std::size_t>(frame_bytes));
    planetcap::core::SerWriter writer;

    if (!camera->open() || !camera->start_capture()) {
        std::cerr << "No se pudo abrir la camara\n";
        return 1;
    }
    if (!writer.open(options.output, options.width, options.height, 8, planetcap::core::SerColorId::Mono,
                     "PlanetCap", options.mock_camera ? "MockCamera" : "BenchCamera", "benchmark")) {
        std::cerr << "No se pudo crear " << options.output << '\n';
        return 1;
    }
    output.created = true;

    const std::uint64_t reserve_frames =
        static_cast<std::uint64_t>(options.seconds * 20000.0) + std::uint64_t{1024};
    writer.reserve_frames(static_cast<std::uint32_t>(
        std::min(reserve_frames, static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max()))));

    const std::string cpu = cpu_model();

    planetcap::core::CaptureEngine engine(*camera, ring, writer, 100, 100);
    if (!engine.start(0)) {
        std::cerr << "No se pudo arrancar CaptureEngine\n";
        writer.close();
        return 1;
    }

    std::size_t ring_peak = 0;
    const auto t0 = std::chrono::steady_clock::now();
    const auto deadline = t0 + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                   std::chrono::duration<double>(options.seconds));
    while (std::chrono::steady_clock::now() < deadline) {
        ring_peak = std::max(ring_peak, ring.size());
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const auto t1 = std::chrono::steady_clock::now();
    ring_peak = std::max(ring_peak, ring.size());

    const std::uint64_t grabbed = engine.grabbed_frames();
    const std::uint64_t written_run = engine.written_frames();
    const std::uint64_t dropped = engine.dropped_frames();
    const std::uint64_t grab_errors = engine.grab_errors();
    engine.stop();
    const std::uint64_t written_total = engine.written_frames();
    const std::uint64_t write_errors = engine.write_errors();

    const double elapsed = std::chrono::duration<double>(t1 - t0).count();
    const double grab_fps = (elapsed > 0.0) ? static_cast<double>(grabbed) / elapsed : 0.0;
    const double write_fps = (elapsed > 0.0) ? static_cast<double>(written_run) / elapsed : 0.0;
    const double drop_pct = (grabbed > 0) ? (100.0 * static_cast<double>(dropped) / static_cast<double>(grabbed)) : 0.0;
    const std::uint64_t rss_kib = proc_status_kib("VmRSS");
    const std::uint64_t hwm_kib = proc_status_kib("VmHWM");
    const std::uint64_t ring_payload = (options.ring_frames + 1) * frame_bytes;

    std::cout << std::fixed;
    std::cout.precision(2);
    std::cout << "PlanetCap benchmark de captura\n"
              << "Equipo: " << cpu << '\n'
              << "Camara: " << (options.mock_camera ? "mock" : "bench") << '\n'
              << "Resolucion: " << options.width << "x" << options.height << " Mono8\n"
              << "Objetivo FPS: " << options.target_fps << '\n'
              << "Duracion s: " << elapsed << '\n'
              << "FPS captura: " << grab_fps << '\n'
              << "FPS escritos: " << write_fps << '\n'
              << "Frames capturados: " << grabbed << '\n'
              << "Frames escritos: " << written_run << '\n'
              << "Frames escritos tras vaciar: " << written_total << '\n'
              << "Frames dropeados: " << dropped << '\n'
              << "Porcentaje dropeado: " << drop_pct << '\n'
              << "Errores de captura: " << grab_errors << '\n'
              << "Errores de escritura: " << write_errors << '\n'
              << "Pico del ring: " << ring_peak << " / " << options.ring_frames << '\n'
              << "Ring preasignado KiB: " << (ring_payload / 1024ull) << '\n'
              << "RSS KiB: " << rss_kib << '\n'
              << "HWM KiB: " << hwm_kib << '\n'
              << "MiB escritos: " << (static_cast<double>(written_total) * static_cast<double>(frame_bytes) / (1024.0 * 1024.0))
              << '\n';

    writer.close();
    camera->stop_capture();
    camera->close();

    if (grabbed == 0 || write_errors != 0) {
        std::cerr << "Benchmark sin frames validos o con errores de escritura\n";
        return 1;
    }
    return 0;
}
