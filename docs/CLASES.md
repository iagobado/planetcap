# PlanetCap — Resumen de Clases y Módulos

Documento **vivo**: se actualiza al completar cada fase/bloque (ver `docs/ROADMAP.md`).
Recoge las clases, interfaces y funciones públicas creadas, agrupadas por módulo.

> Regla de arquitectura: `planetcap_core` (módulos `core` y `camera`) **no** depende de Qt ni OpenGL.
> La UI (`src/ui/`) sí depende de Qt5 Widgets/Gui + OpenGL.

## Módulo `core` (`include/planetcap/core/`)

### `FrameHeader` (struct)
- **Ruta:** `include/planetcap/core/ring_buffer.hpp`
- **Propósito:** metadatos de un frame (`sequence_id`, `timestamp_ns`, `width`, `height`, `bytes_per_pixel`).
- **Notas:** copiable por valor; pensado para el *hot path*.

### `FrameRingBuffer`
- **Ruta:** `include/planetcap/core/ring_buffer.hpp`
- **Propósito:** cola SPSC *lock-free* pre-asignada (productor cámara → consumidor escritor).
- **API:** `try_push(header, span)` (false si lleno; incrementa `dropped_frames_`), `try_pop(header, span)`, `size()`, `dropped_frames()`, `max_frame_bytes()`, `capacity()`.
- **Concurrencia:** SPSC; índices atómicos con `release`/`acquire`; `dropped_frames_` en `relaxed` (contador independiente). Sin `std::mutex`.
- **Memoria:** *allocation-free* en `try_push`/`try_pop` (todo reservado en el constructor; `capacity_frames + 1` slots para distinguir lleno de vacío).

### `PreviewBuffer`
- **Ruta:** `include/planetcap/core/preview_buffer.hpp`
- **Propósito:** doble slot *latest-wins* para la vista previa (publica el consumidor, lee la GUI).
- **API:** `try_publish(header, span)`, `try_read(header, span)`, `max_frame_bytes()`.
- **Concurrencia:** SPSC sin mutex; un flag `busy_` por slot (CAS) impide que productor y lector toquen el mismo slot a la vez.
- **Memoria:** *allocation-free* tras el constructor (`2 * max_frame_bytes`).

### `IFrameWriter` (interfaz) + `SerColorId` (enum)
- **Ruta:** `include/planetcap/core/frame_writer.hpp`
- **Propósito:** consumidor abstracto de frames; `CaptureEngine` no depende de la implementación concreta.
- **API:** `open(...)`, `write_frame(header, span)`, `close()`, `is_open()`, `frame_count()`, `reserve_frames(n)`.
- **Notas:** `write_frame`/`close` los invoca únicamente el hilo consumidor del engine.

### `NullWriter`
- **Ruta:** `include/planetcap/core/null_writer.hpp`
- **Propósito:** `IFrameWriter` sin E/S (preview sin grabación y tests). Arranca abierto y cuenta frames.
- **Concurrencia:** no *thread-safe* (lo usa el hilo consumidor). **Memoria:** *allocation-free*.

### `SerWriter`
- **Ruta:** `include/planetcap/core/ser_writer.hpp`
- **Propósito:** vídeo SER v3 (cabecera 178 B + frames + tráiler de timestamps en ticks de 100 ns).
- **API:** implementa `IFrameWriter`; `close()` vuelca timestamps y reescribe `frame_count` en la cabecera.
- **Concurrencia:** no *thread-safe* con `write_frame`/`close`. **Memoria:** `reserve_frames()` evita realocaciones de `timestamps_` (la reserva `CaptureEngine::start()`).

### `compute_histogram_mono8` (función)
- **Ruta:** `include/planetcap/core/histogram.hpp`
- **Propósito:** histograma Mono8 de 256 bins sobre buffer aportado por el llamador.
- **Notas:** *allocation-free*; función pura (segura en cualquier hilo).

