// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "planetcap/camera/mock_camera.hpp"
#include "planetcap/core/capture_engine.hpp"
#include "planetcap/core/capture_paths.hpp"
#include "planetcap/core/null_writer.hpp"
#include "planetcap/core/ring_buffer.hpp"
#include "planetcap/core/sequence.hpp"
#include "planetcap/core/sequence_runner.hpp"

#include <chrono>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

using namespace planetcap::camera;
using namespace planetcap::core;

namespace {

// time_point determinista a partir de un tm en hora local.
std::chrono::system_clock::time_point make_tp(int year, int month, int day,
                                              int hour, int minute, int second) {
    std::tm tm{};
    tm.tm_year = year - 1900;
    tm.tm_mon = month - 1;
    tm.tm_mday = day;
    tm.tm_hour = hour;
    tm.tm_min = minute;
    tm.tm_sec = second;
    tm.tm_isdst = -1;
    const std::time_t t = std::mktime(&tm);
    return std::chrono::system_clock::from_time_t(t);
}

// Verifica la cabecera SER (magic + frame_count) y que el tamaño de archivo
// coincide con frame_count * frame_bytes + tráiler de timestamps.
void expect_valid_ser(const std::string& path, uint32_t frame_bytes,
                      uint32_t expected_frames) {
    ASSERT_TRUE(std::filesystem::exists(path)) << path;

    std::ifstream in(path, std::ios::binary);
    ASSERT_TRUE(in.is_open()) << path;
    char magic[15]{};
    in.read(magic, 14);
    EXPECT_STREQ(magic, "LUCAM-RECORDER") << path;

    uint32_t saved_frames = 0;
    in.seekg(38, std::ios::beg);
    in.read(reinterpret_cast<char*>(&saved_frames), sizeof(saved_frames));
    EXPECT_EQ(saved_frames, expected_frames) << path;

    const auto expected_size =
        178U + (expected_frames * frame_bytes) + (expected_frames * sizeof(int64_t));
    EXPECT_EQ(std::filesystem::file_size(path), expected_size) << path;
}

std::string fresh_base_dir(const std::string& name) {
    const std::filesystem::path dir =
        std::filesystem::path(std::filesystem::temp_directory_path()) / name;
    std::filesystem::remove_all(dir);
    return dir.string();
}

} // namespace

// --- pixel_format_spec -------------------------------------------------------

TEST(PixelFormatSpecTest, MapsSupportedFormatsAndRejectsRaw) {
    const auto mono8 = pixel_format_spec(PixelFormat::Mono8);
    ASSERT_TRUE(mono8.has_value());
    EXPECT_EQ(mono8->bytes_per_pixel, 1U);
    EXPECT_EQ(mono8->pixel_depth_bits, 8U);
    EXPECT_EQ(mono8->color_id, SerColorId::Mono);

    const auto mono16 = pixel_format_spec(PixelFormat::Mono16);
    ASSERT_TRUE(mono16.has_value());
    EXPECT_EQ(mono16->bytes_per_pixel, 2U);
    EXPECT_EQ(mono16->pixel_depth_bits, 16U);
    EXPECT_EQ(mono16->color_id, SerColorId::Mono);

    const auto rgb24 = pixel_format_spec(PixelFormat::RGB24);
    ASSERT_TRUE(rgb24.has_value());
    EXPECT_EQ(rgb24->bytes_per_pixel, 3U);
    EXPECT_EQ(rgb24->pixel_depth_bits, 24U);
    EXPECT_EQ(rgb24->color_id, SerColorId::RGB);

    EXPECT_FALSE(pixel_format_spec(PixelFormat::Raw8).has_value());
    EXPECT_FALSE(pixel_format_spec(PixelFormat::Raw16).has_value());
}

// --- CaptureSequence::validate ----------------------------------------------

