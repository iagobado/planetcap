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

### `Centroid` (struct) + `compute_centroid_mono8` / `compute_centroid_mono16` (funciones)
- **Ruta:** `include/planetcap/core/centroid.hpp` (header-only, inline)
- **Propósito:** centro de masa de una mancha brillante (planeta) en píxeles (`x` derecha, `y` abajo): `Centroid { double x, y; uint64_t pixels; double total_intensity; }`. Pondera por el exceso de intensidad `(v − umbral)` de los píxeles que superan estrictamente el umbral.
- **Umbral:** `threshold == 0` ⇒ automático `media + 2.5·σ` sobre toda la imagen (dos pasadas, determinista); `threshold > 0` ⇒ fijo. Mono16 asume little-endian.
- **Precondiciones/salida:** devuelve `std::nullopt` si no hay píxeles sobre el umbral, si hay menos de `min_pixels` (por defecto 4, evita confundir píxel caliente/ruido con señal) o si el span es corto.
- **Notas:** *allocation-free* (varias pasadas sin buffers temporales), función pura/thread-safe; sin Qt/OpenGL.

### `AdcSeparation` (struct) + `compute_adc_separation_rgb8` (función)
- **Ruta:** `include/planetcap/core/adc.hpp` (header-only, inline)
- **Propósito:** medir la dispersión atmosférica entre los canales Rojo y Azul de un frame RGB8 (3 bytes/píxel intercalados R,G,B). `AdcSeparation { Centroid r, g, b; double dx, dy; double distance_px; double angle_deg; }`, con `dx = b.x − r.x`, `dy = b.y − r.y`, `distance_px = hypot(dx, dy)` y `angle_deg` de `atan2(dy, dx)` normalizado a `[0, 360)` (0° = azul a la derecha del rojo, 90° = azul debajo).
- **Implementación:** reutiliza el núcleo `detail::compute_centroid_impl` de `centroid.hpp` sobre cada canal (mismo umbral automático `media + 2.5·σ` si `threshold == 0` y mismo `min_pixels`). G es informativo: si no tiene señal se deja a cero y no invalida el resultado.
- **Precondiciones/salida:** `std::nullopt` si `width/height == 0`, si el span es menor que `width*height*3`, o si R o B no alcanzan `min_pixels`. *Allocation-free*, función pura/thread-safe; sin Qt/OpenGL.

### `GuideVector`, `GuiderConfig`, `CalibrationMeasurement`, `GuiderCalibration`, `GuideCorrection` (structs) + `GuideOrigin` (enum)
- **Ruta:** `include/planetcap/core/guider.hpp` (header-only, inline)
- **Propósito:** tipos y matemática del guiado planetario por centroide.
  - `GuideVector { double x, y; }` (px o px/s).
  - `GuideOrigin { Disabled, Mock, St4, Indi }`.
  - `GuiderConfig { aggressiveness_percent=100, dead_zone_px=0.5, max_pulse_ms=500, min_pulse_ms=10, pulse_interval_ms=1000, manual_pulse_ms=200 }`.
  - `CalibrationMeasurement` (desplazamientos E/O/N/S + duración de pulso de cada uno).
  - `GuiderCalibration { valid, ra_rate_px_s, dec_rate_px_s, ra_dir, dec_dir, angle_deg }`.
  - `GuideCorrection { int32_t ra_ms, dec_ms }` (`ra_ms > 0` ⇒ Este, `< 0` ⇒ Oeste; `dec_ms > 0` ⇒ Norte, `< 0` ⇒ Sur).
- **Funciones:** `calibrate_guider(measurement) -> std::optional<GuiderCalibration>` (media simétrica `(E−O)/2` y `(N−S)/2`; `std::nullopt` si alguna duración es 0 o un eje no responde), `compute_guide_correction(err_x, err_y, cal, cfg)` (zona muerta sobre `hypot(err)`, proyección en ejes calibrados, corrección opuesta al error escalada por agresividad, clamp a `max_pulse_ms` y descarte por `min_pulse_ms`), `compute_guide_correction_fallback(err_x, err_y, cfg)` (pulso `manual_pulse_ms` sobre el eje dominante sin calibrar).
- **Notas:** *allocation-free*, funciones puras/thread-safe.

### `IMountGuider` (interfaz)
- **Ruta:** `include/planetcap/core/mount_guider.hpp`
- **Propósito:** abstracción del control de montura para guiado (ST4 vía SDK de cámara, INDI PulseGuide, o montura simulada), reutilizando `camera::GuideDirection`.
- **API:** `origin() -> GuideOrigin`, `pulse(GuideDirection, uint32_t duration_ms) -> bool`, `park() -> bool` (por defecto `false`: no soportado), `is_connected() const noexcept -> bool` (por defecto `true`: monturas simuladas siempre listas).
- **Notas:** mantiene el hardware real fuera del core/UI; permite testear el guiado contra `MockMountGuider` en CI.

### `MountProfile` (struct) + funciones de perfiles INDI
- **Ruta:** `include/planetcap/core/mount_profile.hpp`, `src/core/mount_profile.cpp`
- **Propósito:** perfil de conexión de una montura vía INDI: `name` (visible), `host`, `port` (7624), `device` (p. ej. `EQMod Mount`), `serial_port`, `baud` (por ahora informativos: no se envían al driver) e `indi_driver` (ejecutable que lanza indiserver, p. ej. `indi_eqmod_telescope`).
- **Funciones:** `simulator_mount_profile()`, `default_mount_profile()`, `default_mount_profiles()` (simulador + EQMod), `valid_mount_profile()` (`name`/`host`/`device` no vacíos, `port` 1..65535, `baud` > 0; `indi_driver` opcional), `serialize_mount_profiles(span)` / `parse_mount_profiles(string_view)` (formato clave=valor con secciones `[profile]`, ignora comentarios/claves desconocidas y descarta perfiles inválidos), `load_mount_profiles(path)` (devuelve los perfiles por defecto si no hay fichero/corrupto) y `save_mount_profiles(path, span)` (crea directorios padre; `false` ante error de E/S).
- **Notas:** *allocation-free* no (no es hot path). Serialización/parseo son funciones puras/thread-safe; la carga/guardado no es thread-safe y se usa desde el hilo GUI. `planetcap_core` sigue sin depender de Qt.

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
- **API:** `start(max_frames)`, `stop()`, `set_writer(IFrameWriter*)`/`writer()`, `set_camera(camera::ICamera*)`/`camera()`, `is_running()`, contadores `grabbed_frames()`, `written_frames()`, `grab_errors()`, `write_errors()`, `dropped_frames()`.
- **Concurrencia:** `start`/`stop` serializados con `control_mu_`; *swap* de writer atómico (`release`/`acquire`) y cámara activa como `std::atomic<camera::ICamera*>` (`set_camera()` con `release`, productor lo observa con `acquire`); el productor no toma mutex ni reserva memoria. `stop()` une ambos hilos y deja vaciar el ring. `set_camera()` debe llamarse con el motor parado (`stop() → swap → set_camera() → start()`).
- **Precondiciones:** cámara/ring/writer viven más que el motor; `writer.is_open()` en `start()`; ROI/formato fijos durante la captura y `ring.max_frame_bytes()` cubre el frame máximo de la cámara activa.

