# Guía del proyecto Stereo Scanner (rama `devsoph`)

Esta guía explica **qué hace el proyecto hoy**, **qué hace cada archivo**, **cómo usar
las cámaras paso a paso** y **qué falta / qué mejorar** para cumplir la rúbrica del
trabajo final (informe + repositorio + demo en vivo).

> Resumen en una línea: hoy el programa **captura pares de imágenes con dos cámaras
> USB y calibra cada cámara por separado** (intrínsecos). **Todavía NO genera
> profundidad, nube de puntos ni modelo 3D.** Eso es lo que falta para la demo.

---

## 1. Idea general: ¿qué técnica de escaneo usa?

**Visión estéreo pasiva** (como los ojos humanos):

1. Dos cámaras separadas una distancia fija (*baseline*, B) miran el mismo objeto.
2. Un mismo punto del objeto aparece en posiciones horizontales distintas en cada imagen.
   Esa diferencia en píxeles se llama **disparidad** (d).
3. Con la cámara calibrada, la profundidad sale de la fórmula:

   ```
   Z = f · B / d
   ```
   - `f` = distancia focal en píxeles (sale de la calibración intrínseca)
   - `B` = separación entre cámaras en mm (sale de la calibración estéreo)
   - `d` = disparidad en píxeles (sale del *stereo matching*)

4. Con Z de cada píxel se obtiene (X, Y, Z) → **nube de puntos** → malla 3D.

El pipeline completo de un escáner estéreo es:

| # | Etapa | Función OpenCV clave | ¿Está hecha? |
|---|-------|----------------------|:---:|
| 1 | Captura de pares L/R | `cv::VideoCapture::grab/retrieve` | ✅ |
| 2 | Detección del tablero de ajedrez | `findChessboardCorners`, `cornerSubPix` | ✅ |
| 3 | Calibración intrínseca de cada cámara | `calibrateCamera` | ✅ |
| 4 | Validación de intrínsecos | `solvePnP`, `projectPoints` | ✅ |
| 5 | **Calibración estéreo** (R, T entre cámaras) | `stereoCalibrate` | ❌ |
| 6 | **Rectificación** (alinear filas) | `stereoRectify`, `initUndistortRectifyMap`, `remap` | ❌ |
| 7 | **Mapa de disparidad** | `StereoSGBM` | ❌ |
| 8 | **Profundidad / nube de puntos** | `reprojectImageTo3D` | ❌ |
| 9 | Filtrado | outliers, rango Z, máscara | ❌ |
| 10 | Visualización 3D (OpenGL) | VBO de puntos + cámara orbital | ❌ |
| 11 | Exportar `.ply` / reconstrucción de superficie | PLY + Poisson (MeshLab/Open3D) | ❌ |

Esto coincide con el `roadmap.md` (rama `dev`): el proyecto está en **v0.3**; faltan
v0.4 → v1.0.

---

## 2. Tecnologías

| Pieza | Para qué |
|-------|----------|
| **C++17** | lenguaje |
| **OpenCV 4** | cámaras (`videoio`), imágenes (`imgcodecs`), calibración (`calib3d`) |
| **Dear ImGui** | toda la interfaz (botones, pestañas, tablas) |
| **GLFW** | crea la ventana y el contexto OpenGL |
| **GLAD** | carga las funciones de OpenGL 3.3 |
| **OpenGL 3.3 Core** | dibuja las imágenes de las cámaras como texturas |
| **CMake + vcpkg** | compilación y descarga de dependencias (`vcpkg.json`) |
| **DirectShow (Windows)** | enumerar cámaras por nombre y ruta de hardware |

---

## 3. Estructura del repositorio

```
CS8_Grafica_3d_scan/
├── CMakeLists.txt          ← cómo se compila (2 ejecutables: app + tests)
├── vcpkg.json              ← dependencias (opencv4, glfw3, glad, imgui)
├── README.md               ← README público (incompleto para la rúbrica)
├── .gitignore              ← ignora build/, capturas y sesiones de calibración
├── include/                ← cabeceras (.hpp): declaran clases y structs
├── src/                    ← implementación (.cpp)
├── tests/calibration_tests.cpp ← pruebas sintéticas sin cámaras
└── data/captures/          ← aquí se guardan las imágenes (left/, right/)
```

### Arquitectura (quién llama a quién)

