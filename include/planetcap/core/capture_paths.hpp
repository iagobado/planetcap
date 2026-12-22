// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>
#include <string_view>

namespace planetcap::core {

// Rutas automáticas de captura:
//   {base}/{target}/{YYYY-MM-DD}/{target}_{HHMMSS}_{index:03d}.ser
// Funciones puras (excepto capture_base_dir, que lee $HOME) y thread-safe.

namespace detail {

inline std::tm local_tm(std::time_t t) {
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    return tm;
}

// Sustituye cualquier carácter no seguro para un componente de ruta por '_'.
// Evita separadores ('/' '\\') y secuencias tipo "..". Vacío => "Planet".
inline std::string sanitize_component(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (char c : text) {
        const bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                          (c >= '0' && c <= '9') || c == '-' || c == '_';
        out.push_back(safe ? c : '_');
    }
    if (out.empty()) {
        out = "Planet";
    }
    return out;
}

} // namespace detail

// Carpeta base por defecto: "$HOME/capturas" (o "capturas" si HOME no está).
[[nodiscard]] inline std::string capture_base_dir() {
    const char* home = std::getenv("HOME");
    if (home == nullptr || home[0] == '\0') {
        return "capturas";
    }
    return std::string(home) + "/capturas";
}

// Subcarpeta de fecha local con formato "YYYY-MM-DD".
[[nodiscard]] inline std::string date_folder(
    const std::chrono::system_clock::time_point& tp) {
    std::tm tm = detail::local_tm(std::chrono::system_clock::to_time_t(tp));
    char buf[16];
    if (std::strftime(buf, sizeof(buf), "%Y-%m-%d", &tm) == 0) {
        buf[0] = '\0';
    }
    return std::string(buf);
}

// Carpeta de salida de un objetivo: "{base}/{target}/{YYYY-MM-DD}".
[[nodiscard]] inline std::string build_output_dir(
    std::string_view base_dir,
    std::string_view target,
    const std::chrono::system_clock::time_point& tp) {
    return std::string(base_dir) + "/" + detail::sanitize_component(target) + "/" +
           date_folder(tp);
}

// Ruta de un vídeo: "{base}/{target}/{YYYY-MM-DD}/{target}_{HHMMSS}_{index:03d}.ser".
[[nodiscard]] inline std::string build_output_path(
    std::string_view base_dir,
    std::string_view target,
    std::size_t index,
    const std::chrono::system_clock::time_point& tp) {
    std::tm tm = detail::local_tm(std::chrono::system_clock::to_time_t(tp));
    char time_buf[16];
    if (std::strftime(time_buf, sizeof(time_buf), "%H%M%S", &tm) == 0) {
        time_buf[0] = '\0';
    }
    char index_buf[16];
    std::snprintf(index_buf, sizeof(index_buf), "%03u", static_cast<unsigned>(index));
    const std::string safe_target = detail::sanitize_component(target);
    return build_output_dir(base_dir, target, tp) + "/" + safe_target + "_" +
           time_buf + "_" + index_buf + ".ser";
}

} // namespace planetcap::core
