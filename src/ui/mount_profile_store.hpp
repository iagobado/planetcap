// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include "planetcap/core/mount_profile.hpp"

#include <QString>

#include <span>
#include <vector>

namespace planetcap::ui {

// Persistencia de perfiles de montura en QStandardPaths::AppConfigLocation.
//
// El fichero es `<AppConfigLocation>/mount_profiles.conf`; el directorio se
// crea si no existe (QDir::mkpath). La serialización/parseo viven en
// planetcap::core (sin Qt); aquí solo se resuelve la ruta de la app.
//
// Uso: hilo GUI (requiere QCoreApplication para resolver QStandardPaths).
[[nodiscard]] QString mountProfilesFilePath();

// Carga los perfiles; si no hay fichero o está vacío/corrupto devuelve los
// perfiles por defecto de core::default_mount_profiles().
[[nodiscard]] std::vector<core::MountProfile> loadMountProfiles();

// Guarda los perfiles; devuelve false si no se puede resolver la ruta o
// escribir el fichero.
bool saveMountProfiles(std::span<const core::MountProfile> profiles);

} // namespace planetcap::ui