```
main.cpp
  └── Application  (bucle principal, "el director")
        ├── StereoCapture        → abre las 2 cámaras y entrega pares de frames
        ├── CaptureStorage       → guarda pares PNG + metadata.csv + session.yml
        ├── CalibrationDetector  → busca el tablero de ajedrez (en un hilo aparte)
        ├── CalibrationStorage   → guarda sesiones de calibración (PNG + calibration.yml)
        ├── IntrinsicCalibration → calibra / valida cada cámara (matemática)
        ├── CameraProfileStorage → guarda perfiles YAML de cada cámara
        ├── Texture2D (x4)       → sube cv::Mat a texturas OpenGL para mostrarlas
        └── CapturePanel         → dibuja la UI con ImGui y devuelve "acciones"
```

Patrón importante: **`CapturePanel` nunca toca cámaras ni archivos**. Solo dibuja y
devuelve un `PanelActions` (ej. `startCameras = true`). `Application` lee esas
acciones y llama a la clase correcta. Separar UI de lógica = buen punto para el informe.

### El bucle principal (`Application::run`, `src/Application.cpp:220`)

Cada frame (~60 veces por segundo):

1. `glfwPollEvents()` – lee teclado/ratón.
2. `pollCalibrationDetection()` – ¿terminó el hilo que buscaba el tablero?
3. `buildPanelContext()` – arma el estado actual para la UI.
4. `panel_.draw(context)` – dibuja la UI → devuelve `actions`.
5. `renderFrame()` – OpenGL dibuja y presenta la ventana.
6. `handlePanelActions(actions)` – ejecuta lo que pidió el usuario.
7. `updateCapture()` – toma un nuevo par de las cámaras y lo sube a textura;
   si se pulsó *Capture pair*, lo guarda.
8. `maybeStartCalibrationDetection()` – lanza detección del tablero con `std::async`.

La captura es **monohilo** (en el hilo de la UI); solo la detección del tablero va en
segundo plano.

---

## 4. Qué hace cada archivo

### `src/main.cpp` (96 líneas)
Punto de entrada. Lee argumentos (`--data-dir <ruta>`, `--help`), crea `Application`
y llama a `run()`. En Windows oculta la consola si el programa se abrió con doble clic
y muestra errores fatales con `MessageBox`.

### `Application.hpp / .cpp` (~2660 líneas) — el "director"
- `initialize()`: crea la ventana GLFW (OpenGL 3.3 Core), carga GLAD, inicia ImGui,
  crea carpetas de datos, carga sesiones y perfiles existentes.
- `run()`: el bucle descrito arriba.
- `startCapture()/stopCapture()/scanCameras()`: control de cámaras.
- `updateCapture()/saveCurrentPair()`: obtiene y guarda pares.
- `handleAcquisitionFailure()`: si fallan muchos frames seguidos, detiene la captura.
- Toda la lógica de calibración: crear/abrir sesiones, guardar muestras, lanzar
  `runIntrinsicCalibration()`, `runValidation()`, guardar/invalidar perfiles,
  vista previa sin distorsión.
- `writeCaptureSessionMetadata()`: escribe `session.yml` con qué perfiles y cámaras se
  usaron al capturar.

### `StereoCapture.hpp / .cpp` (~690 líneas) — las cámaras
- `enumerateDevices()`: en **Windows** usa DirectShow (COM) para listar cámaras con su
  *FriendlyName* y *DevicePath* (ruta única de hardware). Así dos cámaras iguales
  (mismo modelo) se distinguen. Abre cada una y lee un frame para saber si está
  disponible. En **otros SO** prueba índices 0..N con `cv::CAP_ANY`.
- `start(left, right, request)`: abre ambas cámaras, pide **MJPG**, resolución y FPS.
  Devuelve advertencias si la cámara aceptó otra resolución o no usa MJPG.
- `grabPair()`: hace `grab()` izquierda, `grab()` derecha, luego `retrieve()` de
  ambas. Esto minimiza el desfase temporal entre las dos imágenes. Si cualquiera
  falla, **descarta el par** (nunca guarda un par incompleto).
- Calcula FPS medidos y pares perdidos (`droppedPairs`).

> ¿Por qué MJPG? Dos cámaras USB 1080p en formato sin comprimir (YUY2) superan el
> ancho de banda USB 2.0. Con MJPG caben ambas.