## Módulo `camera` (`include/planetcap/camera/`)

### `ICamera` (interfaz) + `PixelFormat`, `Roi`, `CameraInfo`, `GuideDirection`
- **Ruta:** `include/planetcap/camera/icamera.hpp`
- **Propósito:** abstracción de cámara (ciclo de vida, ROI, exposición, ganancia, formato, streaming y guiado ST4 opcional).
- **API:** `open`/`close`/`is_open`, `set_roi`/`get_roi`, `set_exposure_us`/`get_exposure_us`, `set_gain`/`get_gain`, `set_pixel_format`/`get_pixel_format`, `start_capture`/`stop_capture`, `grab_frame(header, buffer, timeout_ms)`, `pulse_guide(...)` (no soportado por defecto).
- **Notas:** `grab_frame` debe ser *allocation-free* y escribir en el buffer del llamador.

### `MockCamera`
- **Ruta:** `include/planetcap/camera/mock_camera.hpp`
- **Propósito:** cámara virtual para tests/UI; genera un disco planetario oscilante en Mono8 (640×480 por defecto) o RGB24.
- **API:** implementa `ICamera`; `grab_frame` dibuja en el buffer y rellena `FrameHeader` con `steady_clock`; `set_pixel_format()` acepta `Mono8` y `RGB24` (rechaza el resto); `set_blur_radius(uint32_t)`/`get_blur_radius()` para **desenfoque simulado** (0 = borde duro original; >0 = borde radial suave de esa anchura en px) usado por el slider de la pestaña Foco; `set_center_offset(dx,dy)`/`nudge_center(dx,dy)`/`center_offset_x()/y()` para **desplazar el disco** (simula deriva y pulsos de guiado; por defecto `(0,0)`); `set_drift_enabled(bool)`/`drift_enabled()` para **congelar la oscilación** simulada (por defecto `true`; el panel Guía la congela durante calibración/auto-guiado); `set_dispersion_px(int32_t)`/`get_dispersion_px()` para **dispersión simulada** en RGB24 (el disco rojo se desplaza −d y el azul +d en X, verde centrado ⇒ separación R–B = 2·d px a 0°; los centros se calculan en `int32_t` con signo para evitar desbordamientos en los bordes).
- **Concurrencia:** `blur_radius_` (`std::atomic<uint32_t>`), `offset_x_`/`offset_y_` (`std::atomic<int32_t>`), `dispersion_px_` (`std::atomic<int32_t>`) y `drift_enabled_` (`std::atomic<bool>`) en `memory_order_relaxed`: la UI los cambia mientras el hilo de captura ejecuta `grab_frame` (se leen una vez por frame).
- **Memoria:** sin *allocations* en `grab_frame` (el desenfoque se dibuja con borde suave, sin buffers temporales; `bytes_per_pixel` es 1 en Mono8 y 3 en RGB24).

### `MockMountGuider`
- **Ruta:** `include/planetcap/camera/mock_mount_guider.hpp`
- **Propósito:** implementación simulada de `core::IMountGuider` que traduce cada pulso en un desplazamiento del disco de `MockCamera` (`rate_px_s` px/s, `angle_deg` de rotación de la cámara; por defecto 10 px/s y 0°).
- **Convención (y hacia abajo):** Este = `(+cos θ, +sin θ)`, Oeste = −Este, Norte = `(+sin θ, −cos θ)`, Sur = −Norte; `θ=0` ⇒ Este = `+x`, Norte = `−y` (arriba).
- **API:** `origin() == GuideOrigin::Mock`, `pulse(direction, duration_ms)` → `nudge_center(round(rate·t·dir))`; `rate_px_s()`, `angle_deg()`.
- **Concurrencia:** no *thread-safe* por sí misma (se usa desde el hilo GUI); el desplazamiento se aplica con átomicos de `MockCamera` (seguro frente al hilo de captura).

## Módulo `indi` (`src/indi/`) — integración con libindi (opcional)

### `IndiMountGuider`
- **Ruta:** `src/indi/indi_mount_guider.hpp`, `src/indi/indi_mount_guider.cpp` (biblioteca estática `planetcap_indi`, solo si CMake detecta libindi; se enlaza `-lindiclient` explícitamente)
- **Propósito:** implementación de `core::IMountGuider` sobre libindi para monturas INDI: `pulse()` envía `TELESCOPE_TIMED_GUIDE_NS`/`TELESCOPE_TIMED_GUIDE_WE` (ambos elementos del eje en un único vector, con el eje opuesto a 0) y `park()` envía `TELESCOPE_PARK` (`PARK`/`UNPARK`). El cliente interno (subclase de `INDI::BaseClient`) detecta la propiedad `CONNECTION` del dispositivo, envía `CONNECT=On` y espera a que el driver confirme `IPS_OK` y defina las propiedades de guiado antes de marcar `Connected`; si `CONNECTION` pasa a `IPS_ALERT` o indiserver cae, lo reporta por callback.
- **API:** `connect(profile, StateCallback = {})` (asíncrono: `std::jthread` que ejecuta `connectServer()` con timeout de 2 s y espera hasta 6 s a que el dispositivo INDI conecte; `false` si el perfil es inválido o ya hay conexión/intento), `disconnect()`, `origin() -> GuideOrigin::Indi`, `pulse(dir, ms)`, `park()`, `is_connected()`, `state() -> ConnectionState { Disconnected, Connecting, Connected }`, `profile()`; `using StateCallback = std::function<void(ConnectionState, const std::string&)>`.
- **Concurrencia:** `pulse()`/`park()`/`is_connected()` seguros desde varios hilos (átomos `acquire`/`release` + mutex interno para el cliente); `connect()`/`disconnect()` se serializan en el hilo GUI. El callback de estado se invoca fuera del mutex interno (Connecting en el hilo llamante; Connected/Disconnected desde el worker o el hilo lector si cae el servidor), por lo que la UI debe reenviarlo con `Qt::QueuedConnection`. `disconnect()` y el destructor unen el `std::jthread` **antes** de cerrar/destruir el cliente INDI.
- **Memoria:** `pulse()`/`park()` construyen la propiedad INDI (reservan memoria); no son *allocation-free* ni se usan en el hot path de captura. `park()` devuelve `false` si el driver no expone `TELESCOPE_PARK`.