### `compute_focus_metric_mono8` / `compute_focus_metric_mono16` (funciones)
- **Ruta:** `include/planetcap/core/focus_metric.hpp` (header-only, inline)
- **Propósito:** métrica de nitidez **Tenengrad** (media de `Gx² + Gy²`, gradiente Sobel 3×3) sobre el interior de la imagen; mayor cuanto más nítida, normalizada por nº de píxeles (≈ independiente del tamaño del ROI). Mono16 asume little-endian (2 bytes/píxel).
- **Precondiciones:** `width, height >= 3` y span con `width*height` (Mono8) o `width*height*2` (Mono16) bytes; si no, o si el frame es plano, devuelve `0.0`.
- **Notas:** *allocation-free* (acumula en `uint64_t`), función pura/thread-safe; sin Qt/OpenGL. La UI de preview solo usa Mono8 (limitación MVP), pero la utilidad Mono16 queda lista y testeada.

### `PixelFormatSpec` (struct) + `pixel_format_spec` (función)
- **Ruta:** `include/planetcap/core/sequence.hpp`
- **Propósito:** mapear `camera::PixelFormat` a los parámetros que necesita el escritor SER (`bytes_per_pixel`, `pixel_depth_bits`, `SerColorId`).
- **Notas:** función pura/thread-safe. `Mono8/Mono16/RGB24` soportados; `Raw8/Raw16` devuelven `std::nullopt` (el patrón Bayer depende de la cámara).

### `CaptureStep` (struct) + `CaptureSequence`
- **Ruta:** `include/planetcap/core/sequence.hpp`
- **Propósito:** modelo de una secuencia de grabación. Cada `CaptureStep` es un vídeo (objetivo `target`, `roi`, `exposure_us`, `gain`, `pixel_format`, `frame_limit` o `duration_ms`, metadatos SER). `CaptureSequence` agrupa pasos ordenados + `pause_between_ms` y valida (`validate() -> std::optional<std::string>`).
- **Concurrencia:** no *thread-safe* (se configura antes de lanzar el runner). No está en el hot path.

### Rutas automáticas (`capture_paths.hpp`)
- **Ruta:** `include/planetcap/core/capture_paths.hpp`
- **Propósito:** construir las rutas en disco de cada vídeo: `capture_base_dir()` (`$HOME/capturas`), `date_folder()` (`YYYY-MM-DD`), `build_output_dir(base,target,tp)`, `build_output_path(base,target,index,tp)` → `{base}/{target}/{YYYY-MM-DD}/{target}_{HHMMSS}_{index:03d}.ser`.
- **Notas:** funciones puras/thread-safe (salvo `capture_base_dir`, que lee `$HOME`); saneado de componentes de ruta (evita `/` y `..`).

### `SequenceRunner`
- **Ruta:** `include/planetcap/core/sequence_runner.hpp`
- **Propósito:** ejecutar una `CaptureSequence` de forma automática (configurar cámara → crear carpeta → abrir `SerWriter` → lanzar `CaptureEngine` → respetar `frame_limit`/`duration_ms` → pausa entre vídeos).
- **API:** `run(sequence, std::stop_token = {})` (bloqueante, devuelve `true` si completó), `state()` (`SequenceState`), `current_step()`, `total_steps()`, `current_frames_written()`, `current_elapsed_ms()`, `last_output_path()`, `error()`, `base_dir()`.
- **Concurrencia:** `run()` corre en un solo hilo; getters numéricos/estado con `std::atomic` (release/acquire), textos con `std::mutex` interno (plano de control). Parada ordenada vía `stop_token` (drena ring y cierra el SER). Posee su propio `SerWriter`; no es *allocation-free* (no es hot path).

### `CaptureEngine`
- **Ruta:** `include/planetcap/core/capture_engine.hpp`
- **Propósito:** orquesta 2 hilos — productor (`ICamera::grab_frame` → `FrameRingBuffer`) y consumidor (`FrameRingBuffer` → `PreviewBuffer` opcional → `IFrameWriter` activo).
- **API:** `start(max_frames)`, `stop()`, `set_writer(IFrameWriter*)`/`writer()`, `is_running()`, contadores `grabbed_frames()`, `written_frames()`, `grab_errors()`, `write_errors()`, `dropped_frames()`.
- **Concurrencia:** `start`/`stop` serializados con `control_mu_`; *swap* de writer atómico (`release`/`acquire`); el productor no toma mutex ni reserva memoria. `stop()` une ambos hilos y deja vaciar el ring.
- **Precondiciones:** cámara/ring/writer viven más que el motor; `writer.is_open()` en `start()`; ROI/formato fijos durante la captura.

## Módulo `camera` (`include/planetcap/camera/`)