### `CaptureStorage.hpp / .cpp` (~660 líneas) — guardar capturas
- `savePair()`: codifica ambas imágenes a PNG **antes** de escribir, elige un ID común
  (`000001`, `000002`, …), escribe `left/000001.png` y `right/000001.png` y agrega una
  fila a `metadata.csv` (fecha UTC, rutas, tamaño, timestamps, FPS, FOURCC).
- `writeSessionMetadata()`: `session.yml` con perfiles, cámaras, rig (baseline, etc.).

### `CalibrationDetector.hpp / .cpp` (~200 líneas) — buscar el tablero
- `PatternConfig`: columnas y filas de **esquinas interiores** (por defecto 9×6) y
  tamaño del cuadrado en mm (por defecto 22.4 mm).
- `detect()`: convierte a gris → `findChessboardCorners` (umbral adaptativo) →
  `cornerSubPix` (precisión subpíxel).
- `normalizeCornerOrder()`: OpenCV puede devolver la esquina 0 en cualquiera de las 4
  esquinas del tablero; esta función la reordena para que la esquina 0 sea siempre la
  más cercana a la esquina superior izquierda de la imagen. **Clave para estéreo**: la
  esquina *i* de la izquierda tiene que ser la misma esquina física que la *i* derecha.
- `detectPair()`: detecta en ambas imágenes.

### `CalibrationStorage.hpp / .cpp` (~1270 líneas) — sesiones de calibración
- Cada sesión es una carpeta `data/captures/calibration/session_YYYYMMDD-HHMMSS/` con
  los PNG originales y un `calibration.yml` (patrón, esquinas detectadas, estado,
  cámaras, perfiles, configuración del rig).
- Tipos de sesión: `FullIntrinsic`, `QuickStereoRecalibration`, `Validation`.
- Permite guardar, borrar y **excluir** muestras (ej. una foto borrosa).
- Escritura atómica (archivo temporal + renombrar) para no corromper datos.

### `IntrinsicCalibration.hpp / .cpp` (~710 líneas) — la matemática
- `objectPoints()`: coordenadas 3D reales del tablero (Z = 0, separadas `squareSizeMm`).
- `calibrateIntrinsics()`: llama a `cv::calibrateCamera` con todas las muestras
  válidas de UNA cámara → obtiene:
  - **matriz K** (fx, fy, cx, cy)
  - **distorsión** (k1, k2, p1, p2, k3)
  - error RMS de reproyección, error por imagen, imágenes problemáticas (> 2 px).
- Reporte de calidad: **cobertura** (¿el tablero pasó por toda la imagen?) y
  **diversidad de poses** (¿se inclinó el tablero en distintos ángulos?).
- `validateCamera()`: con K fijo, usa `solvePnP` sobre imágenes NUEVAS y mide el error.
  Pasa si RMS global ≤ 1.5 px y ninguna vista > 2.5 px.
- `undistortImage()`: quita la distorsión con `cv::undistort`.

### `CameraProfiles.hpp / .cpp` (~740 líneas) — perfiles de cámara
- Un **perfil** = calibración intrínseca de una cámara física, guardada en YAML en
  `data/captures/calibration/profiles/`. Se puede reutilizar sin recalibrar.
- `checkProfileCompatibility()`: verifica que el perfil corresponde a la misma cámara
  (ID de hardware) y la misma resolución. Pide confirmación manual del foco/óptica
  porque eso no se puede leer de la cámara.

### `CapturePanel.hpp / .cpp` (~2780 líneas) — la interfaz
Dibuja todo con ImGui:
- **Barra lateral**: selección de cámara izquierda/derecha, resolución
  (1920×1080 … 640×480), FPS (30 … 5), MJPG, botones *Rescan*, *Start*, *Stop*.
- **Pestaña Capture**: vistas en vivo L/R, botón *Capture pair*, historial, log.
- **Pestaña Calibration**: modos (*Full Calibration*, *Quick Recalibration*,
  *Validation Only*), patrón, carga offline de pares, subpestañas *Dataset*,
  *Profiles*, *Results* (errores por imagen, mapa de cobertura), rig (baseline).
- Dibuja las esquinas detectadas encima de la imagen.

### `Texture2D.hpp / .cpp` (~110 líneas)
Convierte un `cv::Mat` (BGR) a RGBA y lo sube a una textura OpenGL
(`glTexImage2D` / `glTexSubImage2D`). Solo recrea la textura si cambia el tamaño.