## Módulo `asi` (`src/asi/`) — soporte nativo ZWO ASI (opcional, Fase 3)

### `AsiCamera` + helpers puros (`align_asi_roi`, `to_asi_format`, `bytes_per_pixel`, `to_asi_guide_direction`)
- **Ruta:** `src/asi/asi_camera.hpp`, `src/asi/asi_camera.cpp` (biblioteca estática `planetcap_asi`, solo si CMake detecta `ASICamera2.h` y `libASICamera2`; `PLANETCAP_HAS_ZWO_ASI`, `option(PLANETCAP_WITH_ZWO_ASI)`).
- **Propósito:** cámara nativa ZWO ASI sobre el SDK C `ASICamera2`. La cabecera NO incluye `ASICamera2.h` (pimpl `Impl` en el `.cpp`): expone enums propios (`AsiImageFormat`, `AsiGuideDir`) y funciones puras testeables sin SDK.
- **Helpers (header-only, *allocation-free*, thread-safe):** `align_asi_roi(roi, max_w, max_h)` aplica las restricciones del SDK (ancho % 8, alto % 2, x/y pares) y recorta al sensor (devuelve ROI inválido/0 si no cabe); `to_asi_format(PixelFormat)` (`Mono8→Y8`, `Mono16/Raw16→Raw16`, `RGB24→Rgb24`, `Raw8→Raw8`); `bytes_per_pixel(PixelFormat)`; `to_asi_guide_direction(GuideDirection)`.
- **API:** implementa `ICamera`: `connected_count()` (estático, `ASIGetNumOfConnectedCameras`), `camera_id()`, `info()` (nombre/max dims/color/ST4 desde `ASIGetCameraProperty`, sin abrir), `open()` (`ASIOpenCamera` + `ASIInitCamera`; elige formato soportado con preferencia Y8/Mono8 y ROI completo alineado; aplica exposición/ganancia iniciales), `close()`, `set_roi()` (alinea, detiene/reanuda `ASIStopVideoCapture`/`ASIStartVideoCapture` si estaba capturando, aplica `ASISetROIFormat`+`ASISetStartPos` y relee el ROI real con `ASIGetROIFormat`/`ASIGetStartPos`), `set_pixel_format()` (valida en `SupportedVideoFormat`, detiene/reanuda captura), `set_exposure_us()`/`set_gain()` (saturan al rango del SDK y releen el valor aplicado con `ASIGetControlValue`; ganancia < 0 ⇒ 0), `start_capture()`/`stop_capture()`, `grab_frame()`.
- **Memoria/hot path:** `grab_frame()` llama directamente a `ASIGetVideoData()` sobre el buffer del llamador (espera hasta `timeout_ms`); sin reservas dinámicas ni mutex. `bytes_per_pixel` del `FrameHeader` según el formato activo.
- **Concurrencia:** `grab_frame` solo desde el hilo productor; `set_roi`/`set_pixel_format` requieren el motor parado (mismo contrato que `MockCamera`); getters/setters de exposición/ganancia y `info()` desde el hilo GUI. El guiado ST4 lo encapsula `AsiSt4Guider` (no `pulse_guide`).
- **Nota hardware:** el SDK ZWO requiere reglas udev `asi.rules` (no encontradas en este sistema al implementar) para abrir la cámara USB como usuario normal; instalarlas del fabricante en `/lib/udev/rules.d/` o `/etc/udev/rules.d/` o ejecutar con permisos adecuados.

### `AsiSt4Guider`
- **Ruta:** `src/asi/asi_st4_guider.hpp`, `src/asi/asi_st4_guider.cpp` (en `planetcap_asi`).
- **Propósito:** implementación de `core::IMountGuider` sobre el puerto ST4 del SDK ZWO: traduce `pulse(direction, duration_ms)` a `ASIPulseGuideOn → espera(duration_ms) → ASIPulseGuideOff` en un hilo worker propio, sin bloquear al llamador.
- **API:** `origin() == GuideOrigin::St4`, `pulse(dir, ms)` (encola FIFO; `false` si `ms == 0`, guiador parado o cola llena `kMaxQueuedPulses=8`), `is_connected()` (worker activo), `camera_id()`, `dropped_pulses()` (pulsos descartados por cola llena o error del SDK), `park()` (no soportado, hereda `false`).
- **Concurrencia:** `pulse()` seguro desde cualquier hilo (mutex + `condition_variable` solo en la cola, cola pre-asignada). Un único worker `std::jthread` garantiza que nunca hay dos pulsos simultáneos ni un `On` sin su `Off`. El destructor marca `ready=false`, pide parada, despierta la espera del pulso en curso (cancelable) pero **siempre** envía el `Off` antes de unir el hilo. Debe destruirse antes de cerrar la `AsiCamera`.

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
- **Propósito:** único lector del `PreviewBuffer` (tick ~30 Hz con `QTimer`): lee el último frame, calcula histograma, **métrica de nitidez**, **centroide** del planeta y (en RGB24) **separación R–B** para el asistente ADC, lo sube al `PreviewWidget` y al `HistogramWidget`, y publica métricas (`Stats`) cada ~250 ms; genera snapshots PNG.
- **Formatos:** acepta Mono8 (`bytes_per_pixel == 1`) y RGB24 (`== 3`). En RGB24 mide la dispersión sobre el frame original (`compute_adc_separation_rgb8`) y convierte a luma BT.601 en `luma_`; el resto del pipeline (histograma, nitidez, centroide, preview `GL_RED`, snapshots) trabaja sobre la luma. En Mono8 emite `std::nullopt` por `on_adc`.
- **API:** `start()`, `stop()`, `snapshot()` → `QString`; constructor con callbacks `std::function<void(const Stats&)> on_stats`, `std::function<void(double)> on_focus`, `std::function<void(const std::optional<core::Centroid>&)> on_centroid` y `std::function<void(const std::optional<core::AdcSeparation>&)> on_adc`; `struct Stats` (`capture_fps`, `render_fps`, `ring_usage_percent`, `ring_size`, `ring_capacity`, `grabbed`, `written`, `dropped`, `grab_errors`, `write_errors`).
- **Memoria:** buffers `frame_` y `luma_` (`max_frame_bytes()` y `max_frame_bytes()/3`) pre-dimensionados y `bins_` de 256 → *allocation-free* por tick; `processMonoFrame()` concentra histograma/nitidez/centroide/subida. Hilo GUI.

