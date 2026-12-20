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
