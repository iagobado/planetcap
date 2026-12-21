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

### Bloque 2.0: Core de preview (Completado)
- [x] `IFrameWriter` (`include/planetcap/core/frame_writer.hpp`): interfaz abstracta de consumidor de frames (open/write_frame/close/is_open/frame_count/reserve_frames), con `SerColorId` trasladado aquí para romper el include circular con `SerWriter`.
- [x] `NullWriter` (`include/planetcap/core/null_writer.hpp`): sumidero sin E/S que cuenta frames; usado en preview sin grabación y en tests.
- [x] `SerWriter` ahora hereda de `IFrameWriter` (`override`/`final`), sin cambios de comportamiento (SER v3 intacto).
- [x] `CaptureEngine`: writer activo como `std::atomic<IFrameWriter*>` (`set_writer()` con `release`/`acquire`, sin `std::mutex`), permitiendo Rec/Stop en caliente; `PreviewBuffer*` opcional en el consumidor.
- [x] `PreviewBuffer` (`include/planetcap/core/preview_buffer.hpp`): doble slot *latest-wins* SPSC, pre-asignado, *allocation-free* y sin data races (CAS por slot), con `try_publish`/`try_read`.
- [x] `Histogram` (`include/planetcap/core/histogram.hpp`): `compute_histogram_mono8` sobre 256 bins en buffer del llamador, *allocation-free*.
- [x] Tests unitarios: `test_frame_writer.cpp`, `test_preview_buffer.cpp` (incluye estrés concurrente sin *tearing*), `test_histogram.cpp` y ampliación de `test_capture_engine.cpp` (preview + swap de writer). Suite: 19/19 en verde.

### Bloque 2.2: Secuencias de grabación y rutas automáticas (Completado)
- [x] Modelo de secuencia (`include/planetcap/core/sequence.hpp`): `CaptureStep` (objetivo + ROI/exposición/ganancia/formato + `frame_limit` y/o `duration_ms`), `CaptureSequence` (lista ordenada + `pause_between_ms` + `validate()`), `PixelFormatSpec`/`pixel_format_spec()` (mapeo `PixelFormat`→parámetros SER).
- [x] Rutas automáticas (`include/planetcap/core/capture_paths.hpp`): `{base}/{target}/{YYYY-MM-DD}/{target}_{HHMMSS}_{index:03d}.ser`, base por defecto `$HOME/capturas`, saneado de componentes.
- [x] `SequenceRunner` (`include/planetcap/core/sequence_runner.hpp`): ejecuta la secuencia paso a paso (configura cámara, crea carpeta, abre `SerWriter`, lanza `CaptureEngine`, respeta límite de frames o duración, pausa entre vídeos); `run(seq, stop_token)` bloqueante con parada ordenada; estado/progreso sondeables por *getters* (sin `std::function`). Sin Qt ni hardware real.
- [x] Tests unitarios: `tests/test_sequence.cpp` (mapeo de formatos, validación, rutas, vídeo único, multi-vídeo con pausa, límite por duración, aborto con SER válido, fallo por ROI > ring).