### `HistogramWidget`
- **Ruta:** `src/ui/histogram_widget.hpp/.cpp`
- **Propósito:** dibuja el histograma de 256 bins en `paintEvent()` e incluye un indicador de exposición/saturación.
- **API:** `setHistogram(const std::array<uint32_t,256>&)`, `setTheme(Theme)` (fondo/barras/texto; NightRed fondo `#050000`, barras/texto `#C03030`, saturación `#E05050`). Hilo GUI.
- **Indicador de exposición:** muestra `Max: XXX / 255 (YY%)` con el nivel más alto con bin no nulo; `YY = max_level * 100 / 255` (truncado). Si `YY >= 99` el texto se resalta en negrita + color de saturación.
- **Layout:** altura acotada a `120–170 px` (`setMinimumHeight(120)` / `setMaximumHeight(170)`) para reservar espacio vertical a futuras pestañas.

### `ControlPanel`
- **Ruta:** `src/ui/control_panel.hpp/.cpp`
- **Propósito:** panel de control de cámara: ganancia y exposición en vivo sobre `ICamera` mediante **slider + `QSpinBox` sincronizados**, ROI/formato informativos, botones Rec/Stop y Snapshot.
- **API:** `setRecording(bool)`, `setRoiLabel(const camera::Roi&)`, `set_camera(camera::ICamera&)` (reapunta la cámara controlada y resincroniza ganancia/exposición/ROI con `QSignalBlocker`, sin disparar `set_*`), `setOnRecord/Stop/Snapshot(std::function<void()>)`. Hilo GUI.
- **Controles:** ganancia con slider lineal `-1000..1000`; exposición con slider **logarítmico** `0..600` mapeado a `1..1_000_000 µs` (`sliderToExposureUs`/`exposureUsToSlider`). La sincronización slider ⇄ spinbox usa `QSignalBlocker` para evitar bucles de feedback y llamadas duplicadas a `ICamera`.
- **Accesibilidad:** `setAccessibleName`/`setAccessibleDescription`/`setToolTip` en controles clave, `setTabOrder` lógico (slider ganancia → spinbox ganancia → slider exposición → spinbox exposición → Rec → Snapshot) y mnemónicos (`&Ganancia`, `&Exposición`, `&Snapshot PNG`). Expone `firstFocusWidget()`/`lastFocusWidget()` (→ `gain_slider_` / `snapshot_button_`) para que `MainWindow` encadene el foco con la barra de pestañas del panel derecho.
- **ROI:** la etiqueta es informativa y se actualiza con `setRoiLabel()` cuando `MainWindow` aplica un ROI (selección en el preview o botón "ROI Máx"). El cambio real del ROI lo realiza `MainWindow` deteniendo/reiniciando la captura.

### `GrabPanel`
- **Ruta:** `src/ui/grab_panel.hpp/.cpp`
- **Propósito:** pestaña **Grab** del panel derecho: configuración de captura y secuencias (widget de datos puro, sin lógica de captura).
- **Controles:** carpeta base (`QLineEdit` + botón `…` con `QFileDialog`), vista previa de ruta automática, objetivo editable (`QComboBox` con sugerencias en orden desde el Sol: Sol, Mercurio, Venus, Luna, Marte, Jupiter, Saturno, Urano, Neptuno, Pluton; sin tildes porque `sanitize_component()` solo admite `[A-Za-z0-9_-]`), modo `GrabMode { Libre, Single, Sequence }`, tipo de límite (Segundos/Frames) + valor, nº de vídeos, pausa, y checkbox "Aparcar montura (INDI Park) al terminar" (habilitado solo con montura INDI conectada).
- **API:** `mode()`, `baseDir()`, `target()`, `limitIsFrames()`, `limitValue()`, `videoCount()`, `pauseSeconds()`, `setParkAvailable(bool)`, `parkOnFinish() const noexcept` (true solo si el checkbox está marcado y habilitado). La vista previa de ruta usa `core::build_output_dir()` y se actualiza al cambiar carpeta/objetivo.
- **Estado:** `applyModeEnabledState()` habilita/deshabilita límite (solo Único/Secuencia) y vídeos/pausa (solo Secuencia); `applyLimitTypeState()` ajusta rango/sufijo/valor por defecto (30 s / 1000 frames). `setBusy(bool)` deshabilita los campos y añade el aviso `(deshabilitado durante una grabación/secuencia)` a sus tooltips mientras hay captura/secuencia activa (el checkbox de aparcado no se toca: su estado depende de la conexión INDI); al salir de busy se reaplica `applyModeEnabledState()`.
- **Accesibilidad:** `setAccessibleName`/`setAccessibleDescription`/`setToolTip` y `setTabOrder` lógico. Hilo GUI.

### `MountProfileStore` (funciones)
- **Ruta:** `src/ui/mount_profile_store.hpp/.cpp`
- **Propósito:** persistencia de perfiles de montura en `QStandardPaths::AppConfigLocation` (`mount_profiles.conf`), creando el directorio con `QDir::mkpath()` si no existe.
- **API:** `mountProfilesFilePath()` (vacío si no hay ruta/permiso), `loadMountProfiles()` (delega en `core::load_mount_profiles`, devuelve los perfiles por defecto si no hay fichero), `saveMountProfiles(span)`. Hilo GUI; no es *allocation-free*.