### `tests/calibration_tests.cpp` (~1200 líneas)
Pruebas **sin cámaras**: genera tableros sintéticos (renderizados con una cámara
virtual conocida), verifica detección, orden de esquinas, guardado/lectura de sesiones,
que `calibrateCamera` recupera la K conocida, validación y perfiles.
Ejecutar: `ctest --test-dir build -C Release`.

### `CMakeLists.txt`
Define 2 ejecutables:
- `StereoScanner` (la app) – enlaza ImGui, GLFW, GLAD, OpenCV y en Windows
  `strmiids/ole32/oleaut32` (DirectShow).
- `CalibrationTests` – solo la parte de calibración, sin UI.

### `vcpkg.json`
Dependencias. OpenCV se pide con `calib3d`, `dshow`, `msmf`, `jpeg`, `png`, etc.
⚠️ `dshow` y `msmf` son solo de Windows.

---

## 5. Archivos que genera el programa

```
data/captures/
├── left/000001.png, 000002.png, ...      ← imágenes cámara izquierda
├── right/000001.png, 000002.png, ...     ← imágenes cámara derecha (mismo ID = mismo instante)
├── metadata.csv                          ← una fila por par
├── session.yml                           ← perfiles/cámaras/rig usados
└── calibration/
    ├── session_20261215-153000/
    │   ├── left/…png  right/…png
    │   └── calibration.yml               ← esquinas, patrón, estado
    └── profiles/
        └── <id>.yml                      ← K + distorsión de cada cámara
```

---

## 6. Cómo compilar

### En Windows (plataforma oficial del proyecto)
Seguir el `README.md`: instalar Visual Studio 2022 (C++), CMake, vcpkg, y:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 `
  -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT\scripts\buildsystems\vcpkg.cmake"
cmake --build build --config Release
.\build\Release\StereoScanner.exe
ctest --test-dir build -C Release      # pruebas
```

La primera vez OpenCV tarda 15–40 min en compilar.

### En macOS (no soportado oficialmente)
El código tiene un *fallback* para otros sistemas (prueba índices de cámara con
`CAP_ANY` → AVFoundation), pero `vcpkg.json` pide `dshow`/`msmf` que solo existen en
Windows, así que vcpkg probablemente falle. Opción para probar en Mac:

```bash
brew install opencv glfw cmake
# quitar "dshow" y "msmf" de vcpkg.json o instalar glad/imgui con vcpkg sin esas features
```

Y dar permiso de cámara a la Terminal (Ajustes → Privacidad → Cámara). Para la demo,
**usar la PC con Windows** es lo más seguro.

---

## 7. Cómo usar las cámaras (paso a paso)

### 7.1 Montaje físico (muy importante para la calidad 3D)
1. Fija las **dos cámaras en un soporte rígido** (regla, perfil de aluminio, madera).
   Si se mueven después de calibrar, la calibración estéreo deja de servir.
2. Ponlas **paralelas**, a la misma altura, mirando al frente.
3. **Baseline** (separación): para objetos a 40–80 cm, entre **6 y 12 cm** va bien.
   Más separación = más precisión en profundidad pero más zonas ocultas.
   Mídela con regla y anótala (sección *Rig* de la app).
4. Conecta cada cámara a un **puerto USB distinto** (idealmente controladores distintos);
   evita hubs sin alimentación.
5. Si las cámaras tienen **autofoco o autoexposición**, intenta fijarlos: el autofoco
   cambia la distancia focal y arruina la calibración.
6. Buena iluminación difusa. Superficies lisas sin textura (pared blanca, objetos
   brillantes) son difíciles para estéreo pasivo.

### 7.2 Iniciar la captura
1. Abre la app desde la raíz del proyecto.
2. Barra lateral → **Rescan cameras**. Aparecen las cámaras con un ID corto
   (ej. `USB Camera [315A9F63]`).
3. Elige **Left** = la cámara que está a la izquierda *mirando desde detrás de las
   cámaras* y **Right** = la otra. Si las inviertes, la disparidad sale negativa.
4. Resolución: empieza con **1280×720** (más rápido que 1080p para matching). FPS: 30.
   Deja **MJPG** activado.
5. **Start**. Revisa el log: si una cámara "aceptó otra resolución", ambas deben quedar
   iguales.
