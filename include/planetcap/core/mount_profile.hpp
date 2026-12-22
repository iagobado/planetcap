// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Jaime Soto Cortés

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace planetcap::core {

// Perfil de conexión a una montura vía INDI (libindi).
//
// `serial_port` y `baud` se almacenan en el perfil para configurar el driver
// serie (p. ej. indi_eqmod_telescope) en una fase posterior; de momento son
// informativos y no se envían al driver al conectar.
//
// Concurrencia: no es *thread-safe*; se carga, edita y persiste desde el hilo
// GUI (o antes de lanzar hilos de captura). No está en el hot path, por lo que
// puede reservar memoria.
struct MountProfile {
    std::string name = "EQMod";                       // Nombre visible del perfil
    std::string host = "localhost";                   // Host de indiserver
    uint16_t port = 7624;                             // Puerto de indiserver
    std::string device = "EQMod Mount";               // Nombre del dispositivo INDI
    std::string serial_port = "/dev/ttyUSB0";         // Puerto serie del driver (informativo)
    int baud = 115200;                                // Baudios del driver (informativo)
    std::string indi_driver = "indi_eqmod_telescope"; // Driver que arranca indiserver
};

// Perfil para el simulador de telescopio de INDI (sin hardware real).
[[nodiscard]] MountProfile simulator_mount_profile();

// Perfil por defecto para una montura EQMod real (localhost:7624).
[[nodiscard]] MountProfile default_mount_profile();

// Perfiles por defecto cuando no hay fichero de configuración válido
// (simulador + EQMod).
[[nodiscard]] std::vector<MountProfile> default_mount_profiles();

// Valida los campos mínimos para poder conectar: `name`, `host` y `device` no
// vacíos, `port` en 1..65535 y `baud` > 0. `indi_driver` puede estar vacío si
// el usuario conecta a un indiserver externo. Función pura/thread-safe.
[[nodiscard]] bool valid_mount_profile(const MountProfile& profile) noexcept;

// Serializa perfiles a texto plano (formato clave=valor con secciones
// `[profile]`). Los saltos de línea en los valores se sustituyen por espacios.
// Función pura/thread-safe.
[[nodiscard]] std::string serialize_mount_profiles(std::span<const MountProfile> profiles);

// Parsea el texto producido por serialize_mount_profiles(). Ignora líneas en
// blanco, comentarios (`#`) y claves desconocidas; descarta perfiles inválidos.
// Función pura/thread-safe.
[[nodiscard]] std::vector<MountProfile> parse_mount_profiles(std::string_view text);

// Carga perfiles desde `path`. Si el fichero no existe, no se puede leer o no
// contiene ningún perfil válido, devuelve default_mount_profiles().
[[nodiscard]] std::vector<MountProfile> load_mount_profiles(const std::string& path);

// Guarda los perfiles en `path` (crea los directorios padre si faltan).
// Devuelve false ante cualquier error de E/S.
bool save_mount_profiles(const std::string& path, std::span<const MountProfile> profiles);

} // namespace planetcap::core