### `MountProfileDialog`
- **Ruta:** `src/ui/mount_profile_dialog.hpp/.cpp`
- **Propósito:** diálogo modal para editar la lista de perfiles INDI: lista de perfiles, botones Añadir/Duplicar/Eliminar y formulario con Nombre, Host, Puerto, Dispositivo, Puerto serie, Baudios (serie/baudios marcados como informativos por ahora) y Driver INDI. Actualiza el modelo en vivo con guarda `updating_` y valida con `core::valid_mount_profile()` antes de aceptar (muestra `QMessageBox` y selecciona el perfil inválido). No persiste por sí mismo: `MainWindow` guarda `profiles()` al aceptar.
- **API:** `MountProfileDialog(const std::vector<core::MountProfile>&, QWidget*)`, `profiles()`. Hilo GUI; accesibilidad (`setAccessibleName`/`setToolTip`, mnemónicos y `setTabOrder`).

### `IndiServerManager`
- **Ruta:** `src/ui/indi_server_manager.hpp/.cpp`
- **Propósito:** lanzar/detener un `indiserver` propio con `QProcess` (busca `indiserver` en PATH con `QStandardPaths::findExecutable`, `waitForStarted` 3 s; `stop()` usa `terminate` + 2 s y `kill` + 1 s). Bandera `owns_server_`: `stop()` y el destructor **nunca** detienen un indiserver externo.
- **API:** `start(drivers, QString* error = nullptr)`, `stop()`, `isRunning()`, `ownsServer()`, `lastError()`, `pid()`. Hilo GUI; no thread-safe.

### `FocusGraph`
- **Ruta:** `src/ui/focus_graph.hpp/.cpp`
- **Propósito:** sparkline `QPainter` de la evolución temporal de la nitidez; buffer circular pre-asignado de 512 muestras (sin allocations por tick) y auto-escala Y entre 0 y el máximo visible.
- **API:** `pushSample(double)` (valores negativos/NaN → 0), `reset()`, `setTheme(Theme)`, `sampleCount()`. Colores por tema (Dark fondo `#121212`/línea `#DC3C3C`; NightRed fondo `#050000`/línea `#C03030`). Hilo GUI.

### `AdcIndicator`
- **Ruta:** `src/ui/adc_indicator.hpp/.cpp`
- **Propósito:** diana visual del asistente ADC dibujada con `QPainter`: retícula (cruz central + anillo) y puntos R/G/B proyectados con auto-escala (mínimo de referencia 2 px) y vector de separación R→B. G actúa de referencia cuando tiene señal; si no, el centro es el punto medio R–B.
- **API:** `setSeparation(const std::optional<core::AdcSeparation>&)`, `clear()`, `setTheme(Theme)` (NightRed: tonos rojos/oscuros, sin blancos ni azules brillantes).
- **Notas:** hilo GUI; `setSeparation()`/`clear()` no reservan memoria (solo copian el struct y repintan). `setAccessibleName`/`setToolTip`.

### `AdcPanel`
- **Ruta:** `src/ui/adc_panel.hpp/.cpp`
- **Propósito:** pestaña **ADC** del panel derecho: lectura de la separación R–B (`Separación R–B`, `Δx`, `Δy`, `Ángulo`), `AdcIndicator`, aviso de modo Mono8 y, solo con `MockCamera`, checkbox **"Modo color (RGB8)"** y slider **"Dispersión simulada"** (0–8 px por canal).
- **API:** `setSample(const std::optional<core::AdcSeparation>&)` (`std::nullopt` ⇒ "—" y diana limpia), `setTheme(Theme)`, `setColorAvailable(bool)`, `showTestControls(bool visible, int32_t initial_dispersion)` (slider/etiqueta de dispersión simulada, solo Mock), `showColorModeControl(bool visible)` (checkbox **Modo color (RGB8)** para Mock o cámara real en color como ASI462MC), `setColorModeChecked(bool)` (con `QSignalBlocker`, para revertir el checkbox sin re-disparar el callback), `setOnDispersionChanged(std::function<void(int32_t)>)`, `setOnColorModeChanged(std::function<void(bool)>)`.
- **Accesibilidad:** `setAccessibleName`/`setAccessibleDescription`/`setToolTip` en etiquetas, indicador, checkbox y slider; `setTabOrder` checkbox → slider; mnemonic en la etiqueta del slider. Hilo GUI; `setSample()` no reserva memoria (actualiza etiquetas y repinta).

### `FocusPanel`
- **Ruta:** `src/ui/focus_panel.hpp/.cpp`
- **Propósito:** pestaña **Foco** del panel derecho: valor de nitidez actual, pico desde el último reset, botón "Reset pico", gráfica `FocusGraph` y slider opcional de desenfoque simulado (visible solo con `MockCamera`).
- **API:** `addSample(double)` (actualiza etiquetas, pico y gráfica), `reset()`, `setTheme(Theme)`, `showBlurSlider(bool, uint32_t)`, `setOnBlurChanged(std::function<void(uint32_t)>)`.
- **Accesibilidad:** `setAccessibleName`/`setToolTip` en etiquetas, botón, slider y gráfica; `setTabOrder` Reset → slider. Hilo GUI; `addSample()` no reserva memoria.