TEST(CaptureSequenceTest, ValidatesEmptyMissingLimitsAndRoi) {
    CaptureSequence seq;
    EXPECT_TRUE(seq.validate().has_value()); // vacía

    CaptureStep no_limit;
    no_limit.target = "Jupiter";
    no_limit.roi = {0, 0, 16, 16};
    no_limit.frame_limit = 0;
    no_limit.duration_ms = 0;
    seq.add_step(no_limit);
    EXPECT_TRUE(seq.validate().has_value()); // sin límite

    CaptureSequence bad_roi;
    CaptureStep zero_roi;
    zero_roi.target = "Jupiter";
    zero_roi.roi = {0, 0, 0, 0};
    zero_roi.frame_limit = 5;
    bad_roi.add_step(zero_roi);
    EXPECT_TRUE(bad_roi.validate().has_value()); // ROI vacío

    CaptureSequence bad_format;
    CaptureStep raw = no_limit;
    raw.frame_limit = 5;
    raw.pixel_format = PixelFormat::Raw8;
    bad_format.add_step(raw);
    EXPECT_TRUE(bad_format.validate().has_value()); // formato no soportado

    CaptureSequence ok;
    CaptureStep good;
    good.target = "Saturno";
    good.roi = {0, 0, 32, 32};
    good.frame_limit = 10;
    ok.add_step(good);
    EXPECT_FALSE(ok.validate().has_value());
}

// --- capture_paths -----------------------------------------------------------

TEST(CapturePathsTest, BuildsDeterministicFolderAndFilename) {
    const auto tp = make_tp(2026, 12, 20, 14, 30, 5);

    EXPECT_EQ(date_folder(tp), "2026-12-20");
    EXPECT_EQ(build_output_dir("/base", "Jupiter", tp), "/base/Jupiter/2026-12-20");
    EXPECT_EQ(build_output_path("/base", "Jupiter", 2, tp),
              "/base/Jupiter/2026-12-20/Jupiter_143005_002.ser");

    const std::string base = capture_base_dir();
    EXPECT_FALSE(base.empty());
    EXPECT_TRUE(base.ends_with("capturas"));
}

TEST(CapturePathsTest, SanitizesUnsafeTargetComponents) {
    const auto tp = make_tp(2026, 12, 20, 14, 30, 5);
    const std::string path = build_output_path("/base", "Jup/iter", 0, tp);
    EXPECT_EQ(path.find("Jup/iter"), std::string::npos);
    EXPECT_NE(path.find("Jup_iter"), std::string::npos);
    EXPECT_EQ(path, "/base/Jup_iter/2026-12-20/Jup_iter_143005_000.ser");
}

// --- SequenceRunner ----------------------------------------------------------

TEST(SequenceRunnerTest, RecordsSingleVideoWithFrameLimit) {
    constexpr uint32_t kWidth = 64;
    constexpr uint32_t kHeight = 64;
    constexpr uint32_t kFrameBytes = kWidth * kHeight;
    constexpr uint64_t kFrames = 10;

    const std::string base = fresh_base_dir("planetcap_seq_single");

    MockCamera camera(kWidth, kHeight);
    FrameRingBuffer ring(16, kFrameBytes);
    NullWriter placeholder;
    CaptureEngine engine(camera, ring, placeholder, 20, 20);
    SequenceRunner runner(camera, ring, engine, base, 2);

    CaptureSequence seq;
    CaptureStep step;
    step.target = "Jupiter";
    step.roi = {0, 0, kWidth, kHeight};
    step.frame_limit = kFrames;
    seq.add_step(step);

    ASSERT_TRUE(runner.run(seq));
    EXPECT_EQ(runner.state(), SequenceState::Completed);
    EXPECT_EQ(runner.current_step(), 1U);
    EXPECT_EQ(runner.total_steps(), 1U);

    // Ruta generada: {base}/Jupiter/{YYYY-MM-DD}/Jupiter_{HHMMSS}_000.ser
    const std::filesystem::path out = runner.last_output_path();
    EXPECT_TRUE(std::filesystem::exists(out)) << out;
    EXPECT_EQ(out.parent_path().parent_path().filename().string(), "Jupiter");
    EXPECT_EQ(out.extension().string(), ".ser");
    EXPECT_EQ(out.filename().string().rfind("Jupiter_", 0), 0U);

    expect_valid_ser(out.string(), kFrameBytes, static_cast<uint32_t>(kFrames));

    std::filesystem::remove_all(base);
}