6. Tip: tapa una cámara con el dedo para confirmar cuál es cuál.

### 7.3 Calibración intrínseca (una vez por cámara/resolución)
1. Imprime un tablero de ajedrez de **10×7 cuadros** (= **9×6 esquinas interiores**).
   Pégalo en una superficie **plana y rígida** (cartón grueso, vidrio).
2. **Mide un cuadrado con regla** y escribe el valor real en *Square size (mm)*
   (por defecto 22.4 mm; si imprimiste a otra escala, cámbialo — si está mal, las
   medidas 3D salen a escala errónea).
3. Pestaña **Calibration** → modo **Full Calibration** → **New session**.
4. Mueve el tablero frente a las cámaras. Cuando ambas vistas muestren las esquinas
   detectadas (en color), pulsa **Save calibration pair**.
5. Toma **25 o más pares** variando:
   - posición (centro, esquinas, bordes de la imagen),
   - distancia (cerca/lejos),
   - inclinación (girado ~15–45° en distintos ejes).
   El tablero debe verse **completo en las dos cámaras** a la vez.
6. Pulsa **Calibrate intrinsics (left + right)**.
7. En **Results** revisa:
   - RMS < **0.5 px** excelente, < **1 px** aceptable.
   - Imágenes marcadas como problemáticas → **exclúyelas** en *Dataset* y recalibra.
   - Avisos de cobertura o poca diversidad de poses → toma más fotos.
8. Guarda un **perfil** para cada cámara (*Profiles*).
9. Opcional: modo **Validation Only** con 2–3 fotos nuevas para comprobar el perfil.
10. Activa **vista sin distorsión** para verificar que las líneas rectas se ven rectas.

### 7.4 Capturar el objeto
1. Pestaña **Capture**, coloca el objeto a la distancia de trabajo (40–80 cm).
2. **Capture pair** → se guarda `left/00000N.png` y `right/00000N.png`.
3. Para varias vistas, gira el objeto (tornamesa manual) y captura de nuevo.

> Con el código actual, ahí termina el flujo: las imágenes quedan guardadas pero
> **no se calcula profundidad**. Ver sección 8.

---

## 8. Qué falta y mejoras propuestas según la rúbrica

### 8.1 Lo imprescindible para la demo en vivo (prioridad ALTA)

La rúbrica exige mostrar **"el proceso de captura y el resultado: nube de puntos o
modelo 3D"**. Sin esto la demo no cumple. Orden recomendado:

#### a) Calibración estéreo (v0.4) — nuevo `StereoCalibration.cpp`
Con las sesiones de calibración ya guardadas (tienen esquinas L y R del mismo instante):

```cpp
double rms = cv::stereoCalibrate(
    objectPoints, cornersL, cornersR,
    K1, D1, K2, D2, imageSize,
    R, T, E, F,
    cv::CALIB_FIX_INTRINSIC);          // reutiliza los perfiles ya calculados
// |T| debe ≈ baseline medido con regla → buena verificación para el informe
```
Guardar `R, T, E, F` en `stereo.yml`.

#### b) Rectificación (v0.5)
```cpp
cv::stereoRectify(K1, D1, K2, D2, imageSize, R, T, R1, R2, P1, P2, Q,
                  cv::CALIB_ZERO_DISPARITY, 0);
cv::initUndistortRectifyMap(K1, D1, R1, P1, imageSize, CV_32FC1, map1L, map2L);
cv::initUndistortRectifyMap(K2, D2, R2, P2, imageSize, CV_32FC1, map1R, map2R);
cv::remap(left,  rectL, map1L, map2L, cv::INTER_LINEAR);
cv::remap(right, rectR, map1R, map2R, cv::INTER_LINEAR);
```
Verificación visual: dibujar **líneas horizontales** sobre ambas imágenes rectificadas;
el mismo punto debe caer en la misma fila. Captura buena para el informe.

