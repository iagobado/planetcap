# PlanetCap

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](./LICENSE)

Aplicación de **captura planetaria de alto rendimiento** en **C++20 / Qt 5.15** para Linux (Debian 12), pensada para sesiones nocturnas con telescopio. El núcleo (`planetcap_core`) está aislado de Qt/OpenGL y de los SDKs de hardware para poder testearse sin cámara física.

## Características principales

- **Motor de captura multihilo y sin bloqueos:** `FrameRingBuffer` SPSC pre-asignado, `CaptureEngine` con hilo productor (`ICamera` → ring) + consumidor (ring → `IFrameWriter`), `PreviewBuffer` de doble slot *latest-wins* y sin *allocations* en el hot path.
- **Grabación SER v3:** grabación libre con cronómetro y secuencias (`CaptureSequence` + `SequenceRunner`) con rutas automáticas `{base}/{target}/{YYYY-MM-DD}/{target}_{HHMMSS}_{index:03d}.ser`.
- **Preview OpenGL 3.3 Core** (~30 Hz) con zoom Fit/100%/200%, retícula opcional, selección interactiva de ROI y snapshot PNG.
- **Herramientas planetarias:**
  - **Foco:** métrica Tenengrad en tiempo real (valor, pico y gráfica).
  - **ADC:** medición de dispersión cromática R–B sobre frames RGB24 con diana visual.
  - **Guía:** centroide automático, calibración E/O/N/S y auto-guiado por pulsos con montura simulada (`MockMountGuider`), **ST4** (cámaras ZWO ASI) e **INDI** (*PulseGuide*, Park e `indiserver` con perfiles persistentes).
- **Dos temas:** Oscuro (por defecto) y Rojo Nocturno (`--theme nightred`), ambos con QSS embebido.
- **Cámaras:** `MockCamera` (simulación siempre disponible) y adaptador nativo **ZWO ASI** opcional.

## Arquitectura

| Ruta | Contenido |
|------|-----------|
| `include/planetcap/core/`, `src/core/` | Núcleo sin Qt/OpenGL: ring buffer, motores de captura, SER, secuencias, histograma, centroide, guiado, perfiles de montura. |
| `include/planetcap/camera/`, `src/camera/` | Interfaz `ICamera`, `MockCamera`, `IMountGuider` y `MockMountGuider`. |
| `src/asi/` | Biblioteca estática `planetcap_asi`: `AsiCamera` y `AsiSt4Guider` sobre el SDK C `ASICamera2` (opcional). |
| `src/indi/` | Biblioteca estática `planetcap_indi`: cliente `IndiMountGuider` sobre `libindi` (opcional). |
| `src/ui/` | Interfaz Qt 5.15: `MainWindow`, `PreviewWidget`, paneles de control y pestañas Grab/Foco/ADC/Guía. |
| `tests/` | Tests unitarios GoogleTest y smokes headless (`ui_smoke`, `ui_smoke_nightred`). |
| `docs/` | `ROADMAP.md`, `UI_DESIGN.md`, `CLASES.md`. |

## Requisitos

- Linux (probado en Debian 12 x86_64), compilador con soporte **C++20**, **CMake ≥ 3.22** y **Ninja**.
- **Qt 5.15** (`Widgets`, `Gui`) para el ejecutable `planetcap`.
- **GoogleTest** para los tests.
- Opcionales:
  - `libindi` (2.0.3 en Debian 12) → soporte INDI (`planetcap_indi`).
  - SDK C de ZWO ASI (`ASICamera2.h` + `libASICamera2`) → soporte nativo de cámara/ST4 (`planetcap_asi`).

## Compilación y tests

```bash
cmake -B build -G Ninja
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Comprobación estática (opcional pero recomendada):

```bash
cppcheck --enable=warning,performance,portability --std=c++20 \
  --error-exitcode=1 -I include -I src/asi -I src/ui src/
```

Opciones de CMake:

| Opción | Por defecto | Efecto |
|--------|-------------|--------|
| `PLANETCAP_WITH_INDI` | `ON` | Compila `planetcap_indi` si `libindi` está disponible. |
| `PLANETCAP_WITH_ZWO_ASI` | `ON` | Compila `planetcap_asi` si el SDK ZWO está disponible. |
| `PLANETCAP_BUILD_UI` | `ON` | Construye el ejecutable Qt si Qt5 está disponible. |

Si falta alguna dependencia opcional, CMake lo avisa y continúa sin ella (p. ej. `-DPLANETCAP_WITH_ZWO_ASI=OFF`).

## Ejecución

```bash
./build/planetcap                    # tema oscuro
./build/planetcap --theme nightred   # tema rojo nocturno
QT_QPA_PLATFORM=offscreen ./build/planetcap --smoke   # smoke test headless
```

### Nota para cámaras ZWO ASI

Para abrir la cámara USB como usuario normal, el SDK ZWO requiere las reglas udev `asi.rules` del fabricante, instaladas en `/lib/udev/rules.d/` o `/etc/udev/rules.d/`. Sin ellas, ejecuta con permisos adecuados.

## Estado de los tests

Suite actual: **74/74** tests en verde con soporte INDI + ZWO ASI; **72/72** si el SDK ZWO no está disponible (las pruebas puras de ASI corren igualmente). El detalle por módulo está en `docs/CLASES.md` y el estado de las fases en `docs/ROADMAP.md`.

## Licencia

PlanetCap está desarrollado por **Jaime Soto Cortés** y se distribuye bajo la **GNU General Public License v3.0 (GPL-3.0)**. El texto completo de la licencia está en [`LICENSE`](./LICENSE).

Todos los archivos fuente (`.hpp` y `.cpp`) incluyen en su cabecera el identificador SPDX `// SPDX-License-Identifier: GPL-3.0-or-later` y la línea `// Copyright (C) 2026 Jaime Soto Cortés`.