### `ICamera` (interfaz) + `PixelFormat`, `Roi`, `CameraInfo`, `GuideDirection`
- **Ruta:** `include/planetcap/camera/icamera.hpp`
- **Propósito:** abstracción de cámara (ciclo de vida, ROI, exposición, ganancia, formato, streaming y guiado ST4 opcional).
- **API:** `open`/`close`/`is_open`, `set_roi`/`get_roi`, `set_exposure_us`/`get_exposure_us`, `set_gain`/`get_gain`, `set_pixel_format`/`get_pixel_format`, `start_capture`/`stop_capture`, `grab_frame(header, buffer, timeout_ms)`, `pulse_guide(...)` (no soportado por defecto).
- **Notas:** `grab_frame` debe ser *allocation-free* y escribir en el buffer del llamador.

### `MockCamera`
- **Ruta:** `include/planetcap/camera/mock_camera.hpp`
- **Propósito:** cámara virtual para tests/UI; genera un disco planetario oscilante en Mono8 (640×480 por defecto).
- **API:** implementa `ICamera`; `grab_frame` dibuja en el buffer y rellena `FrameHeader` con `steady_clock`; `set_blur_radius(uint32_t)`/`get_blur_radius()` para **desenfoque simulado** (0 = borde duro original; >0 = borde radial suave de esa anchura en px) usado por el slider de la pestaña Foco.
- **Concurrencia:** `blur_radius_` es `std::atomic<uint32_t>` (`memory_order_relaxed`): la UI lo cambia mientras el hilo de captura ejecuta `grab_frame` (el radio se lee una vez por frame).
- **Memoria:** sin *allocations* en `grab_frame` (el desenfoque se dibuja con borde suave, sin buffers temporales).

## Módulo `ui` (`src/ui/`) — Fase 2 (Bloques 2.0/2.1)

### `Theme` (enum) + `ThemeManager`
- **Ruta:** `src/ui/theme_manager.hpp/.cpp` (hojas QSS en `src/ui/themes/`, embebidas vía `src/ui/resources.qrc`)
- **Propósito:** gestionar la apariencia de la UI. `Theme` = `{ Dark, NightRed }`; `ThemeManager` aplica estilo `Fusion` + `QPalette` + hoja QSS (`:/themes/dark.qss` / `:/themes/night_red.qss`) sobre `QApplication`.
- **API:** `ThemeManager(QApplication&)`, `apply(Theme)`, `toggle()`, `current()`, `resourcePath(Theme)`, `setOnThemeChanged(std::function<void(Theme)>)`.
- **Colores:** Dark → fondo `#121212`, paneles `#1E1E1E`, texto `#E0E0E0`; NightRed → fondo `#050000`, paneles `#140000`, texto/bordes `#C03030`/`#661111` (sin blancos/azules/verdes brillantes).
- **Notas:** notifica el cambio por callback (`std::function`, sin `Q_OBJECT`/moc). Tras crear `QApplication`; hilo GUI. No es *allocation-free* (cambio de tema es operación de UI, fuera del hot path).

### `PreviewWidget`
- **Ruta:** `src/ui/preview_widget.hpp/.cpp`
- **Propósito:** `QOpenGLWidget` que muestra el último frame Mono8 como textura `GL_RED`/`GL_R8` (GLSL 3.30) con zoom, retícula y selección interactiva de ROI.
- **API:** `uploadFrame(w, h, span)`, `clearFrame()`, `setTheme(Theme)`, `setZoomMode(ZoomMode)`/`zoomMode()` (`ZoomMode { Fit, Percent100, Percent200 }`), `setReticleVisible(bool)`/`reticleVisible()`, `setOnRoiSelected(std::function<void(int,int,int,int)>)`; sobreescribe `initializeGL()`/`paintGL()` y `mousePressEvent`/`mouseMoveEvent`/`mouseReleaseEvent`.
- **Render:** quad (triangle strip de 4 vértices) generado con `gl_VertexID` (sin VBO) con uniforms `u_rect` (NDC) y `u_uv` (sub-rectángulo UV). Preserva el aspect ratio (**letterbox**) y recorta centrado cuando el frame escalado no cabe (`Fit`/`100%`/`200%`). Reutiliza la textura con `glTexSubImage2D` si no cambian las dimensiones. El multiplicador `u_tint` (uniform `vec3`) tiñe el frame en NightRed (~`#C03030`) para no deslumbrar; el fondo se ajusta con `glClearColor`.
- **Overlays (`QPainter`):** cruceta central opcional y recuadro del arrastre de ROI en curso; colores según tema (en NightRed rojo oscuro, sin blancos/azules).
- **ROI:** arrastrar con el botón izquierdo sobre el frame; al soltar emite `(x, y, w, h)` en píxeles del frame mostrado (a través de zoom/letterbox). Arrastres con ancho o alto < 16 px lógicos se ignoran.
- **Notas:** hilo GUI (el del contexto GL). **MVP: solo Mono8.**