#### c) Disparidad (v0.6)
```cpp
auto sgbm = cv::StereoSGBM::create(
    /*minDisparity*/ 0, /*numDisparities*/ 16*8, /*blockSize*/ 5);
sgbm->setP1(8 * 3 * 5 * 5);
sgbm->setP2(32 * 3 * 5 * 5);
sgbm->setUniquenessRatio(10);
sgbm->setSpeckleWindowSize(100);
sgbm->setSpeckleRange(2);
sgbm->setMode(cv::StereoSGBM::MODE_SGBM_3WAY);
cv::Mat disp16; sgbm->compute(grayL, grayR, disp16);
cv::Mat disp; disp16.convertTo(disp, CV_32F, 1.0 / 16.0);
```
Agregar **sliders ImGui** para `numDisparities`, `blockSize`, `uniquenessRatio` y
mostrar el mapa de disparidad coloreado (`applyColorMap`) en vivo. Muy vistoso en la demo.
Necesita el módulo `opencv_calib3d` (ya enlazado); `StereoSGBM` está ahí.

#### d) Nube de puntos (v0.7)
```cpp
cv::Mat xyz; cv::reprojectImageTo3D(disp, xyz, Q, true);
// filtrar: disp > minDisp, Z dentro de [Zmin, Zmax], color = rectL(y,x)
```
Exportar a **`.ply`** (texto, fácil de escribir a mano):
```
ply
format ascii 1.0
element vertex N
property float x
property float y
property float z
property uchar red
property uchar green
property uchar blue
end_header
x y z r g b
...
```
Así se puede abrir en **MeshLab / CloudCompare** aunque la vista OpenGL no esté lista.

#### e) Visor 3D OpenGL (v0.8) — la parte de "Gráfica"
Nueva pestaña **3D View**: VBO con (x,y,z,r,g,b), `glDrawArrays(GL_POINTS)`, shader
simple, cámara orbital con el ratón (rotar/zoom), renderizado a un *framebuffer* y
mostrado dentro de ImGui con `ImGui::Image`. Ya tienen OpenGL 3.3 + GLAD montado.

#### f) Filtrado y superficie (v0.9)
- Filtrado: recortar por rango Z, quitar puntos aislados (*statistical outlier
  removal*), filtro WLS de disparidad (`ximgproc`, opcional).
- Superficie: exportar PLY y hacer **Poisson** en MeshLab/Open3D, o triangular
  directamente la rejilla de píxeles (cada 2×2 píxeles válidos vecinos = 2 triángulos)
  — fácil y rápido de implementar en C++.

### 8.2 Para el informe (sección "Resultados y evaluación")
Agregar al código cosas que **generen evidencia**:
- **Tiempos**: medir con `std::chrono` rectificación, SGBM, reproyección y mostrarlos
  en la UI y en un log → "tiempo de procesamiento".
- **Precisión**: escanear un objeto de medidas conocidas (una caja, el propio tablero)
  y comparar distancia medida vs. real. Ej.: distancia entre dos esquinas del tablero
  en la nube vs. `squareSizeMm`. Reportar error absoluto y %.
- **Error de calibración**: RMS intrínseco (ya existe), RMS estéreo, |T| vs. baseline
  medido, error epipolar (|yL − yR| tras rectificar).
- **Ruido / zonas no reconstruidas**: porcentaje de píxeles con disparidad inválida
  (fácil de calcular) + captura del mapa de disparidad con huecos.
- **Varias vistas**: capturas de la nube desde frente, lado, arriba (botones de vista
  predefinida en el visor 3D).

### 8.3 Para el repositorio (rúbrica: README.md)
El README actual solo tiene requisitos, compilación y ejecución. Le **falta**:
- [ ] Descripción del proyecto y **técnica de escaneo** (estéreo pasivo, fórmula Z=fB/d).
- [ ] **Hardware requerido** concreto: modelo de cámaras, baseline usado, soporte,
      tablero (tamaño de cuadro), iluminación.
- [ ] **Software y librerías** con versiones.
- [ ] **Ejemplo de uso** paso a paso (puede ser un resumen de la sección 7).
- [ ] **Imágenes/capturas del resultado**: UI, tablero detectado, rectificación,
      disparidad, nube de puntos. Guardarlas en `docs/img/`.
- [ ] Integrantes y referencias.