### Bloque 2.1: UI Qt (Completado)
- [x] Ventana principal con **conmutador de tema** (`src/ui/theme_manager.*`, `src/ui/main_window.*`): dos hojas QSS embebidas como recursos (`src/ui/themes/dark.qss`, `src/ui/themes/night_red.qss`, `src/ui/resources.qrc`) aplicadas por `ThemeManager` (`enum class Theme { Dark, NightRed }`, `apply`/`toggle`/callback `setOnThemeChanged`). Botón "Rojo nocturno" en la barra superior; histograma y preview (uniform `u_tint` rojo en el shader) adaptan sus colores al tema.
- [x] Zona central de *Preview* acelerada por GPU (OpenGL 3.3 Core, textura `GL_RED`/`GL_R8`; `src/ui/preview_widget.*`).
- [x] Panel de control: Ganancia, Exposición, ROI (informativo, fijo en caliente), Rec/Stop (swap `NullWriter`↔`SerWriter` con el motor parado) y Snapshot PNG (`src/ui/control_panel.*`).
- [x] Panel de estado: Histograma en tiempo real, FPS (captura vs. render), % de uso del `FrameRingBuffer` (`src/ui/histogram_widget.*`, `src/ui/preview_controller.*`). Se añadió `FrameRingBuffer::capacity()` para el % de ocupación.
- [x] Controlador de preview (`src/ui/preview_controller.*`): único lector del `PreviewBuffer` (~30 Hz), cálculo de histograma/FPS y snapshot PNG; `planetcap_core` sigue sin depender de Qt/OpenGL.
- [x] Pulido visual y accesibilidad: sliders sincronizados con `QSpinBox` (ganancia lineal `-1000..1000`; exposición logarítmica `1..1_000_000 µs`) con `QSignalBlocker`; estilos `QSlider` + `:focus`/`:hover` en `dark.qss`/`night_red.qss`; histograma acotado a `120–170 px`; atajos de teclado (`Espacio`/`R` Rec/Stop, `S` Snapshot, `T` tema) gestionados con un `event filter` que no roba la tecla a controles enfocados (botones, campos, spin boxes, combos, sliders o pestañas), mnemonics y `setAccessibleName`/`setAccessibleDescription`/`setTabOrder`. Orden de foco explícito en la barra lateral: Snapshot PNG → barra de pestañas (Grab/Foco/Guía) → contenido de la pestaña activa; `park_button_` incluido en la cadena de tabulación de Guía (deshabilitado en Fase 3/4, se omite mientras tanto).
- [x] Pestaña **Grab** (`src/ui/grab_panel.*`) bajo el histograma en un `QTabWidget`: carpeta base + vista previa de ruta, objetivo, modo (Libre/Único/Secuencia), límite (segundos/frames), nº de vídeos, pausa y checkbox "Aparcar montura (INDI Park)" (deshabilitado hasta Fase 3/4). `MainWindow` integra `SequenceRunner` sobre `std::jthread` (con `QTimer` de sondeo en la barra de estado `Cola: i/total (mm:ss)`, parada segura en `closeEvent`/destructor), grabación libre en ruta automática y reanudación del preview al terminar; estilos `QTabWidget`/`QComboBox`/`QLineEdit`/`QCheckBox` en ambas QSS.
- [x] Controles interactivos de preview (`src/ui/preview_widget.*`, `src/ui/main_window.*`): zoom **Fit / 100% / 200%** con letterbox y recorte centrado, **retícula** central opcional (colores según tema), **selección de ROI** arrastrando con el ratón (ignora arrastres < 16 px) y botón **ROI Máx**. El ROI se aplica de forma segura deteniendo/reiniciando el motor (`engine_.stop()` → `camera_.set_roi()` → `engine_.start()`), redondeando `x,y,w,h` a múltiplos de 2 y rechazando cambios durante grabación/secuencia; la etiqueta de ROI del panel se actualiza.
- [x] Indicador de exposición/saturación en `HistogramWidget`: `Max: XXX / 255 (YY%)` con el nivel más alto presente; se resalta en negrita + rojo cuando el pico alcanza saturación (`>= 99%`).
- [x] Pestaña **Foco** (`src/ui/focus_panel.*`, `src/ui/focus_graph.*`): medidor de nitidez en tiempo real (valor actual + pico desde el último reset + gráfica temporal `QPainter`), alimentado por `compute_focus_metric_mono8` (Tenengrad) desde `PreviewController` (~30 Hz, fuera del hilo de captura). Slider opcional de desenfoque simulado visible solo con `MockCamera` (`set_blur_radius`, `std::atomic` relaxed). Tema propagado a `FocusPanel`.
- [x] Pestaña **Guía** (`src/ui/guide_panel.*`, `include/planetcap/core/centroid.hpp`, `include/planetcap/core/guider.hpp`, `include/planetcap/core/mount_guider.hpp`, `include/planetcap/camera/mock_mount_guider.hpp`): **centroide** del planeta (`compute_centroid_mono8/mono16`, umbral automático `media + 2.5·σ`, *allocation-free*) calculado en `PreviewController`; **calibración** automática E/O/N/S con `QTimer` (hilo GUI) → `calibrate_guider()` (tasa px/s y ángulo de rotación); **auto-guiado** por `compute_guide_correction()` (zona muerta, agresividad, `max_pulse_ms`, `min_pulse_ms`) con fallback sin calibrar; pulsos manuales N/S/E/O; `IMountGuider` + `MockMountGuider` que desplaza el disco de `MockCamera` mediante offsets atómicos (deriva simulada congelable). El botón "Aparcar" queda deshabilitado (Fase 3/4). Al cambiar el origen a Desactivado o cerrar la ventana se aborta la calibración y se detienen los timers. Pulsos manuales también con **Shift+flechas** (↑/↓/→/←) y los `QDoubleSpinBox` (Agresividad/Zona muerta) estilados vía selector QSS `QAbstractSpinBox` con `:focus` visible. ST4/INDI reales pendientes de Fase 3/4.
- [x] Asistente de **ADC** (`include/planetcap/core/adc.hpp`, `src/ui/adc_panel.*`, `src/ui/adc_indicator.*`): `compute_adc_separation_rgb8()` calcula los centroides R/G/B y la separación R–B (distancia, Δx, Δy, ángulo) sobre frames RGB24, *allocation-free* y reutilizando el núcleo de `compute_centroid_mono8`; pestaña **ADC** con lectura numérica y diana visual `QPainter` (temas Dark/NightRed). `PreviewController` acepta RGB24: mide la dispersión sobre el frame original y convierte a luma (BT.601) en un buffer scratch pre-dimensionado para reutilizar histograma/nitidez/centroide/preview `GL_RED`/snapshots. `MockCamera` genera RGB24 con **dispersión simulada** (`set_dispersion_px()`, discos R/B desplazados ±d en X con aritmética `int32_t`; color y slider visibles solo con Mock). `MainWindow::applyColorMode()` cambia Mono8↔RGB24 deteniendo/reiniciando el motor (rechazado durante grabación, revirtiendo el checkbox con `QSignalBlocker`); ring y preview se dimensionan a 3 bpp y la grabación exige Mono8.
- [x] Tests: smokes headless `ui_smoke` (`planetcap --smoke`) y `ui_smoke_nightred` (`planetcap --smoke --theme nightred`), ambos con `QT_QPA_PLATFORM=offscreen`. Suite: 54/54 en verde (incluye `test_centroid.cpp`, `test_guider.cpp` y el test RGB24/ADC en `test_mock_camera.cpp`).
- Limitación MVP: preview y grabación en Mono8; RGB24 es un modo de prueba del asistente ADC disponible solo con `MockCamera`.