### `PreviewController`
- **Ruta:** `src/ui/preview_controller.hpp/.cpp`
- **Propósito:** único lector del `PreviewBuffer` (tick ~30 Hz con `QTimer`): lee el último frame, calcula histograma y **métrica de nitidez**, lo sube al `PreviewWidget` y al `HistogramWidget`, y publica métricas (`Stats`) cada ~250 ms; genera snapshots PNG.
- **API:** `start()`, `stop()`, `snapshot()` → `QString`; constructor con callbacks `std::function<void(const Stats&)> on_stats` y `std::function<void(double)> on_focus`; `struct Stats` (`capture_fps`, `render_fps`, `ring_usage_percent`, `ring_size`, `ring_capacity`, `grabbed`, `written`, `dropped`, `grab_errors`, `write_errors`).
- **Memoria:** buffer `frame_` pre-dimensionado y `bins_` de 256 → *allocation-free* por tick; la métrica de nitidez se calcula sobre el mismo span Mono8 (fuera del hilo de captura). Hilo GUI.

### `HistogramWidget`
- **Ruta:** `src/ui/histogram_widget.hpp/.cpp`
- **Propósito:** dibuja el histograma de 256 bins en `paintEvent()` e incluye un indicador de exposición/saturación.
- **API:** `setHistogram(const std::array<uint32_t,256>&)`, `setTheme(Theme)` (fondo/barras/texto; NightRed fondo `#050000`, barras/texto `#C03030`, saturación `#E05050`). Hilo GUI.
- **Indicador de exposición:** muestra `Max: XXX / 255 (YY%)` con el nivel más alto con bin no nulo; `YY = max_level * 100 / 255` (truncado). Si `YY >= 99` el texto se resalta en negrita + color de saturación.
- **Layout:** altura acotada a `120–170 px` (`setMinimumHeight(120)` / `setMaximumHeight(170)`) para reservar espacio vertical a futuras pestañas.

### `ControlPanel`
- **Ruta:** `src/ui/control_panel.hpp/.cpp`
- **Propósito:** panel de control de cámara: ganancia y exposición en vivo sobre `ICamera` mediante **slider + `QSpinBox` sincronizados**, ROI/formato informativos, botones Rec/Stop y Snapshot.
- **API:** `setRecording(bool)`, `setRoiLabel(const camera::Roi&)`, `setOnRecord/Stop/Snapshot(std::function<void()>)`. Hilo GUI.
- **Controles:** ganancia con slider lineal `-1000..1000`; exposición con slider **logarítmico** `0..600` mapeado a `1..1_000_000 µs` (`sliderToExposureUs`/`exposureUsToSlider`). La sincronización slider ⇄ spinbox usa `QSignalBlocker` para evitar bucles de feedback y llamadas duplicadas a `ICamera`.
- **Accesibilidad:** `setAccessibleName`/`setAccessibleDescription`/`setToolTip` en controles clave, `setTabOrder` lógico (slider ganancia → spinbox ganancia → slider exposición → spinbox exposición → Rec → Snapshot) y mnemónicos (`&Ganancia`, `&Exposición`, `&Snapshot PNG`).
- **ROI:** la etiqueta es informativa y se actualiza con `setRoiLabel()` cuando `MainWindow` aplica un ROI (selección en el preview o botón "ROI Máx"). El cambio real del ROI lo realiza `MainWindow` deteniendo/reiniciando la captura.

