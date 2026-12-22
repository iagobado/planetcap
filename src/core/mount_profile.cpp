// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "planetcap/core/mount_profile.hpp"

#include <charconv>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

namespace planetcap::core {

namespace {

std::string_view trim(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\r')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) {
        text.remove_suffix(1);
    }
    return text;
}

// Sustituye caracteres de control por espacios para no romper el formato
// clave=valor.
std::string clean_value(std::string_view value) {
    std::string out;
    out.reserve(value.size());
    for (const char ch : value) {
        out.push_back((ch == '\n' || ch == '\r') ? ' ' : ch);
    }
    return out;
}

bool parse_int(std::string_view text, int& out) {
    const auto* begin = text.data();
    const auto* end = begin + text.size();
    const auto [ptr, ec] = std::from_chars(begin, end, out);
    return ec == std::errc{} && ptr == end;
}

} // namespace

MountProfile simulator_mount_profile() {
    MountProfile profile;
    profile.name = "Simulador INDI";
    profile.host = "localhost";
    profile.port = 7624;
    profile.device = "Telescope Simulator";
    profile.serial_port = "";
    profile.baud = 115200;
    profile.indi_driver = "indi_simulator_telescope";
    return profile;
}

MountProfile default_mount_profile() {
    return MountProfile{};
}

std::vector<MountProfile> default_mount_profiles() {
    return {simulator_mount_profile(), default_mount_profile()};
}

bool valid_mount_profile(const MountProfile& profile) noexcept {
    return !profile.name.empty() && !profile.host.empty() && !profile.device.empty() &&
           profile.port != 0 && profile.baud > 0;
}

std::string serialize_mount_profiles(std::span<const MountProfile> profiles) {
    std::string out;
    out += "# PlanetCap mount profiles v1\n";
    for (const MountProfile& profile : profiles) {
        out += "[profile]\n";
        out += "name=" + clean_value(profile.name) + "\n";
        out += "host=" + clean_value(profile.host) + "\n";
        out += "port=" + std::to_string(profile.port) + "\n";
        out += "device=" + clean_value(profile.device) + "\n";
        out += "serial_port=" + clean_value(profile.serial_port) + "\n";
        out += "baud=" + std::to_string(profile.baud) + "\n";
        out += "indi_driver=" + clean_value(profile.indi_driver) + "\n";
    }
    return out;
}

std::vector<MountProfile> parse_mount_profiles(std::string_view text) {
    std::vector<MountProfile> profiles;
    MountProfile current;
    bool has_current = false;

    const auto flush = [&] {
        if (has_current && valid_mount_profile(current)) {
            profiles.push_back(std::move(current));
        }
        current = MountProfile{};
        has_current = false;
    };

    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t end = text.find('\n', pos);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        const std::string_view line = trim(text.substr(pos, end - pos));
        pos = end + 1;

        if (line.empty() || line.front() == '#') {
            continue;
        }
        if (line == "[profile]") {
            flush();
            has_current = true;
            continue;
        }
        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos) {
            continue;
        }
        if (!has_current) {
            has_current = true;
        }
        const std::string_view key = trim(line.substr(0, eq));
        const std::string_view value = trim(line.substr(eq + 1));
        if (key == "name") {
            current.name = std::string(value);
        } else if (key == "host") {
            current.host = std::string(value);
        } else if (key == "port") {
            int parsed = 0;
            if (parse_int(value, parsed) && parsed > 0 && parsed <= 65535) {
                current.port = static_cast<uint16_t>(parsed);
            }
        } else if (key == "device") {
            current.device = std::string(value);
        } else if (key == "serial_port") {
            current.serial_port = std::string(value);
        } else if (key == "baud") {
            int parsed = 0;
            if (parse_int(value, parsed) && parsed > 0) {
                current.baud = parsed;
            }
        } else if (key == "indi_driver") {
            current.indi_driver = std::string(value);
        }
    }
    flush();
    return profiles;
}

std::vector<MountProfile> load_mount_profiles(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return default_mount_profiles();
    }
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::vector<MountProfile> profiles = parse_mount_profiles(text);
    if (profiles.empty()) {
        return default_mount_profiles();
    }
    return profiles;
}

bool save_mount_profiles(const std::string& path, std::span<const MountProfile> profiles) {
    if (path.empty()) {
        return false;
    }
    std::error_code ec;
    const std::filesystem::path fs_path(path);
    if (fs_path.has_parent_path()) {
        std::filesystem::create_directories(fs_path.parent_path(), ec);
        if (ec) {
            return false;
        }
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return false;
    }
    const std::string text = serialize_mount_profiles(profiles);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    return static_cast<bool>(out);
}

} // namespace planetcap::core