TEST(SequenceRunnerTest, RunsMultipleVideosInOrderWithPause) {
    constexpr uint32_t kWidth = 32;
    constexpr uint32_t kHeight = 32;
    constexpr uint32_t kFrameBytes = kWidth * kHeight;
    constexpr uint64_t kFrames = 5;
    constexpr uint32_t kPauseMs = 40;

    const std::string base = fresh_base_dir("planetcap_seq_multi");

    MockCamera camera(kWidth, kHeight);
    FrameRingBuffer ring(16, kFrameBytes);
    NullWriter placeholder;
    CaptureEngine engine(camera, ring, placeholder, 20, 20);
    SequenceRunner runner(camera, ring, engine, base, 2);

    CaptureSequence seq;
    seq.set_pause_between_ms(kPauseMs);
    for (const char* target : {"Jupiter", "Saturno", "Marte"}) {
        CaptureStep step;
        step.target = target;
        step.roi = {0, 0, kWidth, kHeight};
        step.frame_limit = kFrames;
        step.exposure_us = 3000;
        step.gain = 250;
        seq.add_step(step);
    }

    const auto start = std::chrono::steady_clock::now();
    ASSERT_TRUE(runner.run(seq));
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start);

    EXPECT_EQ(runner.state(), SequenceState::Completed);
    EXPECT_EQ(runner.current_step(), 3U);
    EXPECT_GE(elapsed.count(), static_cast<long long>(2 * kPauseMs) - 5);

    // Un archivo por objetivo (dentro de la subcarpeta de fecha), cada uno con
    // el número exacto de frames.
    for (const char* target : {"Jupiter", "Saturno", "Marte"}) {
        const std::filesystem::path folder = std::filesystem::path(base) / target;
        ASSERT_TRUE(std::filesystem::exists(folder)) << folder;

        std::vector<std::filesystem::path> files;
        for (const auto& entry :
             std::filesystem::recursive_directory_iterator(folder)) {
            if (entry.is_regular_file()) {
                files.push_back(entry.path());
            }
        }
        ASSERT_EQ(files.size(), 1U) << folder;
        expect_valid_ser(files.front().string(), kFrameBytes,
                         static_cast<uint32_t>(kFrames));
    }

    // La última configuración de cámara aplicada fue la del último paso.
    EXPECT_EQ(camera.get_exposure_us(), 3000U);
    EXPECT_EQ(camera.get_gain(), 250);

    std::filesystem::remove_all(base);
}

