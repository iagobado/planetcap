# Roadmap de PlanetCap

Aplicación de captura planetaria de alto rendimiento en **C++20** para Linux (Debian 12), diseñada para eliminar las pausas de memoria/GC y ofrecer control de guiado (ST4 / INDI).

## Fase 0: Cimientos y CI/CD (Completada)
- [x] Estructura de carpetas (`/astronomia/planetcap`).
- [x] Repositorio en GitHub con **SHA-256**.
- [x] Configuración de `CMake` + `Ninja` + `GoogleTest`.
- [x] Pipeline de **GitHub Actions** (compilación + `cppcheck` + tests unitarios).

## Fase 1: Motor Core y Memoria (Completada)
Objetivo: Garantizar capturas a 100-300+ FPS sin fugas de memoria ni *allocations* en tiempo real, probando todo sin necesidad de hardware físico.
- [x] `FrameRingBuffer` SPSC *lock-free* pre-asignado en RAM (`include/planetcap/core/ring_buffer.hpp`).
- [x] Interfaz abstracta `ICamera` y `MockCamera` virtual (`include/planetcap/camera/`).
- [x] Escritor de vídeo **SER v3** (`include/planetcap/core/ser_writer.hpp`).
- [x] **Motor de captura multihilo (`CaptureEngine`):** Hilo productor (`ICamera` → `FrameRingBuffer`) + hilo consumidor (`FrameRingBuffer` → `SerWriter`).
- [x] **Benchmark local (`planetcap_bench`):** Medidos FPS sostenidos, uso de RAM y *dropped frames* en Debian 12 (i5-7200U / 32 GB RAM). Resultados (640x480 Mono8, 300 FPS objetivo, 10 s): 299.89 FPS captura/escritura, 0 frames dropeados, pico del ring 3/128, RSS/HWM ~43 MiB. `MockCamera` 320x240 sin ritmo: ~5028 FPS, 0 dropeados.

## Fase 2: Interfaz Gráfica Mínima Viable (UI)
Objetivo: Visualizar el stream de la `MockCamera` sin ahogar la CPU (Qt 5.15.8 nativo de Debian 12 o Dear ImGui + OpenGL).
- [ ] Ventana principal con tema oscuro / modo noche (rojo).
- [ ] Zona central de *Preview* acelerada por GPU (OpenGL).
- [ ] Panel de control: Ganancia, Exposición, ROI, Rec/Stop/Snapshot.
- [ ] Panel de estado: Histograma en tiempo real, FPS (captura vs. render), % de uso del `FrameRingBuffer`.

## Fase 3: Hardware Real (Cámaras Nativas e INDI)
Objetivo: Conectar cámaras físicas manteniendo intacto el `planetcap_core`.
- [ ] Adaptador de SDK nativo (ZWO ASI / QHY / Player One según cámara).
- [ ] Cliente genérico **INDI** (`libindi`) para cámaras no nativas.

## Fase 4: Guiado y Ayudas Planetarias
Objetivo: Herramientas específicas para sesión de telescopio.
- [ ] Control de montura vía **ST4** (a través del SDK de la cámara) y vía **INDI** (*PulseGuide*).
- [ ] Auto-guiado planetario por centroide (mantener el planeta centrado en el ROI).
- [ ] Ayuda al enfoque (cálculo de nitidez/contraste en tiempo real sobre el ROI).
- [ ] Asistente de **ADC** (medición de dispersión entre canales Rojo y Azul).
