# PlanetCap - Reglas Obligatorias para IA

Lee este archivo completo antes de proponer, escribir o refactorizar código en este repositorio.

## 1. Contexto del Proyecto
- **Lenguaje y Build:** C++20, CMake + Ninja, GoogleTest.
- **Entorno objetivo:** Linux Debian 12 (x86_64), Intel i5-7200U, 32 GB RAM, Qt 5.15.8.
- **Arquitectura:** Core desacoplado de la UI (`planetcap_core` no debe depender de Qt ni OpenGL).
- **Documentación:** Consultar `docs/ROADMAP.md` para conocer el estado de las fases.

## 2. Reglas de Rendimiento (Hot Path)
- **PROHIBIDO** realizar reservas dinámicas de memoria (`new`, `malloc`, `std::vector::push_back` sin `reserve`, `std::string`) dentro del bucle de captura, en `FrameRingBuffer::try_push`/`try_pop` o en `ICamera::grab_frame`.
- Usar siempre buffers pre-asignados, `std::span` y estructuras *lock-free* (`std::atomic`) en el camino crítico.
- No introducir `std::mutex` en el hilo de captura.

## 3. Buenas Prácticas y Refactorización
- **Refactorización segura:** Se permite y fomenta refactorizar para mejorar legibilidad y modularidad, **siempre y cuando no degrade el rendimiento** ni introduzca copias o *allocations* innecesarias.
- Usar RAII y `std::unique_ptr` frente a punteros crudos propietarios (*raw owning pointers*).
- Mantener el hardware (SDKs de cámaras, `libindi`) detrás de interfaces abstractas (`ICamera`, `IMountGuider`) para que el core siga siendo testeable en CI sin hardware físico.
- Respetar los warnings del compilador (`-Wall -Wextra -Wpedantic`) y mantener `cppcheck` limpio.

## 4. Documentación y Tests Obligatorios
- Cada nueva clase pública, interfaz o módulo en `include/planetcap/` debe incluir comentarios breves y claros explicando su propósito, precondiciones y si es *thread-safe* o *allocation-free*.
- Cualquier cambio en `planetcap_core` debe venir acompañado o actualizado con sus **tests unitarios** en `tests/`.
- Si un cambio completa o modifica una fase, actualizar `docs/ROADMAP.md`.

## 5. Flujo de Verificación
Antes de dar una tarea por terminada, ejecutar y confirmar que pasan en verde:
1. `cmake --build build --parallel`
2. `ctest --test-dir build --output-on-failure`

## 6. Rigor, Objetividad y Anti-Alucinaciones
- **Sé objetivo y no complaciente:** Si una propuesta, diseño o cambio mío introduce un problema de rendimiento, complejidad innecesaria, fuga de memoria o mala práctica en C++20, señálalo directamente con argumentos técnicos antes de implementarlo.
- **Cero alucinaciones:** No inventes funciones, cabeceras, flags de CMake, APIs de `libindi` ni firmas de SDKs de cámaras. Si no estás seguro de una firma o detalle exacto, dilo explícitamente o compruébalo en los archivos locales del sistema (ej. `/usr/include/`) antes de escribir código.
- **Respuestas deterministas y directas:** Prioriza soluciones precisas, mínimas y verificables sobre suposiciones o alternativas especulativas.
- **No des nada por hecho:** No afirmes que algo compila, pasa tests o es seguro en memoria sin haber ejecutado antes el comando de verificación correspondiente.

## 7. Reglas de Concurrencia y Multihilo (Especialmente en `CaptureEngine`)
- **Gestión de vida de los hilos:** Usar `std::jthread` (C++20) con `std::stop_token` o un flag `std::atomic<bool>` explícito. Nunca dejar un `std::thread` sin `join()` en el destructor ni usar `detach()`.
- **Orden de memoria en `std::atomic`:** No usar `std::memory_order_relaxed` para sincronizar datos compartidos entre hilos (solo es válido para contadores independientes como `dropped_frames_`). Para publicar o consumir datos en el *ring buffer* usar estrictamente `release`/`acquire`.
- **Sin `std::mutex` ni bloqueos en el Hot Path:** El hilo productor (`ICamera::grab_frame` -> `FrameRingBuffer::try_push`) no debe bloquearse esperando a disco ni a la UI.
- **Cierre ordenado (Graceful Shutdown):** Al detener la captura:
  1. Señalizar parada al hilo productor (`stop_requested`).
  2. Esperar a que termine (`join`).
  3. Permitir que el hilo consumidor vacíe los frames pendientes del `FrameRingBuffer` y cierre el `SerWriter` (para no corromper la cabecera SER).
- **Verificación de carreras de datos:** Al diseñar o modificar código multihilo, proponer y validar tests bajo estrés (múltiples iteraciones productor/consumidor) comprobando `dropped_frames_` y que no hay corrupción de memoria.
- **Prohibido adivinar en librerías externas:** Antes de incluir cabeceras de `libindi`, Qt5 o SDKs de cámaras, comprobar que existen y cómo se llaman sus métodos en `/usr/include/` (por ejemplo, `ls /usr/include/libindi/`).

## 8. Flujo de Git y Documentación

- **Commit y push tras fase validada:** Al terminar una fase (o bloque), validarla con el flujo de verificación (sección 5) y recibir el **OK explícito del usuario**, subir los cambios a la **rama actual**:
  1. `git add -A`
  2. `git commit -m "..."` siguiendo *Conventional Commits* (`feat:`, `fix:`, `docs:`, `test:`, `ci:`, `refactor:`, `chore:`), como ya usa el historial del repo.
  3. `git push` a la rama actual (`git push origin "$(git branch --show-current)"`).
- **No commitear ni pushear a medias** ni sin el OK del usuario. Si el `git push` pide credenciales, avisar al usuario en lugar de forzar.
- **Resumen de clases:** mantener `docs/CLASES.md` actualizado con cada clase, interfaz o función pública nueva (ruta, propósito, API clave y si es *thread-safe* / *allocation-free*), agrupado por módulo (`core`, `camera`, `ui`). Consultarlo antes de diseñar o refactorizar.