TEST(SequenceRunnerTest, DurationLimitedVideoStopsByItself) {
    constexpr uint32_t kWidth = 32;
    constexpr uint32_t kHeight = 32;
    constexpr uint32_t kFrameBytes = kWidth * kHeight;
    constexpr uint32_t kDurationMs = 60;

    const std::string base = fresh_base_dir("planetcap_seq_duration");

    MockCamera camera(kWidth, kHeight);
    FrameRingBuffer ring(16, kFrameBytes);
    NullWriter placeholder;
    CaptureEngine engine(camera, ring, placeholder, 20, 20);
    SequenceRunner runner(camera, ring, engine, base, 2);

    CaptureSequence seq;
    CaptureStep step;
    step.target = "Luna";
    step.roi = {0, 0, kWidth, kHeight};
    step.frame_limit = 0;
    step.duration_ms = kDurationMs;
    seq.add_step(step);

    ASSERT_TRUE(runner.run(seq));
    EXPECT_EQ(runner.state(), SequenceState::Completed);

    const std::filesystem::path out = runner.last_output_path();
    ASSERT_TRUE(std::filesystem::exists(out)) << out;

    // Leer el frame_count real guardado en la cabecera: debe ser >= 1 y el
    // tamaño debe ser coherente con ese conteo.
    std::ifstream in(out, std::ios::binary);
    char magic[15]{};
    in.read(magic, 14);
    EXPECT_STREQ(magic, "LUCAM-RECORDER");
    uint32_t frames = 0;
    in.seekg(38, std::ios::beg);
    in.read(reinterpret_cast<char*>(&frames), sizeof(frames));
    EXPECT_GE(frames, 1U);
    expect_valid_ser(out.string(), kFrameBytes, frames);

    std::filesystem::remove_all(base);
}

TEST(SequenceRunnerTest, AbortLeavesValidSerAndStoppedState) {
    constexpr uint32_t kWidth = 32;
    constexpr uint32_t kHeight = 32;
    constexpr uint32_t kFrameBytes = kWidth * kHeight;

    const std::string base = fresh_base_dir("planetcap_seq_abort");

    MockCamera camera(kWidth, kHeight);
    FrameRingBuffer ring(16, kFrameBytes);
    NullWriter placeholder;
    CaptureEngine engine(camera, ring, placeholder, 20, 20);
    SequenceRunner runner(camera, ring, engine, base, 2);

    CaptureSequence seq;
    CaptureStep step;
    step.target = "Jupiter";
    step.roi = {0, 0, kWidth, kHeight};
    step.frame_limit = 0;
    step.duration_ms = 10000; // muy largo: se abortará antes
    seq.add_step(step);

    std::stop_source stop_source;
    bool result = true;
    std::jthread worker([&] { result = runner.run(seq, stop_source.get_token()); });

    // Esperar a que haya empezado a capturar y luego abortar.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (runner.current_frames_written() == 0 &&
           std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    stop_source.request_stop();
    worker.join();

    EXPECT_FALSE(result);
    EXPECT_EQ(runner.state(), SequenceState::Stopped);

    // El SER debe existir y tener cabecera válida y coherente.
    const std::filesystem::path out = runner.last_output_path();
    ASSERT_TRUE(std::filesystem::exists(out)) << out;
    std::ifstream in(out, std::ios::binary);
    char magic[15]{};
    in.read(magic, 14);
    EXPECT_STREQ(magic, "LUCAM-RECORDER");
    uint32_t frames = 0;
    in.seekg(38, std::ios::beg);
    in.read(reinterpret_cast<char*>(&frames), sizeof(frames));
    expect_valid_ser(out.string(), kFrameBytes, frames);

    std::filesystem::remove_all(base);
}

TEST(SequenceRunnerTest, FailsWhenRoiExceedsRing) {
    constexpr uint32_t kWidth = 64;
    constexpr uint32_t kHeight = 64;

    const std::string base = fresh_base_dir("planetcap_seq_roi");

    MockCamera camera(kWidth, kHeight);
    // Ring deliberadamente demasiado pequeño para un frame 64x64.
    FrameRingBuffer ring(4, 32 * 32);
    NullWriter placeholder;
    CaptureEngine engine(camera, ring, placeholder, 20, 20);
    SequenceRunner runner(camera, ring, engine, base, 2);

    CaptureSequence seq;
    CaptureStep step;
    step.target = "Jupiter";
    step.roi = {0, 0, kWidth, kHeight};
    step.frame_limit = 5;
    seq.add_step(step);

    EXPECT_FALSE(runner.run(seq));
    EXPECT_EQ(runner.state(), SequenceState::Failed);
    EXPECT_FALSE(runner.error().empty());

    std::filesystem::remove_all(base);
}