### `GuidePanel`
- **Ruta:** `src/ui/guide_panel.hpp/.cpp`
- **Propósito:** pestaña **Guía** del panel derecho: calibración automática E/O/N/S y auto-guiado planetario por centroide, más pulsos manuales N/S/E/O. Incluye el grupo **Montura INDI** (perfiles, conectar/desconectar, arrancar/detener indiserver, estado y botón **Aparcar**), que solo se muestra cuando el origen es INDI (`updateIndiVisibility()`, privado). Todo el estado de UI/tiempos vive en el hilo GUI (sin `Q_OBJECT`/moc).
- **Controles:** combo de origen (`QComboBox` con `QStandardItemModel`: Mock activo; ST4 (puerto de cámara) activo cuando la cámara ASI activa tiene ST4 — texto dinámico "ST4 (no disponible)" si no —; INDI (PulseGuide) activo si se compiló con libindi; Desactivado), grupo INDI con combo de perfiles + botón **Perfiles…**, botones **Conectar INDI / Desconectar INDI**, **Arrancar indiserver / Detener indiserver** y etiqueta de estado (`INDI: conectado (perfil · host:puerto · device)`, etc.), botón **Calibrar**, botón checkable **Activar auto-guiado**, etiquetas de calibración (`RA x px/s · DEC y px/s · θ z°`) y estado (`Error: X px · Último pulso: Y ms`), cruz manual **N/S/E/O**, botón **Aparcar** (habilitado solo con origen INDI y montura INDI conectada), y 5 parámetros (`Agresividad %`, `Zona muerta px`, `Pulso máximo ms`, `Intervalo ms`, `Pulso manual ms`).
- **Calibración:** máquina de estados con `QTimer` (120 ms, 3 ticks de asentamiento): fija la línea base con la deriva ya congelada, lanza E→mide, O→mide, N→mide, S→mide sobre el centroide recibido y llama a `core::calibrate_guider()`. Se permite con origen Mock, ST4 o INDI.
- **Auto-guiado:** `QTimer` cada `pulse_interval_ms`; error = centroide − centro del ROI; `compute_guide_correction()` (calibrado) o `compute_guide_correction_fallback()`; emite pulsos por `on_pulse_` (`MainWindow` los enruta: Mock → `MockMountGuider`, ST4 → `AsiSt4Guider`, INDI → `IndiMountGuider`). Se permite con origen Mock, ST4 o INDI.
- **API:** `setTheme(Theme)`, `addCentroid(const std::optional<core::Centroid>&)` (allocation-free), `setRoi(w,h)`, `setOnPulse(std::function<void(camera::GuideDirection,uint32_t)>)`, `setOnOriginChanged(...)`, `setOnDriftEnabled(std::function<void(bool)>)`, `setOriginAvailability(mock,st4,indi)` (actualiza flags/texto de las filas y pasa a Desactivado si el origen activo deja de estar disponible), `origin()`, `shutdown()`, `isCalibrating()`, `isAutoGuiding()`, `lastErrorPx()` (getters `const noexcept` para la barra de estado: calibrando, auto-guiado activo y último error en px, 0 sin medición). INDI: `enum class IndiState { Unavailable, Disconnected, Connecting, Connected }`, `setIndiAvailable(bool)`, `setMountProfiles(vector)`, `setIndiState(IndiState, detail)`, `setIndiServerRunning(bool)`, `currentProfile() -> std::optional<core::MountProfile>`, `setOnIndiConnect(cb(profile))`, `setOnIndiDisconnect(cb)`, `setOnIndiServerStart(cb(profile))`, `setOnIndiServerStop(cb)`, `setOnEditProfiles(cb)`, `setOnPark(cb)`.
- **Cierre/aborto:** cambiar de origen, desactivarlo o llamar a `shutdown()` (en `closeEvent`/`~MainWindow`) aborta la calibración, detiene el auto-guiado/los timers y descongela la deriva.
- **Accesibilidad:** `setAccessibleName`/`setAccessibleDescription`/`setToolTip`, `setTabOrder` lógico (origen → perfil → Perfiles… → Conectar INDI → indiserver → Aparcar → Calibrar → auto-guiado → cruz N/S/E/O → parámetros) y mnemónicos en las etiquetas. Atajos **Shift+flechas** (↑/↓/→/← = N/S/E/O) con `QShortcut` en contexto `Qt::WidgetWithChildrenShortcut` (solo con foco dentro de la pestaña y origen activo Mock/ST4/INDI), documentados en los tooltips; los botones enfocados se activan con Espacio/Intro.

### `CameraManager` + `CameraDescriptor` (struct)
- **Ruta:** `src/ui/camera_manager.hpp/.cpp`
- **Propósito:** gestionar las cámaras disponibles en la UI (siempre `MockCamera` en el índice 0 y, si `PLANETCAP_HAS_ZWO_ASI`, las `AsiCamera` conectadas), cuál está activa y el `AsiSt4Guider` de la cámara activa. `CameraDescriptor { name, max_width, max_height, is_asi, has_st4_port, fits_buffers }`.
- **API:** `descriptors()`, `current_index()`, `max_frame_bytes()` (peor caso ×3 bpp entre todas las detectadas, p. ej. 1936×1096×3), `open_index(index, std::string* error = nullptr)` (abre y deja capturando; si falla intenta restaurar la anterior), `close_current()`, `current() -> camera::ICamera*`, `current_info()`, `mock_camera()` (Mock persistente para cablear callbacks), `current_mock()` (nullptr si la activa es ASI), `st4_guider() -> core::IMountGuider*` (nullptr si no aplica), `refresh(std::string* error)` (re-enumera ASI; cámaras nuevas que no caben en el buffer quedan con `fits_buffers=false`).
- **Concurrencia/ciclo de vida:** solo hilo GUI; `open_index()`/`close_current()`/`refresh()` requieren el `CaptureEngine` parado (lo garantiza `MainWindow`). Al cerrar/cambiar de cámara, `st4_guider_` se destruye (une su worker) **antes** de cerrar la `AsiCamera`. `open_index` rechaza índices no disponibles y cámaras con `fits_buffers == false` con mensaje de error. No es *allocation-free* (fuera del hot path).