### `GrabPanel`
- **Ruta:** `src/ui/grab_panel.hpp/.cpp`
- **Propósito:** pestaña **Grab** del panel derecho: configuración de captura y secuencias (widget de datos puro, sin lógica de captura).
- **Controles:** carpeta base (`QLineEdit` + botón `…` con `QFileDialog`), vista previa de ruta automática, objetivo editable (`QComboBox` con sugerencias en orden desde el Sol: Sol, Mercurio, Venus, Luna, Marte, Jupiter, Saturno, Urano, Neptuno, Pluton; sin tildes porque `sanitize_component()` solo admite `[A-Za-z0-9_-]`), modo `GrabMode { Libre, Single, Sequence }`, tipo de límite (Segundos/Frames) + valor, nº de vídeos, pausa, y checkbox "Aparcar montura (INDI Park)" deshabilitado hasta la Fase 3/4.
- **API:** `mode()`, `baseDir()`, `target()`, `limitIsFrames()`, `limitValue()`, `videoCount()`, `pauseSeconds()`. La vista previa de ruta usa `core::build_output_dir()` y se actualiza al cambiar carpeta/objetivo.
- **Estado:** `applyModeEnabledState()` habilita/deshabilita límite (solo Único/Secuencia) y vídeos/pausa (solo Secuencia); `applyLimitTypeState()` ajusta rango/sufijo/valor por defecto (30 s / 1000 frames). `setBusy(bool)` deshabilita los campos y añade el aviso `(deshabilitado durante una grabación/secuencia)` a sus tooltips mientras hay captura/secuencia activa (el checkbox de aparcado no se toca); al salir de busy se reaplica `applyModeEnabledState()`.
- **Accesibilidad:** `setAccessibleName`/`setAccessibleDescription`/`setToolTip` y `setTabOrder` lógico. Hilo GUI.

### `FocusGraph`
- **Ruta:** `src/ui/focus_graph.hpp/.cpp`
- **Propósito:** sparkline `QPainter` de la evolución temporal de la nitidez; buffer circular pre-asignado de 512 muestras (sin allocations por tick) y auto-escala Y entre 0 y el máximo visible.
- **API:** `pushSample(double)` (valores negativos/NaN → 0), `reset()`, `setTheme(Theme)`, `sampleCount()`. Colores por tema (Dark fondo `#121212`/línea `#DC3C3C`; NightRed fondo `#050000`/línea `#C03030`). Hilo GUI.

### `FocusPanel`
- **Ruta:** `src/ui/focus_panel.hpp/.cpp`
- **Propósito:** pestaña **Foco** del panel derecho: valor de nitidez actual, pico desde el último reset, botón "Reset pico", gráfica `FocusGraph` y slider opcional de desenfoque simulado (visible solo con `MockCamera`).
- **API:** `addSample(double)` (actualiza etiquetas, pico y gráfica), `reset()`, `setTheme(Theme)`, `showBlurSlider(bool, uint32_t)`, `setOnBlurChanged(std::function<void(uint32_t)>)`.
- **Accesibilidad:** `setAccessibleName`/`setToolTip` en etiquetas, botón, slider y gráfica; `setTabOrder` Reset → slider. Hilo GUI; `addSample()` no reserva memoria.