### 8.4 Mejoras técnicas del código actual (prioridad MEDIA/BAJA)
| Mejora | Por qué |
|--------|---------|
| Mover la captura a un hilo propio | Hoy `grab/retrieve` corre en el hilo de la UI; a 1080p puede congelar la interfaz. |
| Desactivar autofoco/autoexposición (`CAP_PROP_AUTOFOCUS=0`, `CAP_PROP_FOCUS`, `CAP_PROP_AUTO_EXPOSURE`) | El autofoco invalida la calibración. |
| Soporte multiplataforma en `vcpkg.json` (`"platform": "windows"` en features dshow/msmf) | Poder compilar en Mac/Linux. |
| Partir `Application.cpp` (2660 líneas) y `CapturePanel.cpp` (2780) | Ej. `CalibrationController`, `CalibrationTab`, `CaptureTab`. Más fácil de explicar en la presentación. |
| Detectar tablero con `findChessboardCornersSB` | Más robusto y preciso que el clásico. |
| Botón "Auto-capture" cuando el tablero esté quieto y detectado | Calibrar más rápido. |
| Atajos de teclado (Espacio = capturar) | Comodidad en la demo. |
| Guardar automáticamente PLY + disparidad + tiempos junto a cada par | Evidencia para el informe sin trabajo extra. |
| Agregar pruebas sintéticas para estéreo (dos cámaras virtuales con R, T conocidos) | Reutilizar el generador sintético que ya existe en los tests. |

### 8.5 Plan sugerido (orden de trabajo)
1. Montar rig rígido + calibrar intrínsecos con hardware real (ya se puede hoy).
2. `stereoCalibrate` + guardar `stereo.yml` → verificar |T| ≈ baseline.
3. Rectificación + líneas epipolares en la UI.
4. SGBM con sliders + mapa de disparidad en vivo.
5. `reprojectImageTo3D` + exportar PLY → abrir en MeshLab (**mínimo viable para la demo**).
6. Visor 3D OpenGL dentro de la app.
7. Filtros, mediciones, tiempos → informe.
8. README completo con capturas.

---

## 9. Guion para la demo en vivo (cuando esté el pipeline)
1. Mostrar el rig y explicar baseline.
2. Abrir app → Rescan → Start → vistas en vivo.
3. Cargar perfiles + calibración estéreo ya hechos (no calibrar en vivo: toma tiempo).
4. Mostrar rectificación con líneas epipolares.
5. Poner el objeto → mapa de disparidad en vivo, mover sliders.
6. Capturar → nube de puntos en el visor 3D, girarla.
7. Exportar PLY → mostrar malla en MeshLab.
8. Plan B: tener un dataset ya capturado y procesarlo offline si fallan las cámaras.

### Preguntas probables y respuestas cortas
- **¿Por qué grab() y luego retrieve()?** Para que las dos imágenes se tomen lo más
  cerca posible en el tiempo; no hay sincronización por hardware.
- **¿Por qué 9×6 si el tablero tiene 10×7 cuadros?** OpenCV cuenta esquinas interiores.
- **¿Qué es el error RMS de reproyección?** Distancia promedio (px) entre las esquinas
  detectadas y las que predice el modelo calibrado.
- **¿Por qué rectificar?** Para que la búsqueda de correspondencias sea 1D (misma fila).
- **¿De dónde sale Z?** `Z = f·B/d`; en código, la matriz `Q` de `stereoRectify`.
- **¿Por qué hay huecos?** Zonas sin textura, brillos, oclusiones (lo que ve una cámara
  y la otra no) y fuera del rango de disparidades.
- **¿Por qué MJPG?** Ancho de banda USB 2.0 para dos cámaras.

---

## 10. Referencias útiles
- OpenCV – Camera Calibration and 3D Reconstruction (`calib3d`):
  https://docs.opencv.org/4.x/d9/d0c/group__calib3d.html
- Tutorial calibración de cámara: https://docs.opencv.org/4.x/dc/dbb/tutorial_py_calibration.html
- Tutorial mapa de disparidad: https://docs.opencv.org/4.x/dd/d53/tutorial_py_depthmap.html
- Hirschmüller, H. (2008). *Stereo Processing by Semiglobal Matching and Mutual
  Information*. IEEE TPAMI. (algoritmo SGBM)
- Zhang, Z. (2000). *A Flexible New Technique for Camera Calibration*. IEEE TPAMI.
  (método del tablero)
- Hartley & Zisserman, *Multiple View Geometry in Computer Vision*.
- Kazhdan, Bolitho, Hoppe (2006). *Poisson Surface Reconstruction*.
- Dear ImGui: https://github.com/ocornut/imgui · GLFW: https://www.glfw.org ·
  MeshLab: https://www.meshlab.net · Formato PLY: http://paulbourke.net/dataformats/ply/