### `MainWindow`
- **Ruta:** `src/ui/main_window.hpp/.cpp`
- **Propósito:** ventana principal: barra superior con selector de cámara + botón **Actualizar** + conmutador de tema + preview OpenGL central + panel de control + `QTabWidget` (pestaña **Grab** bajo el histograma) + barra de estado con el progreso de la cola de captura.
- **API:** constructor con referencias a `CameraManager`, `FrameRingBuffer`, `SerWriter`, `NullWriter`, `PreviewBuffer`, `CaptureEngine` y `ThemeManager`; `~MainWindow()` y `closeEvent()` para cierre seguro. `configureCameraUi()` (privado) aplica a la UI todo lo dependiente de la cámara activa.
- **Tema:** `QToolBar` superior con botón checkable "Rojo nocturno" → `ThemeManager::toggle()`; `updateTheme(Theme)` sincroniza el botón y llama a `setTheme()` de `HistogramWidget`, `PreviewWidget`, `FocusPanel`, `AdcPanel` y `GuidePanel`.
- **Pestañas:** el `QTabWidget` aloja `GrabPanel` ("Grab"), `FocusPanel` ("Foco"), `AdcPanel` ("ADC") y `GuidePanel` ("Guía"). El foco se alimenta del callback `on_focus` de `PreviewController` → `FocusPanel::addSample()`; el centroide, de `on_centroid` → `GuidePanel::addCentroid()`; la dispersión R–B, de `on_adc` → `AdcPanel::setSample()`. Si la cámara es una `MockCamera` (`dynamic_cast`, acotado a simulación), se muestra su slider de desenfoque (`set_blur_radius`), se crea un `MockMountGuider` (dueño: `std::unique_ptr<camera::MockMountGuider> mount_guider_`) y se conectan `GuidePanel::setOnPulse` → `MockMountGuider::pulse` y `setOnDriftEnabled` → `MockCamera::set_drift_enabled`; además se habilitan los controles ADC (`showTestControls`, `set_dispersion_px`, callback del checkbox → `applyColorMode`). El nuevo ROI se comunica al panel con `GuidePanel::setRoi()`. Cada pestaña se envuelve en un `QScrollArea` sin marco (`QFrame::NoFrame`, `setWidgetResizable(true)`, política horizontal `ScrollBarAlwaysOff`, `QSizePolicy::Expanding`), de modo que en ventanas pequeñas el contenido nunca se corta y el scroll es solo vertical.
- **Controles de preview:** en la `QToolBar` superior, botones exclusivos `Fit`/`100%`/`200%` (`QButtonGroup` → `PreviewWidget::setZoomMode`), botón checkable `Retícula` (`setReticleVisible`) y botón `ROI Máx` (`applyFullRoi`); orden de tabulación encadenado tras el conmutador de tema.
- **Layout adaptativo:** el `QSplitter` central prioriza el preview (`setStretchFactor` 3:1, `setSizes({780, 320})`), con `setChildrenCollapsible(false)`, `PreviewWidget` de mínimo 320×240 y panel derecho de ancho mínimo 300 px; la ventana tiene mínimo 840×560 y arranca en 1100×720. Los temas (`dark.qss`, `night_red.qss`) estilizan `QScrollArea` (fondo transparente, sin borde) y `QScrollBar:vertical` (pulgar temático).
- **Orden de foco del panel derecho:** encadena `ControlPanel::lastFocusWidget()` (Snapshot PNG) → `tabs->tabBar()` con `QWidget::setTabOrder`; el `QTabWidget` enlaza internamente la barra de pestañas con el contenido de la pestaña activa (Tab baja a los controles interiores y, agotada la página, vuelve a la barra). Los controles deshabilitados (límite/secuencia en modo Libre, casilla de aparcado, botón Aparcar) se omiten correctamente en la navegación.
- **ROI seguro:** `applyRoi(x,y,w,h)` traduce coordenadas locales del frame a absolutas sumando el offset del ROI actual, redondea `x,y,w,h` a múltiplos de 2 (sensores Bayer), valida contra `CameraInfo::max_width/max_height` y aplica el cambio con `engine_.stop()` → `camera_.set_roi()` → `engine_.start()` (evita la data race de `set_roi` frente a `grab_frame`). `applyFullRoi()` restablece el ROI completo del sensor. Durante grabación/secuencia el cambio se rechaza con un mensaje en la barra de estado.
- **Modo color ADC:** `applyColorMode(bool)` cambia `Mono8`↔`RGB24` con `engine_.stop()` → `camera_.set_pixel_format()` → `engine_.start()` (el formato lo lee el hilo productor), actualiza `AdcPanel::setColorAvailable()` y sincroniza el checkbox. Durante grabación/secuencia se rechaza con aviso y se revierte el checkbox (`AdcPanel::setColorModeChecked()` con `QSignalBlocker`).
- **Rec/Stop (`ActiveCapture { None, Libre, Sequence }`):** en modo **Libre** hace `stop()` → crea la carpeta y abre `SerWriter` → `set_writer()` → `start()` sobre la ruta automática `{base}/{target}/{YYYY-MM-DD}/{target}_{HHMMSS}_000.ser`. En modo **Único/Secuencia** construye una `CaptureSequence` (`buildSequence()`), la valida y la ejecuta en un `core::SequenceRunner` sobre un `std::jthread`; el preview se reanuda al terminar (`camera.start_capture()` + `engine.start()` con `NullWriter`). `startRecording()` exige `Mono8` y rechaza la grabación en RGB24 con un mensaje en la barra de estado (el SER libre se abre como Mono8).
- **Cola/secuencia:** `QTimer` (~200 ms) → `onSequencePoll()` actualiza la barra de estado (`Cola: i/total (mm:ss)`), une el hilo y restaura el preview al completar/detener/fallar. `stopSequence()` señaliza `request_stop()`; `closeEvent()`/`~MainWindow()` hacen `request_stop()` + `join()` para no cortar a medias el SER. `runner_` se declara antes que `sequence_thread_` (el `jthread` se une antes de liberar el runner).
- **Atajos:** **Espacio** y **R** → `toggleRecording()` (Rec/Stop), **S** → `takeSnapshot()`, **T** → `theme_.toggle()`. Se gestionan con un `eventFilter` instalado sobre `qApp` (`MainWindow::eventFilter`, no `QShortcut`) que solo actúa cuando `QApplication::activeWindow() == this` y el foco no está en un control interactivo (`hasInteractiveFocus()`: `QAbstractButton`, `QLineEdit`, `QAbstractSpinBox`, `QComboBox`, `QSlider`, `QTabBar`, `QAbstractItemView`) e ignora la autorepetición; así, p. ej., con foco en un botón N/S/E/O, **Espacio** pulsa el botón y no inicia/para la grabación.
- **Estado:** etiquetas FPS/ring/dropped/errores en el panel derecho; en la `QStatusBar`, `queue_label_` a la izquierda y tres indicadores permanentes a la derecha (`addPermanentWidget`): `rec_status_label_` (`Rec: libre` / `Rec: MM:SS` / `Sec: X/Y`, con la propiedad dinámica `recording` para el resaltado QSS), `focus_status_label_` (`Foco: XXX`) y `guide_status_label_` (`Guía: OFF` / `Guía: ON (err X.X px)` / `Guía: CAL`, leyendo `GuidePanel::isCalibrating()/isAutoGuiding()/lastErrorPx()`). Se refrescan con `status_poll_timer_` (~500 ms → `updateStatusIndicator()`) y solo se repinta el texto que cambia; el valor de foco se cachea en el callback `on_focus` (`last_focus_value_`, `has_focus_`). Mientras hay captura activa deshabilita `GrabPanel`.
- **Selección de cámara (Mock / ZWO ASI):** `QComboBox` + botón **Actualizar** en la `QToolBar` superior (`onCameraSelected()`, `refreshCameras()`). El cambio se hace con el motor parado (`engine_.stop()` → `CameraManager::open_index()` → `engine_.set_camera(cameras_.current())` → `engine_.start()`) y se rechaza durante grabación/secuencia mostrando aviso y revirtiendo el índice del combo con `QSignalBlocker`. `configureCameraUi()` muestra blur/dispersión solo con la MockCamera activa, el checkbox **Modo color (RGB8)** con Mock o cámara en color, actualiza `ControlPanel::set_camera()`, ROI y disponibilidad de orígenes (`setOriginAvailability(is_mock, st4_disponible, indi_disponible)`). Tras `set_roi` se relee `get_roi()` (el SDK ASI ajusta ancho %8 / alto %2). Los pulsos del `GuidePanel` se enrutan por origen: Mock → `MockMountGuider`, ST4 → `CameraManager::st4_guider()` (`AsiSt4Guider`), INDI → `IndiMountGuider`.
- **Integración INDI:** si el binario se compiló con libindi (`PLANETCAP_HAS_INDI`, biblioteca `planetcap_indi`), `MainWindow` crea `IndiMountGuider` y `IndiServerManager`, carga los perfiles con `loadMountProfiles()` (persistidos en `QStandardPaths::AppConfigLocation`), enruta los pulsos de `GuidePanel` al guiador según el origen (`Mock`, `St4` o `Indi`) y cablea los callbacks de conectar/desconectar, arrancar/parar indiserver, editar perfiles (diálogo modal + `saveMountProfiles`) y aparcar. El callback de estado del guiador (hilo worker) se reenvía al hilo GUI con `QMetaObject::invokeMethod(..., Qt::QueuedConnection)`; al conectar se habilita el checkbox "Aparcar montura (INDI Park)" de `GrabPanel` y, si está marcado, se envía `park()` al terminar una grabación libre o una secuencia completada (`maybeParkOnFinish()`). `shutdownIndi()` (en `closeEvent`/`~MainWindow`) desconecta la montura y detiene solo el indiserver propio. Sin libindi el origen INDI no se ofrece en el combo, el grupo INDI permanece oculto y los callbacks muestran "Binario compilado sin soporte INDI".
- **Notas:** no posee los objetos de core (viven más que la ventana). Hilo GUI para la UI; el `SequenceRunner` corre en su `std::jthread`.

