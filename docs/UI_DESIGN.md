# Diseño de Interfaz (UI/UX) - PlanetCap

Documento de referencia para la interfaz gráfica en **Qt 5.15.8** (manteniendo `planetcap_core` libre de Qt/OpenGL).

## 1. Filosofía de diseño
- Pensada para **portátil de 15" en entorno nocturno**: pocos clics, controles críticos siempre visibles y cero deslumbramientos.
- Dos temas intercambiables desde un botón:
  - **Oscuro (por defecto):** grises muy bajos (`#121212` / `#1E1E1E`).
  - **Rojo Nocturno:** texto, bordes y sliders en tonos rojos/granates oscuros para preservar la adaptación a la oscuridad.

## 2. Distribución general (Layout)
```text
+---------------------------------------------------------------+-------------------+
| [Cámara ▾][Actualizar][Tema][Fit|100%|200%][Retícula][ROI Máx]|  Panel derecho    |
+---------------------------------------------------------------+  (ancho ~300px)   |
|                                                               |                   |
|                                                               |  [1. Captura]     |
|                    ZONA DE PREVIEW                            |  Exposición/Gain  |
|              (OpenGL 3.3 Core, ~75% del área)                 |  ROI informativo  |
|                                                               |                   |
|   * Retícula opcional (central, color según tema)             |  [2. Histograma]  |
|   * Zoom Fit / 100% / 200%                                    |  En vivo + Max %  |
|   * Selección interactiva de ROI arrastrando con el ratón     |  FPS/Ring/Drop    |
|                                                               |  Rec / Cola       |
|                                                               |  [3. Herramientas]|
|                                                               |  Grab|Foco|ADC|Guía|
+---------------------------------------------------------------+-------------------+
| Cola: 3/5 (00:42)                    Rec: libre | Foco: 123.4 | Guía: OFF        |
+-----------------------------------------------------------------------------------+
```

- **Barra superior (`QToolBar`):** selector de cámara (Mock + ZWO ASI detectadas) con botón **Actualizar**, conmutador de tema ("Rojo nocturno"), botones de zoom **Fit / 100% / 200%**, **Retícula** y **ROI Máx**. Los controles de grabación (Rec/Stop, Snapshot PNG) están en la barra lateral derecha, dentro del panel de control.
- **Panel derecho:** `ControlPanel` (Ganancia, Exposición, ROI informativo, Rec/Stop, Snapshot PNG), histograma en tiempo real con pico `Max: XXX / 255 (YY%)` y `QTabWidget` con las pestañas:
  - **Grab:** modo Libre / Único / Secuencia, objetivo, carpeta base, límite y pausa, y "Aparcar montura (INDI Park) al terminar".
  - **Foco:** valor de nitidez (Tenengrad), pico, gráfica temporal y desenfoque simulado (solo con `MockCamera`).
  - **ADC:** distancias R–G–B y diana visual; modo color RGB8 con `MockCamera` o cámara ASI en color.
  - **Guía:** origen (Mock/ST4/INDI/Desactivado), calibración, auto-guiado, pulsos manuales N/S/E/O y grupo **Montura INDI**.
- **Barra de estado (`QStatusBar`):** a la izquierda `Cola: i/total (mm:ss)`; a la derecha, tres indicadores permanentes (`addPermanentWidget`): **Rec** (`Rec: libre` / `Rec: MM:SS` / `Sec: X/Y`, resaltado en rojo mientras graba), **Foco** (`Foco: XXX`) y **Guía** (`Guía: OFF` / `Guía: ON (err X.X px)` / `Guía: CAL`).

## 3. Estilos y temas
- QSS embebidos como recursos (`src/ui/themes/dark.qss`, `src/ui/themes/night_red.qss`) aplicados por `ThemeManager`.
- `Dark` (por defecto): fondo `#121212`, paneles `#1E1E1E`, texto claro.
- `NightRed`: fondo `#050000`, paneles `#140000`, texto/bordes `#C03030` / `#661111`, sin blancos ni azules; el resaltado de grabación usa un rojo más intenso (`#ff4040`).
