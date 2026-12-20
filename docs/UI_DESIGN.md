# Diseño de Interfaz (UI/UX) - PlanetCap

Documento de referencia para la interfaz gráfica en **Qt 5.15.8** (manteniendo `planetcap_core` libre de Qt/OpenGL).

## 1. Filosofía de diseño
- Pensada para **portátil de 15" en entorno nocturno**: pocos clics, controles críticos siempre visibles y cero deslumbramientos.
- Dos temas intercambiables desde un botón:
  - **Oscuro (por defecto):** grises muy bajos (`#121212` / `#1E1E1E`).
  - **Rojo Nocturno:** texto, bordes y sliders en tonos rojos/granates oscuros para preservar la adaptación a la oscuridad.

## 2. Distribución general (Layout)
```text
+----------------------------------------------------------+---------------------+
| [Cámara] [Perfil] [8b/16b] [Rec | Secuencia] [Snap]      |  Panel derecho      |
+----------------------------------------------------------+  (ancho ~280px)     |
|                                                          |                     |
|                                                          |  [1. Captura]       |
|                  ZONA DE PREVIEW                         |  Exposición / Gain  |
|              (OpenGL, ~75% del área)                     |  ROI / Binning      |
|                                                          |                     |
|   * Retícula opcional (centroide / borde de ROI)         |  [2. Histograma]    |
|   * Zoom 100% / Fit / 200%                               |  En vivo + Max %    |
|   * Selección interactiva de ROI con el ratón            |                     |
|                                                          |  [3. Herramientas]  |
|                                                          |  Grab|Foco|ADC|Guía |
+----------------------------------------------------------+---------------------+
| FPS Cap: 185 | UI: 60 | Ring: 12% | Drop: 0 | Cola: 3/5 (00:42) | Disco: 142GB |
+--------------------------------------------------------------------------------+