### `main` (`src/ui/main.cpp`)
- **Propósito:** punto de entrada: fija `QSurfaceFormat` 3.3 Core, crea `QApplication` y fija `organizationName`/`applicationName` a `PlanetCap` (ruta de `QStandardPaths::AppConfigLocation` para los perfiles INDI), instancia `ThemeManager` y aplica el tema inicial (`Dark` por defecto; `--theme nightred` para arrancar en rojo nocturno), crea `CameraManager` (Mock en índice 0, ya abierta y capturando, más ASI detectadas), dimensiona ring y preview con `cameras.max_frame_bytes()` (peor caso ×3 bytes/píxel entre cámaras detectadas), crea el `CaptureEngine` sobre `*cameras.current()`, muestra `MainWindow`, arranca el motor y hace cierre ordenado en `aboutToQuit` (`engine.stop()` → `cameras.close_current()` → `ser_writer.close()`). Flag `--smoke` para el smoke test headless (auto-cierre a 500 ms).

## Tests por módulo (`tests/`)
- `test_ring_buffer.cpp` → `RingBufferTest` (`FrameRingBuffer`: orden, drop, `capacity()`).
- `test_mock_camera.cpp` → `MockCameraTest` + `AdcTest` (`MockCamera`, incl. desenfoque simulado y su efecto en la métrica de foco, y modo RGB24 con dispersión simulada medido con `compute_adc_separation_rgb8`).
- `test_ser_writer.cpp` → `SerWriterTest` (`SerWriter`).
- `test_frame_writer.cpp` → `NullWriterTest` + `FrameWriterInterfaceTest` (`NullWriter`, `IFrameWriter`).
- `test_preview_buffer.cpp` → `PreviewBufferTest` (`PreviewBuffer`, incl. estrés sin *tearing*).
- `test_histogram.cpp` → `HistogramTest` (`compute_histogram_mono8`).
- `test_focus_metric.cpp` → `FocusMetricTest` (`compute_focus_metric_mono8/mono16`: vacío/plano, desenfoque, independencia de tamaño, Mono16).
- `test_centroid.cpp` → `CentroidTest` (`compute_centroid_mono8/mono16`: vacío/plano, disco en coordenadas conocidas, ruido de fondo con umbral automático/fijo, `min_pixels`, Mono16).
- `test_guider.cpp` → `GuiderTest` + `MockMountGuiderTest` (calibración con cámara rotada, calibración inválida, zona muerta, signos y agresividad, clamp, pulso mínimo, fallback, pulsos de `MockMountGuider`, desplazamiento del disco y calibración+corrección end-to-end).
- `test_mount_profile.cpp` → `MountProfileTest` (`MountProfile` y utilidades: perfiles por defecto, validación, round-trip serialize/parse con `=` y saltos de línea, comentarios/claves desconocidas/CRLF, guardado/carga en disco, fichero corrupto/ausente, ruta vacía).
- `test_indi_mount_guider.cpp` (solo si `PLANETCAP_HAS_INDI`) → `IndiMountGuiderTest` (origen INDI y estado inicial, `pulse`/`park` fallan sin conexión, `connect` rechaza perfiles inválidos, fallo de conexión notifica `Disconnected` por callback, el destructor une el worker durante un intento de conexión con host inalcanzable).
- `test_asi_camera.cpp` → `AsiRoiTest` + `AsiFormatTest` + `AsiGuideTest` (helpers puros: alineación de ROI ×8/×2 y recorte al sensor, mapeo de formatos/bytes por píxel y direcciones de guiado; corren siempre, incluso sin SDK) y, solo si `PLANETCAP_HAS_ZWO_ASI`, `AsiCameraTest` (cámara de índice inválido no abre ni captura) y `AsiSt4GuiderTest` (origen ST4, rechazo de pulso de duración 0, `park()` no soportado).
- `test_capture_engine.cpp` → `CaptureEngineTest` (`CaptureEngine`, incl. swap de writer, preview y swap de cámara con `set_camera()` con el motor parado).
- `ui_smoke` (ctest) → `planetcap --smoke` headless (`QT_QPA_PLATFORM=offscreen;LIBGL_ALWAYS_SOFTWARE=1`).
- `ui_smoke_nightred` (ctest) → `planetcap --smoke --theme nightred` (valida la carga del QSS rojo embebido en recursos).