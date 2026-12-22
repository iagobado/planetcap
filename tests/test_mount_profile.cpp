// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "planetcap/core/mount_profile.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <vector>

using namespace planetcap::core;

namespace {

std::filesystem::path temp_file_path(const std::string& name) {
    const auto dir = std::filesystem::temp_directory_path() / "planetcap_tests";
    std::filesystem::create_directories(dir);
    return dir / name;
}

} // namespace

TEST(MountProfileTest, DefaultsAreValid) {
    const auto profiles = default_mount_profiles();
    ASSERT_EQ(profiles.size(), 2U);
    for (const MountProfile& p : profiles) {
        EXPECT_TRUE(valid_mount_profile(p)) << "perfil por defecto inválido: " << p.name;
        EXPECT_FALSE(p.name.empty());
        EXPECT_FALSE(p.host.empty());
        EXPECT_FALSE(p.device.empty());
        EXPECT_NE(p.port, 0);
    }
    EXPECT_EQ(profiles[0].indi_driver, "indi_simulator_telescope");
    EXPECT_EQ(profiles[1].indi_driver, "indi_eqmod_telescope");
    EXPECT_EQ(profiles[1].port, 7624);
    EXPECT_EQ(profiles[1].host, "localhost");
}

TEST(MountProfileTest, ValidationRejectsIncompleteProfiles) {
    MountProfile p = default_mount_profile();
    EXPECT_TRUE(valid_mount_profile(p));

    p.name.clear();
    EXPECT_FALSE(valid_mount_profile(p));
    p = default_mount_profile();
    p.host.clear();
    EXPECT_FALSE(valid_mount_profile(p));
    p = default_mount_profile();
    p.device.clear();
    EXPECT_FALSE(valid_mount_profile(p));
    p = default_mount_profile();
    p.port = 0;
    EXPECT_FALSE(valid_mount_profile(p));
    p = default_mount_profile();
    p.baud = 0;
    EXPECT_FALSE(valid_mount_profile(p));
    p = default_mount_profile();
    p.indi_driver.clear(); // permitido: indiserver externo
    EXPECT_TRUE(valid_mount_profile(p));
}

TEST(MountProfileTest, SerializeParseRoundTrip) {
    std::vector<MountProfile> profiles;
    profiles.push_back(simulator_mount_profile());
    MountProfile custom;
    custom.name = "Mi = perfil raro";
    custom.host = "192.168.1.50";
    custom.port = 7625;
    custom.device = "EQMod Mount";
    custom.serial_port = "/dev/ttyUSB1";
    custom.baud = 9600;
    custom.indi_driver = "indi_eqmod_telescope";
    profiles.push_back(custom);

    const std::string text = serialize_mount_profiles(profiles);
    const auto parsed = parse_mount_profiles(text);
    ASSERT_EQ(parsed.size(), profiles.size());
    for (std::size_t i = 0; i < profiles.size(); ++i) {
        EXPECT_EQ(parsed[i].name, profiles[i].name);
        EXPECT_EQ(parsed[i].host, profiles[i].host);
        EXPECT_EQ(parsed[i].port, profiles[i].port);
        EXPECT_EQ(parsed[i].device, profiles[i].device);
        EXPECT_EQ(parsed[i].serial_port, profiles[i].serial_port);
        EXPECT_EQ(parsed[i].baud, profiles[i].baud);
        EXPECT_EQ(parsed[i].indi_driver, profiles[i].indi_driver);
    }
}

TEST(MountProfileTest, ParseIgnoresCommentsBlankLinesAndUnknownKeys) {
    const std::string text =
        "# comentario\n"
        "\n"
        "[profile]\n"
        "name=Prueba\n"
        "host=localhost\r\n"
        "port=7624\n"
        "device=Telescope Simulator\n"
        "unknown=ignorar\n"
        "baud=115200\n"
        "[profile]\n"
        "name=\n" // inválido: sin nombre ni dispositivo
        "host=localhost\n";
    const auto parsed = parse_mount_profiles(text);
    ASSERT_EQ(parsed.size(), 1U);
    EXPECT_EQ(parsed[0].name, "Prueba");
    EXPECT_EQ(parsed[0].host, "localhost");
    EXPECT_EQ(parsed[0].port, 7624);
    EXPECT_EQ(parsed[0].device, "Telescope Simulator");
    EXPECT_EQ(parsed[0].baud, 115200);
    EXPECT_TRUE(parse_mount_profiles("").empty());
}

TEST(MountProfileTest, SerializeSanitizesNewlines) {
    MountProfile p = default_mount_profile();
    p.name = "linea1\nlinea2";
    const std::string text = serialize_mount_profiles(std::span<const MountProfile>(&p, 1));
    const auto parsed = parse_mount_profiles(text);
    ASSERT_EQ(parsed.size(), 1U);
    EXPECT_EQ(parsed[0].name, "linea1 linea2");
}

TEST(MountProfileTest, SaveLoadRoundTripOnDisk) {
    const auto path = temp_file_path("mount_profiles_roundtrip.conf");
    const std::string path_str = path.string();
    std::filesystem::remove(path);

    // Sin fichero: se devuelven los perfiles por defecto.
    const auto defaults = load_mount_profiles(path_str);
    ASSERT_EQ(defaults.size(), default_mount_profiles().size());

    std::vector<MountProfile> profiles;
    MountProfile p = default_mount_profile();
    p.name = "EQMod observatorio";
    p.host = "10.0.0.2";
    p.port = 7624;
    p.device = "EQMod Mount";
    profiles.push_back(p);

    ASSERT_TRUE(save_mount_profiles(path_str, profiles));
    ASSERT_TRUE(std::filesystem::exists(path));

    const auto loaded = load_mount_profiles(path_str);
    ASSERT_EQ(loaded.size(), 1U);
    EXPECT_EQ(loaded[0].name, "EQMod observatorio");
    EXPECT_EQ(loaded[0].host, "10.0.0.2");
    EXPECT_EQ(loaded[0].device, "EQMod Mount");

    std::filesystem::remove(path);
}

TEST(MountProfileTest, SaveFailsForInvalidPath) {
    const MountProfile p = default_mount_profile();
    EXPECT_FALSE(save_mount_profiles("", std::span<const MountProfile>(&p, 1)));
}

TEST(MountProfileTest, LoadCorruptFileReturnsDefaults) {
    const auto path = temp_file_path("mount_profiles_corrupt.conf");
    {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out << "basura sin formato\n";
    }
    const auto loaded = load_mount_profiles(path.string());
    EXPECT_EQ(loaded.size(), default_mount_profiles().size());
    std::filesystem::remove(path);
}