## Fase 3: Hardware Real (Cámaras Nativas e INDI)
Objetivo: Conectar cámaras físicas manteniendo intacto el `planetcap_core`.
- [ ] Adaptador de SDK nativo (ZWO ASI / QHY / Player One según cámara).
- [ ] Cliente genérico **INDI** (`libindi`) para cámaras no nativas.

## Fase 4: Guiado y Ayudas Planetarias
Objetivo: Herramientas específicas para sesión de telescopio.
- [ ] Control de montura vía **ST4** (a través del SDK de la cámara) y vía **INDI** (*PulseGuide*). **Parcial:** interfaz `IMountGuider` y montura simulada `MockMountGuider` implementadas y probadas; falta el transporte ST4/INDI real (Fase 3).
- [ ] Auto-guiado planetario por centroide (mantener el planeta centrado en el ROI). **Parcial:** centroide, calibración E/O/N/S y auto-guiado funcionando contra la montura simulada en la pestaña Guía; falta hardware real.
- [x] Ayuda al enfoque (cálculo de nitidez/contraste en tiempo real sobre el ROI): métrica **Tenengrad** (`compute_focus_metric_mono8/mono16`), pestaña **Foco** con valor actual/pico/gráfica temporal y desenfoque simulado para probar la curva desde la UI (pendiente: integración con motores de enfoque reales en Fase 3/4).
- [x] Asistente de **ADC** (medición de dispersión entre canales Rojo y Azul): `compute_adc_separation_rgb8()` + pestaña **ADC** con diana visual, probado end-to-end contra `MockCamera` en RGB24 con dispersión simulada. Pendiente para hardware real: disponer de frames RGB24 de la cámara nativa/INDI en Fase 3.
