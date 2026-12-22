// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#include "mount_profile_store.hpp"

#include <QDir>
#include <QStandardPaths>

namespace planetcap::ui {

QString mountProfilesFilePath() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    if (dir.isEmpty()) {
        return {};
    }
    QDir qdir;
    if (!qdir.mkpath(dir)) {
        return {};
    }
    return QDir(dir).filePath(QStringLiteral("mount_profiles.conf"));
}

std::vector<core::MountProfile> loadMountProfiles() {
    const QString path = mountProfilesFilePath();
    if (path.isEmpty()) {
        return core::default_mount_profiles();
    }
    return core::load_mount_profiles(path.toStdString());
}

bool saveMountProfiles(std::span<const core::MountProfile> profiles) {
    const QString path = mountProfilesFilePath();
    if (path.isEmpty()) {
        return false;
    }
    return core::save_mount_profiles(path.toStdString(), profiles);
}

} // namespace planetcap::ui
