// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "indi_mount_guider.hpp"

#include "planetcap/camera/icamera.hpp"
#include "planetcap/core/mount_profile.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <string>
#include <utility>

using namespace planetcap::indi;
using namespace planetcap::core;

TEST(IndiMountGuiderTest, OriginAndInitialState) {
    IndiMountGuider guider;
    EXPECT_EQ(guider.origin(), GuideOrigin::Indi);
    EXPECT_FALSE(guider.is_connected());
    EXPECT_EQ(guider.state(), IndiMountGuider::ConnectionState::Disconnected);
}

TEST(IndiMountGuiderTest, PulseAndParkFailWhenDisconnected) {
    IndiMountGuider guider;
    EXPECT_FALSE(guider.pulse(planetcap::camera::GuideDirection::North, 200));
    EXPECT_FALSE(guider.pulse(planetcap::camera::GuideDirection::East, 200));
    EXPECT_FALSE(guider.park());
}

TEST(IndiMountGuiderTest, ConnectRejectsInvalidProfile) {
    IndiMountGuider guider;
    MountProfile profile = simulator_mount_profile();
    profile.device.clear();
    EXPECT_FALSE(guider.connect(profile));
    EXPECT_EQ(guider.state(), IndiMountGuider::ConnectionState::Disconnected);

    profile = simulator_mount_profile();
    profile.host.clear();
    EXPECT_FALSE(guider.connect(profile));
    EXPECT_EQ(guider.state(), IndiMountGuider::ConnectionState::Disconnected);
}

TEST(IndiMountGuiderTest, ConnectFailureNotifiesDisconnected) {
    IndiMountGuider guider;
    MountProfile profile = simulator_mount_profile();
    profile.host = "127.0.0.1";
    profile.port = 65533; // puerto cerrado en localhost: fallo de conexión inmediato

    std::promise<std::pair<int, std::string>> promise;
    auto future = promise.get_future();
    std::atomic<bool> delivered{false};

    ASSERT_TRUE(guider.connect(profile, [&](IndiMountGuider::ConnectionState state,
                                            const std::string& detail) {
        if (state == IndiMountGuider::ConnectionState::Connecting) {
            return;
        }
        if (!delivered.exchange(true)) {
            promise.set_value({static_cast<int>(state), detail});
        }
    }));

    ASSERT_EQ(future.wait_for(std::chrono::seconds(8)), std::future_status::ready);
    const auto result = future.get();
    EXPECT_EQ(result.first, static_cast<int>(IndiMountGuider::ConnectionState::Disconnected));
    EXPECT_FALSE(result.second.empty());
    EXPECT_FALSE(guider.is_connected());
    EXPECT_EQ(guider.state(), IndiMountGuider::ConnectionState::Disconnected);
    EXPECT_EQ(guider.profile().device, profile.device);
    guider.disconnect();
}

TEST(IndiMountGuiderTest, DestructorJoinsWorkerWhileConnecting) {
    auto guider = std::make_unique<IndiMountGuider>();
    MountProfile profile = simulator_mount_profile();
    profile.host = "192.0.2.1"; // TEST-NET-1: sin respuesta, connectServer espera al timeout
    profile.port = 7624;
    ASSERT_TRUE(guider->connect(profile));

    // Destruir mientras el worker sigue en connectServer(): debe unirse antes de
    // destruir el cliente INDI y no colgarse más allá del timeout (2 s).
    const auto start = std::chrono::steady_clock::now();
    guider.reset();
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - start)
                             .count();
    EXPECT_LT(elapsed, 8000);
}