### `MainWindow`
- **Ruta:** `src/ui/main_window.hpp/.cpp`
- **Propósito:** ventana principal: barra superior con conmutador de tema + preview OpenGL central + panel de control + `QTabWidget` (pestaña **Grab** bajo el histograma) + barra de estado con el progreso de la cola de captura.
- **API:** constructor con referencias a `ICamera`, `FrameRingBuffer`, `SerWriter`, `NullWriter`, `PreviewBuffer`, `CaptureEngine` y `ThemeManager`; `~MainWindow()` y `closeEvent()` para cierre seguro.
- **Tema:** `QToolBar` superior con botón checkable "Rojo nocturno" → `ThemeManager::toggle()`; `updateTheme(Theme)` sincroniza el botón y llama a `setTheme()` de `HistogramWidget`, `PreviewWidget` y `FocusPanel`.
- **Pestaña Foco:** `QTabWidget` aloja `GrabPanel` ("Grab") y `FocusPanel` ("Foco"). El foco se alimenta del callback `on_focus` de `PreviewController` → `FocusPanel::addSample()`. Si la cámara es una `MockCamera` (`dynamic_cast`, acotado a simulación), se muestra su slider de desenfoque y se conecta a `MockCamera::set_blur_radius()`.
- **Controles de preview:** en la `QToolBar` superior, botones exclusivos `Fit`/`100%`/`200%` (`QButtonGroup` → `PreviewWidget::setZoomMode`), botón checkable `Retícula` (`setReticleVisible`) y botón `ROI Máx` (`applyFullRoi`); orden de tabulación encadenado tras el conmutador de tema.
- **ROI seguro:** `applyRoi(x,y,w,h)` traduce coordenadas locales del frame a absolutas sumando el offset del ROI actual, redondea `x,y,w,h` a múltiplos de 2 (sensores Bayer), valida contra `CameraInfo::max_width/max_height` y aplica el cambio con `engine_.stop()` → `camera_.set_roi()` → `engine_.start()` (evita la data race de `set_roi` frente a `grab_frame`). `applyFullRoi()` restablece el ROI completo del sensor. Durante grabación/secuencia el cambio se rechaza con un mensaje en la barra de estado.
- **Rec/Stop (`ActiveCapture { None, Libre, Sequence }`):** en modo **Libre** hace `stop()` → crea la carpeta y abre `SerWriter` → `set_writer()` → `start()` sobre la ruta automática `{base}/{target}/{YYYY-MM-DD}/{target}_{HHMMSS}_000.ser`. En modo **Único/Secuencia** construye una `CaptureSequence` (`buildSequence()`), la valida y la ejecuta en un `core::SequenceRunner` sobre un `std::jthread`; el preview se reanuda al terminar (`camera.start_capture()` + `engine.start()` con `NullWriter`).
- **Cola/secuencia:** `QTimer` (~200 ms) → `onSequencePoll()` actualiza la barra de estado (`Cola: i/total (mm:ss)`), une el hilo y restaura el preview al completar/detener/fallar. `stopSequence()` señaliza `request_stop()`; `closeEvent()`/`~MainWindow()` hacen `request_stop()` + `join()` para no cortar a medias el SER. `runner_` se declara antes que `sequence_thread_` (el `jthread` se une antes de liberar el runner).
- **Atajos:** `QShortcut` de ventana — **Espacio** y **R** → `toggleRecording()` (Rec/Stop), **S** → `takeSnapshot()`, **T** → `theme_.toggle()`.
- **Estado:** etiquetas FPS/ring/dropped/errores; `queue_label_` persistente en la `QStatusBar`. Mientras hay captura activa deshabilita `GrabPanel`.
- **Notas:** no posee los objetos de core (viven más que la ventana). Hilo GUI para la UI; el `SequenceRunner` corre en su `std::jthread`.

### `main` (`src/ui/main.cpp`)
- **Propósito:** punto de entrada: fija `QSurfaceFormat` 3.3 Core, crea `QApplication`, instancia `ThemeManager` y aplica el tema inicial (`Dark` por defecto; `--theme nightred` para arrancar en rojo nocturno), monta cámara/ring/writers/preview/engine, muestra `MainWindow`, arranca el motor y hace cierre ordenado en `aboutToQuit`. Flag `--smoke` para el smoke test headless (auto-cierre a 500 ms).

## Tests por módulo (`tests/`)
- `test_ring_buffer.cpp` → `RingBufferTest` (`FrameRingBuffer`: orden, drop, `capacity()`).
- `test_mock_camera.cpp` → `MockCameraTest` (`MockCamera`, incl. desenfoque simulado y su efecto en la métrica de foco).
- `test_ser_writer.cpp` → `SerWriterTest` (`SerWriter`).
- `test_frame_writer.cpp` → `NullWriterTest` + `FrameWriterInterfaceTest` (`NullWriter`, `IFrameWriter`).
- `test_preview_buffer.cpp` → `PreviewBufferTest` (`PreviewBuffer`, incl. estrés sin *tearing*).
- `test_histogram.cpp` → `HistogramTest` (`compute_histogram_mono8`).
- `test_focus_metric.cpp` → `FocusMetricTest` (`compute_focus_metric_mono8/mono16`: vacío/plano, desenfoque, independencia de tamaño, Mono16).
- `test_capture_engine.cpp` → `CaptureEngineTest` (`CaptureEngine`, incl. swap de writer y preview).
- `ui_smoke` (ctest) → `planetcap --smoke` headless (`QT_QPA_PLATFORM=offscreen;LIBGL_ALWAYS_SOFTWARE=1`).
- `ui_smoke_nightred` (ctest) → `planetcap --smoke --theme nightred` (valida la carga del QSS rojo embebido en recursos).