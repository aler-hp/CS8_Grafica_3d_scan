# Stereo Scanner — captura, calibración intrínseca y perfiles de cámara

Aplicación de escritorio en C++ para adquirir pares de imágenes de dos cámaras USB,
adquirir datasets de calibración detectando un tablero de ajedrez en ambas vistas,
calibrar **cada cámara de forma independiente**, validar los intrínsecos y guardar
perfiles persistentes reutilizables. Incluye **captura, previsualización, detección de
patrón, calibración intrínseca offline, validación con intrínsecos fijos y preparación de
datasets de recalibración rápida estéreo**. La estimación de extrínsecos estéreo
(`cv::stereoCalibrate()`), la rectificación, la correspondencia, la disparidad, la
triangulación y la reconstrucción 3D quedan fuera de alcance en v0.3; las imágenes
originales y las esquinas se conservan para etapas posteriores.

- C++17
- OpenCV (`cv::VideoCapture`, `cv::imencode`, `cv::findChessboardCorners`,
  `cv::cornerSubPix`, `cv::calibrateCamera`, `cv::projectPoints`, `cv::solvePnP`,
  `cv::undistort`, `cv::FileStorage`)
- Dear ImGui con backends oficiales GLFW + OpenGL 3
- OpenGL 3.3 Core, GLFW, GLAD
- CMake y vcpkg
- Windows 10/11 x64

## Estado actual

La captura es **monohilo**: la apertura de cámaras, `grab()`/`retrieve()` y la escritura
del par se ejecutan en el mismo hilo que la interfaz. Es una decisión deliberada para
esta etapa. Si la adquisición bloquea la interfaz de forma significativa en el equipo
final, el siguiente paso natural es trasladar `StereoCapture` a un hilo dedicado
manteniendo esta misma API.

La detección del tablero de calibración se ejecuta en un hilo de trabajo en segundo
plano (`std::async`) sobre una copia exacta del par que se muestra. La interfaz sigue
respondiendo mientras se detecta el patrón y las esquinas guardadas siempre
corresponden a la pareja de imágenes guardada. En la pestaña **Calibration** la vista
en vivo se actualiza al ritmo de finalización de la detección; la pestaña **Capture**
mantiene la previsualización en vivo original.

No se asume sincronización electrónica entre las cámaras. Cada par se forma con un
`grab()` por cámara seguido de un `retrieve()` por cámara; si cualquiera de las cuatro
operaciones falla, el par se descarta y no se publica ni se guarda.

### Estado v0.3

- La calibración intrínseca se ejecuta **offline** con `cv::calibrateCamera()` usando
  las esquinas subpíxel guardadas en las sesiones de v0.2; no requiere cámaras
  conectadas. Cada cámara se calibra por separado con el modelo estándar de pinhole y
  cinco coeficientes de distorsión `(k1, k2, p1, p2, k3)`.
- Los resultados se guardan como **perfiles de cámara** YAML individuales bajo
  `data/captures/calibration/profiles/`, con identidad de hardware disponible,
  resolución/configuración de captura, configuración óptica/foco cuando se registra,
  matriz intrínseca, distorsión, modelo/flags, sesión fuente, patrón, estadísticas de
  error, muestras incluidas/excluidas, fecha y estado de validación.
- La pestaña **Calibration** ofrece tres modos: **Full Calibration**, **Quick
  Recalibration (preparation)** y **Validation Only**.
- **Quick Recalibration** en v0.3 solo prepara el dataset reducido y la sesión estéreo
  que referencia ambos perfiles; queda marcada `pending_extrinsic_calibration`. No se
  estiman extrínsecos estéreo ni se afirma que la recalibración rápida esté completada.
- **v0.4 debe completar Quick Recalibration estimando los extrínsecos estéreo con
  `cv::stereoCalibrate()` y `cv::CALIB_FIX_INTRINSIC`, preservando las matrices
  intrínsecas y los coeficientes de distorsión de los perfiles seleccionados.** La
  validación de v0.3 se limita a la calibración intrínseca individual; la geometría
  estéreo y la validación epipolar corresponden a v0.4/v0.5.
- Las pruebas automáticas de v0.3 son sintéticas/offline; no se ha realizado todavía una
  validación con hardware real y tablero impreso para esta etapa.

## Requisitos

- Windows 10/11 de 64 bits.
- Visual Studio 2022 o superior con la carga de trabajo **Desarrollo para el escritorio
  con C++** y un Windows SDK instalado.
- CMake 3.21 o superior.
- Git.
- vcpkg.
- Dos cámaras USB. El proyecto se ha preparado para las Xiaomi IMILAB CMSXJ22A, pero
  funciona con cámaras expuestas por DirectShow en Windows. La enumeración usa el nombre
  y la ruta de hardware de cada dispositivo, de modo que dos cámaras del mismo modelo se
  muestran como entradas separadas.
- Recomendado: conectar cada cámara a un controlador USB distinto y evitar hubs sin
  alimentación.

## Instalación de vcpkg

```powershell
git clone https://github.com/microsoft/vcpkg.git C:\dev\vcpkg
C:\dev\vcpkg\bootstrap-vcpkg.bat
$env:VCPKG_ROOT = "C:\dev\vcpkg"
[Environment]::SetEnvironmentVariable("VCPKG_ROOT", $env:VCPKG_ROOT, "User")
```

Abra una terminal nueva después de definir `VCPKG_ROOT`.

No es necesario ejecutar `vcpkg integrate install`: el proyecto usa el modo manifiesto
(`vcpkg.json`) y el toolchain de CMake. vcpkg descargará y compilará las dependencias
la primera vez. OpenCV se compila desde fuente y puede tardar entre 15 y 40 minutos
según el equipo.

## Compilación

Desde la raíz del proyecto:

```powershell
cd C:\ruta\al\proyecto\3d-scan

cmake -S . -B build -G "Visual Studio 17 2022" -A x64 `
  -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT\scripts\buildsystems\vcpkg.cmake"

cmake --build build --config Release
```

Notas:

- Si usa otra versión de Visual Studio, consulte `cmake --help` y cambie el nombre del
  generador (por ejemplo, `"Visual Studio 18 2026"`). Para Ninja, omita `-G` y `-A`,
  ejecute CMake desde un entorno de desarrollador y añada
  `-DCMAKE_BUILD_TYPE=Release`.
- `-A x64` asegura el triplet x64 de vcpkg. Si compila para otra arquitectura, use el
  triplet correspondiente.
- El toolchain de vcpkg copia automáticamente las DLL necesarias junto al ejecutable
  en Windows (`VCPKG_APPLOCAL_DEPS`). Si se desactiva esa opción, habrá que añadir
  `vcpkg_installed\x64-windows\bin` al `PATH` o copiar las DLL manualmente.
- El manifiesto solicita OpenCV con las capacidades necesarias: `calib3d` (detección del
  tablero), `videoio` con DirectShow y Media Foundation, `imgcodecs` con JPEG y PNG,
  sistema de archivos y soporte de hilos. El ejecutable enlaza explícitamente
  `opencv_core`, `opencv_imgproc`, `opencv_imgcodecs`, `opencv_videoio` y
  `opencv_calib3d`. La captura usa DirectShow; Media Foundation permanece en el
  manifiesto pero no se mezcla con los índices de DirectShow. En Windows también se
  enlazan `strmiids`, `ole32` y `oleaut32` para enumerar nombre y ruta de hardware.
  Si ya tenía un `build/` o `vcpkg_installed/` de la versión anterior, vuelva a
  configurar tras actualizar `vcpkg.json`.

## Ejecución

```powershell
cd C:\ruta\al\proyecto\3d-scan
.\build\Release\StereoScanner.exe
```

Con generadores de configuración única (por ejemplo Ninja), el ejecutable suele estar
en `.\build\StereoScanner.exe`.

El directorio de salida predeterminado es `data/captures`, **relativo al directorio de
trabajo**. Por eso conviene lanzar el ejecutable desde la raíz del proyecto. También se
puede indicar otra ruta:

```powershell
.\build\Release\StereoScanner.exe --data-dir D:\capturas\escaneo
```

`--help` muestra las opciones disponibles. Al depurar desde Visual Studio, CMake
configura el directorio de trabajo del depurador a la raíz del proyecto.

## Uso

1. Conecte ambas cámaras y espere a que Windows las reconozca. Al arrancar, la
   aplicación enumera las cámaras DirectShow, comprueba su disponibilidad y
   preselecciona las dos cámaras físicas si están disponibles.
2. Si conecta o libera cámaras después, pulse **Rescan cameras**. El resultado se
   muestra en el registro y en los selectores. Cada entrada muestra el nombre de
   Windows y un sufijo único de su ruta de hardware (por ejemplo,
   `1: USB Camera [315A9F63]`); así dos cámaras del mismo modelo no se confunden.
   Una cámara ocupada por otra aplicación sigue apareciendo, marcada como
   `(unavailable)`.
3. Seleccione una cámara para **Left camera** y otra distinta para **Right camera**.
   El selector deshabilita el dispositivo ya asignado a la otra posición y los
   dispositivos no disponibles.
4. Elija resolución y FPS. Los valores iniciales son 1920 × 1080 y 30 FPS, con
   **Request MJPEG** activado.
5. Pulse **Start**. Los selectores y ajustes se bloquean mientras las cámaras están
   abiertas.
6. Compruebe en cada visor y en el panel lateral:
   - resolución efectivamente aceptada;
   - FPS reportados por el backend;
   - FPS medidos en vivo;
   - formato FourCC activo (`MJPG`, `YUY2`, etc.);
   - backend usado (`DSHOW`);
   - estado de conexión.
7. Pulse **Capture pair** o la barra espaciadora para guardar un par. La barra
   espaciadora solo actúa si las cámaras están iniciadas, hay un par completo y el
   almacenamiento está disponible.
8. Pulse **Stop** para liberar las cámaras.

El panel inferior muestra el registro de actividad, el historial de capturas y la barra
de estado. El historial se carga desde `metadata.csv` al arrancar; el registro de
actividad contiene los eventos de la sesión actual.

### Pestaña Calibration

La ventana principal tiene dos pestañas: **Capture** (funcionamiento descrito arriba) y
**Calibration**.

#### Adquisición y detección (v0.2, se conserva)

1. El patrón por defecto es un tablero de **9 × 6 esquinas interiores** con cuadrados de
   **22.4 mm**. Los campos *Inner corners per row (columns)*, *Inner corner rows* y
   *Square size (mm)* permiten cambiarlo; el botón *Reset defaults* restaura 9 × 6 y
   22.4 mm. El tamaño físico se guarda en mm y se usa para generar las coordenadas 3D
   del tablero.
2. Con las cámaras iniciadas, la pestaña Calibration detecta el tablero en ambas vistas
   en segundo plano y lo superpone a la previsualización mediante el draw list de Dear
   ImGui, sin modificar las imágenes originales. El orden de las esquinas se normaliza
   para que ambos visores usen los mismos índices físicos; la esquina 0 se resalta en
   amarillo.
3. Cada visor muestra el estado de detección y el número de esquinas detectadas
   (`Detected corners: 54 / 54` o `0 / 54`). Las coordenadas se refinan a precisión
   subpíxel con `cv::cornerSubPix`.
4. **Save calibration pair** solo se habilita cuando el patrón completo se detecta en
   ambas imágenes de la misma pareja mostrada. Si no hay un dataset activo, se crea uno
   automáticamente con el tipo correspondiente al modo de trabajo seleccionado (Full,
   Quick o Validation).
5. **Offline detection**: escriba las rutas de una imagen izquierda y una derecha ya
   capturadas (por ejemplo `data/captures/left/000001.png` y
   `data/captures/right/000001.png`) y pulse **Load && detect pair**. No se necesitan
   cámaras; el par puede guardarse en un dataset Full, Quick o Validation.
6. **Dataset**: el selector y **Open** reabren un dataset guardado (Full, Quick o
   Validation); la tabla muestra ID, fecha, resolución, número de esquinas, estado
   incluida/excluida/inválida y acciones. **View** carga una muestra guardada con sus
   esquinas en los visores. **Delete** solo está disponible para muestras inválidas.
   Las muestras válidas pueden **Exclude/Include** de forma reversible; tras cambiar la
   inclusión hay que recalibrar/validar y los resultados anteriores se descartan.
7. Si se cambia el patrón con un dataset activo de otro patrón, cree un dataset nuevo
   para guardar; no se mezclan configuraciones de patrón ni resoluciones de cámara en un
   mismo dataset.

#### Modos de trabajo v0.3

- **Full Calibration**: se usa cuando no existen perfiles intrínsecos compatibles, cuando
  cambia la cámara, la resolución/recorte del sensor, el foco o la configuración óptica
  (incluido zoom digital), o cuando falla la validación. Recomendación: aproximadamente
  **25–30 parejas diversas** para la calibración inicial. Pulsar **Calibrate intrinsics
  (left + right)** ejecuta `cv::calibrateCamera()` por separado para izquierda y derecha.
  No se guardan perfiles automáticamente; hay que revisar los resultados y crear los
  perfiles explícitamente.
- **Quick Recalibration (preparation)**: se usa cuando existen perfiles intrínsecos
  compatibles y las cámaras se han reposicionado, desmontado o vuelto a montar. En v0.3
  solo se prepara el dataset reducido (**5–10 parejas** inicialmente, ampliable a
  **10–15** si es necesario), se crea la sesión estéreo que referencia ambos perfiles y el
  rig físico, y se conservan las matrices intrínsecas y la distorsión. La sesión queda
  **Pending extrinsic calibration (v0.4)**. No se ejecuta `cv::stereoCalibrate()` ni se
  generan resultados extrínsecos ficticios. Los pares de validación independientes se
  adquieren en un dataset Validation Only separado.
- **Validation Only**: se usa cuando las cámaras permanecen en la configuración calibrada.
  Se cargan los perfiles compatibles y se validan imágenes independientes (recomendado
  **2–3 parejas**) mediante una sesión Validation o una pareja offline cargada y
  detectada. Para cada imagen se estima la pose con `cv::solvePnP()` usando los
  intrínsecos fijos del perfil y se calculan errores de reproyección con
  `cv::projectPoints()`. Los intrínsecos no se modifican. La validación v0.3 es solo
  individual por cámara; la geometría estéreo/epipolar no se valida todavía.

#### Perfiles de cámara

- En **Camera profiles** se seleccionan los perfiles izquierdo y derecho (deben ser
  distintos), se muestra su resolución, error RMS y estado de validación, y un indicador
  de compatibilidad con la configuración actual.
- La compatibilidad comprueba identidad de hardware (ruta de dispositivo, nunca el
  índice de cámara), resolución y configuración de patrón. Como DirectShow/OpenCV no
  permiten verificar automáticamente cambios de foco, óptica o zoom digital, se exige la
  confirmación explícita *Confirm camera identity, resolution, focus and optical setup
  match selected profiles*. Si no hay identificador de hardware fiable (por ejemplo un
  dataset v0.2 o sin ruta de dispositivo), la confirmación manual es obligatoria y la
  etiqueta del perfil identifica la cámara.
- En **Full Calibration**, tras una calibración correcta, se pueden crear perfiles
  izquierdo y derecho de forma independiente, indicando etiqueta, configuración óptica y
  foco opcionales y confirmando la identidad física. Los perfiles nuevos reciben un ID
  único y se guardan como `profiles/<profile_id>.yml`; nunca se sobrescribe un perfil
  existente salvo que se marque explícitamente **Replace selected ... profile**.
- En la pestaña **Profiles** se inspecciona el perfil seleccionado (identidad de
  hardware, captura, óptica/foco, patrón, modelo/flags, K, distorsión, error RMS/medio/
  máximo, muestras incluidas/excluidas, fecha, sesión fuente y estado de validación).
  También se pueden asociar perfiles a izquierda/derecha y **invalidar explícitamente**
  un perfil; el perfil invalidado permanece en disco para inspección pero se rechaza en
  Quick Recalibration y Validation.
- Cambios que deben invalidar los intrínsecos: reemplazo de cámara, cambio de
  resolución/recorte, cambio de foco/óptica/zoom digital o validación independiente
  fallida. Cambios que invalidan los extrínsecos estéreo: cambio de línea base,
  orientación relativa, desplazamiento independiente o desmontaje sin garantía de la
  pose relativa. Mover todo el conjunto rígido sin cambiar la geometría relativa no
  invalida inherentemente los intrínsecos. Cambios solo de iluminación no invalidan los
  intrínsecos. Si la configuración estéreo cambia pero los perfiles intrínsecos siguen
  siendo compatibles, se recomienda Quick Recalibration.

#### Resultados, calidad y overlays

- La pestaña **Results** muestra las matrices intrínsecas y los coeficientes de
  distorsión, RMS global, error medio y máximo, errores por imagen, avisos de diversidad
  de pose/cobertura/resultados implausibles y la tabla de validación independiente.
- Los umbrales numéricos (por ejemplo RMS global orientativo ≤ 1,5 px y error máximo por
  vista ≤ 2,5 px, o marcar vistas problemáticas por encima de 2 px) son **guía
  diagnóstica**, no garantías absolutas de exactitud. La aplicación no elimina muestras
  automáticamente para reducir el error.
- La cobertura espacial de esquinas se visualiza por cámara. En las imágenes originales,
  las esquinas detectadas se dibujan en blanco/verde y las reproyectadas como cruces
  magenta (botón **View** en Dataset o Results). El checkbox **Undistorted preview**
  alterna las vistas originales/corregidas con `cv::undistort()` sin modificar nunca las
  imágenes capturadas; en modo undistorted se ocultan los overlays.
- El estado de validación se actualiza en el perfil solo mediante una acción explícita
  **Record ... validation result in profile**; nunca se modifican automáticamente K ni la
  distorsión. Un fallo de validación marca el perfil como `Validation failed`, que pasa a
  ser no utilizable hasta una nueva calibración Full.

## Arquitectura

```text
StereoScanner/
├── CMakeLists.txt
├── vcpkg.json
├── README.md
├── include/
│   ├── Application.hpp
│   ├── StereoCapture.hpp
│   ├── Texture2D.hpp
│   ├── CaptureStorage.hpp
│   ├── CapturePanel.hpp
│   ├── CalibrationDetector.hpp
│   ├── CalibrationStorage.hpp
│   ├── CameraProfiles.hpp
│   └── IntrinsicCalibration.hpp
├── src/
│   ├── main.cpp
│   ├── Application.cpp
│   ├── StereoCapture.cpp
│   ├── Texture2D.cpp
│   ├── CaptureStorage.cpp
│   ├── CapturePanel.cpp
│   ├── CalibrationDetector.cpp
│   ├── CalibrationStorage.cpp
│   ├── CameraProfiles.cpp
│   └── IntrinsicCalibration.cpp
├── tests/
│   └── calibration_tests.cpp
└── data/
    └── captures/
```

| Clase | Responsabilidad |
| --- | --- |
| `Application` | GLFW, contexto OpenGL 3.3, Dear ImGui, bucle principal, tema, ciclo de vida de texturas, detección asíncrona, calibración/validación offline, compatibilidad de perfiles y orquestación. |
| `StereoCapture` | Enumeración DirectShow con nombre y ruta única, apertura y configuración de `cv::VideoCapture` en el backend e índice exactos, adquisición `grab()`/`retrieve()`, estado y errores de cámara. No depende de ImGui. |
| `Texture2D` | Conversión BGR/BGRA/escala de grises a RGBA, carga en una textura OpenGL reutilizable, liberación RAII. |
| `CaptureStorage` | Creación de la estructura de salida, IDs, PNG, `metadata.csv`, historial, recuento y `session.yml` de la sesión de adquisición normal. |
| `CapturePanel` | Construcción de la interfaz (Capture y Calibration con subpestañas Dataset/Profiles/Results), superposición de esquinas detectadas/reproyectadas y traducción de acciones a `PanelActions`. No abre cámaras ni escribe archivos. |
| `CalibrationDetector` | Detección de tablero con OpenCV, refinamiento subpíxel y normalización del orden de esquinas. Sin E/S ni interfaz. |
| `CalibrationStorage` | Sesiones separadas Full/Quick/Validation, PNG originales, serialización YAML con `cv::FileStorage`, metadatos de cámara/rig/perfiles, inclusión/exclusión reversible, validación, reapertura y eliminación. |
| `CameraProfiles` | Estructura `CameraProfile`, estados de validación, comprobación de compatibilidad y `CameraProfileStorage` YAML individual sin sobrescritura automática. |
| `IntrinsicCalibration` | Puntos 3D del tablero en mm, `cv::calibrateCamera()`, errores por vista con `cv::projectPoints()`, diagnóstico de cobertura/diversidad/plausibilidad, validación con pose fija (`cv::solvePnP()`), creación de perfiles y vista undistorted. |

Flujo por fotograma:

1. La interfaz se dibuja y devuelve acciones.
2. El fotograma se presenta antes de cualquier operación potencialmente bloqueante.
3. `Application` procesa Start/Stop/Scan y luego adquiere un par.
4. Si el par es completo, se actualizan las dos texturas (o se redimensiona su
   almacenamiento si cambió la resolución).
5. Si se solicitó una captura, `CaptureStorage` codifica y guarda ese mismo par fresco.
6. Los errores se registran sin inundar el log: el primero y luego cada 30 intentos.

Puntos de extensión para etapas posteriores: los pares originales y sus metadatos ya
están en disco; un futuro módulo de calibración/rectificación puede leerlos sin tocar la
capa de captura. No hay módulos vacíos ni implementaciones ficticias de esas etapas.

### Texturas y OpenGL

- Cada fotograma se convierte con `cv::cvtColor` a RGBA en un `cv::Mat` persistente:
  `BGR → RGBA`, `BGRA → RGBA` o `GRAY → RGBA`.
- Se fija `GL_UNPACK_ALIGNMENT` a `1`; si una matriz no es continua se clona para evitar
  problemas de *stride*.
- La textura se crea una vez. Solo se vuelve a llamar a `glTexImage2D` cuando cambian
  las dimensiones; en caso contrario se usa `glTexSubImage2D`.
- Las texturas se liberan antes de destruir el contexto OpenGL, en `Application::shutdown`.
- La orientación es la nativa de OpenCV: la fila 0 es la parte superior de la imagen y
  las UV por defecto de `ImGui::Image` la muestran correctamente.
- `ImGui::Image` conserva la relación de aspecto calculando el tamaño que cabe en el
  área disponible.

## Almacenamiento

```text
data/captures/
├── left/
│   ├── 000001.png
│   └── 000002.png
├── right/
│   ├── 000001.png
│   └── 000002.png
├── metadata.csv
└── session.yml
```

`session.yml` es la metadata de la sesión de adquisición de objetos normal
(`session_kind: object_acquisition`): referencia los IDs de perfil izquierdo/derecho
seleccionados, identidades de cámara, resolución/configuración de captura, patrón
(columnas, filas, tamaño en mm y unidad) y configuración del rig (línea base, distancia
de trabajo, posicionamiento y notas cuando estén disponibles). El estado
`stereo_calibration_status` es `not_calibrated` en v0.3 porque no existe todavía solver
extrínseco. Las imágenes y `metadata.csv` originales no cambian de formato.

- Ambas imágenes comparten el mismo identificador de seis dígitos.
- Antes de escribir se comprueba que ninguno de los dos nombres exista. Si la escritura
  de una imagen o de la fila de metadatos falla, se eliminan las imágenes parciales y se
  informa el error.
- Se codifican primero ambas imágenes PNG y después se escriben los archivos.
- Las imágenes se guardan **sin modificaciones**: no se rectifican ni se convierten a
  otro espacio de color.
- Las rutas del CSV son relativas a la raíz de capturas.
- La asignación de IDs es de un único proceso. No ejecute dos instancias simultáneas
  sobre la misma carpeta de capturas.

Columnas de `metadata.csv`:

| Columna | Contenido |
| --- | --- |
| `capture_id` | Identificador común, seis dígitos. |
| `captured_at_utc` | Marca temporal del host al completar el par, ISO 8601 UTC. |
| `captured_at_unix_ms` | La misma marca en milisegundos Unix. |
| `left_path`, `right_path` | Rutas relativas de las imágenes. |
| `left_timestamp_ms`, `right_timestamp_ms` | `CAP_PROP_POS_MSEC` si el backend lo proporciona; `-1` si no. |
| `left_width`, `left_height`, `right_width`, `right_height` | Resolución real de cada imagen. |
| `left_fps`, `right_fps` | FPS reportados por el backend al abrir. |
| `left_fourcc`, `right_fourcc` | Formato activo reportado por el backend. |

No se asume que los FPS reportados sean exactos; la interfaz muestra además una medida
en vivo. Tampoco se asume que las marcas de cámara estén alineadas: son las disponibles
en el backend.

### Sesiones de calibración

Las sesiones se guardan separadas bajo `data/captures/calibration/` (relativo al
directorio de trabajo o al `--data-dir` indicado):

```text
data/captures/calibration/
├── profiles/
│   ├── profile_20261214-152500.yml
│   └── profile_20261214-152612.yml
└── session_20261214-153000/
    ├── left/
    │   └── 000001.png
    ├── right/
    │   └── 000001.png
    └── calibration.yml
```

- Cada sesión tiene su propia configuración de patrón (`columns`, `rows`,
  `square_size_mm`, `unit: mm`) y su propia lista de muestras; guardar con otro patrón en
  una sesión existente se rechaza. Tampoco se mezclan resoluciones de imagen distintas
  en una misma sesión.
- `calibration.yml` incluye `session_kind` (`full_intrinsic`,
  `quick_stereo_recalibration` o `validation`), `status` (por ejemplo
  `pending_extrinsic_calibration` para Quick), perfiles referenciados
  (`left_profile_id`, `right_profile_id`), identidades de cámara, configuración de
  captura, rig físico y, por muestra, `excluded`. Las sesiones v0.2 sin esos campos se
  abren como `full_intrinsic` con `excluded` falso.
- Los PNG se escriben sin modificar a partir de la misma pareja de `cv::Mat` sobre la
  que se calcularon las esquinas; las coordenadas se guardan en una matriz
  `CV_32FC2` dentro de `calibration.yml` (formato YAML de OpenCV FileStorage).
- Antes de escribir se codifican ambas imágenes y se validan que las esquinas estén
  completas, sean finitas y estén dentro de la imagen. Si una escritura falla se
  eliminan los archivos parciales y se conserva el YAML anterior.
- Al reabrir una sesión se validan los archivos de imagen, sus dimensiones, el número de
  esquinas y los rangos de coordenadas. Las muestras inválidas se marcan y pueden
  eliminarse desde la interfaz.
- Los **perfiles** se guardan uno por archivo YAML en `calibration/profiles/`. Incluyen
  `profile_id` único, etiqueta/identidad de hardware, resolución, configuración de
  captura, óptica/foco, `camera_matrix`, `distortion_coefficients` (k1, k2, p1, p2, k3),
  modelo/flags, sesión fuente, patrón y unidad, error RMS/medio/máximo, listas de
  muestras incluidas/excluidas, fecha de calibración y estado de validación
  (`unvalidated`, `validated`, `failed` o `invalidated`). `saveNewProfile()` se niega a
  sobrescribir; reemplazar o invalidar requiere una acción explícita.

### Pruebas sin cámaras

Además de la detección offline desde la pestaña Calibration, el proyecto compila
`CalibrationTests`, una prueba de consola **sintética y offline** (no requiere cámaras ni
tablero impreso) que comprueba:

- detección de tablero y refinamiento subpíxel, orden consistente de esquinas, rechazo de
  configuraciones/muestras inválidas, serialización YAML, reapertura de sesiones,
  detección offline sobre PNG y eliminación de muestras inválidas (v0.2);
- apertura de sesiones v0.2 legadas sin campos v0.3;
- calibración intrínseca completa offline con `cv::calibrateCamera()` para dos cámaras
  sintéticas con intrínsecos distintos, errores por vista, poses y estadísticas;
- creación, guardado y carga YAML de perfiles, no sobrescritura automática y reemplazo
  explícito;
- comprobaciones de compatibilidad por identidad de hardware, resolución y confirmación
  explícita, rechazo de perfiles incompatibles/invalidados y confirmación manual cuando
  falta ID de hardware;
- preparación de un dataset Quick reducido de 5 parejas, estado
  `pending_extrinsic_calibration`, referencias a perfiles/rig y preservación de las
  matrices intrínsecas y distorsión;
- validación independiente con pose fija, rechazo por resolución incompatible,
  detección de perfil erróneo y persistencia explícita del estado de validación;
- exclusión/inclusión reversible de muestras y recálculo, rechazo de resoluciones
  mezcladas, vista undistorted y metadata `session.yml` de adquisición normal.

```powershell
ctest --test-dir build -C Release --output-on-failure
```

También puede ejecutarse directamente:

```powershell
.\build\Release\CalibrationTests.exe
```

Estas pruebas son sintéticas/offline. La validación con las dos cámaras USB reales y un
tablero impreso (calibración intrínseca real, precisión de reproyección y validación con
imágenes independientes) **no se ha ejecutado en esta etapa** y debe realizarse antes de
considerar validados los perfiles de hardware.

## Procedimiento para probar ambas cámaras

1. Cierre aplicaciones que puedan tener las cámaras ocupadas (Teams, Zoom, OBS,
   navegador, cámara de Windows).
2. Compruebe en el Administrador de dispositivos que aparecen las dos cámaras.
3. Conecte cada cámara directamente a puertos USB, preferiblemente en controladores
   distintos; evite hubs sin alimentación.
4. Ejecute la aplicación; la enumeración DirectShow se realiza al arrancar. Compruebe
   que aparecen las dos cámaras `USB Camera` con sufijos de hardware distintos y
   disponibles. Si no aparecen o alguna figura como `(unavailable)`, cierre las
   aplicaciones que usen las cámaras y pulse **Rescan cameras**.
5. Asigne una cámara a izquierda y la otra a derecha; la aplicación preselecciona las
   dos cámaras físicas si están disponibles.
6. Inicie con 1920 × 1080, 30 FPS y MJPEG. Verifique que cada visor muestra una imagen
   en movimiento y que las etiquetas `LEFT CAMERA` / `RIGHT CAMERA` corresponden. Si el
   registro avisa de que MJPEG no está activo (por ejemplo, `YUY2`), reduzca la
   resolución o use controladores USB distintos.
7. Para confirmar que son dispositivos distintos, tape la lente de una cámara: solo el
   visor correspondiente debe oscurecerse. El sufijo entre corchetes identifica la ruta
   de hardware de cada cámara; puede cambiar si la conecta a otro puerto USB.
8. Mueva un objeto delante del conjunto. La aplicación no garantiza sincronía
   electrónica: puede observarse un desfase de un fotograma entre vistas. Es esperado.
9. Capture un par y compruebe que ambas imágenes se actualizan y que el contador aumenta.
10. Desconecte una cámara durante la captura para verificar el manejo de errores: la
    aplicación registra el fallo y detiene las cámaras tras varios intentos fallidos.

## Comprobación del almacenamiento

Desde PowerShell, en la raíz del proyecto:

```powershell
Get-ChildItem .\data\captures\left, .\data\captures\right |
  Sort-Object DirectoryName, Name |
  Format-Table DirectoryName, Name, Length

Get-Content .\data\captures\metadata.csv
```

Compruebe que:

- existe `left/000001.png` y `right/000001.png` para el mismo identificador;
- los pares siguientes incrementan el identificador sin reutilizarlo;
- la fila del CSV apunta a ambos archivos y contiene resolución y marcas temporales;
- el contador de la interfaz coincide con la cantidad de pares en disco.

Para verificar las dimensiones reales con .NET:

```powershell
Add-Type -AssemblyName System.Drawing
$image = [System.Drawing.Image]::FromFile("$PWD\data\captures\left\000001.png")
"$($image.Width) x $($image.Height)"
$image.Dispose()
```

Para comprobar que las dos imágenes no son copias idénticas de un solo sensor:

```powershell
Get-FileHash .\data\captures\left\000001.png, .\data\captures\right\000001.png
```

Los hashes normalmente serán distintos. También puede abrir ambos PNG y comparar la
perspectiva.

Prueba de no sobrescritura:

1. Capture un par y anote el identificador.
2. Capture otro par.
3. Verifique que aparecen `000001` y `000002` y que `000001` conserva su contenido.
4. Si edita o reemplaza `metadata.csv` con un encabezado distinto, la aplicación
   deshabilitará el almacenamiento y mostrará el error en el registro; esto evita
   corromper el archivo. La previsualización y los ajustes de cámara siguen disponibles.

## Problemas comunes

### No se detecta ninguna cámara

- Pulse **Rescan cameras**; la aplicación enumera los dispositivos DirectShow y verifica
  cada entrada abriéndola y leyendo un fotograma.
- Verifique privacidad: Configuración → Privacidad y seguridad → Cámara.
- Cierre otras aplicaciones que usen las cámaras.
- Actualice o reinstale el driver de cámara.
- Si usa un hub, conecte las cámaras directamente.

### Las dos cámaras tienen el mismo nombre o solo aparece una

- Dos cámaras del mismo modelo se anuncian en Windows con el mismo nombre, por ejemplo
  `USB Camera`. La aplicación **no las agrupa por nombre**: las enumera por separado y
  las identifica con su índice DirectShow y un sufijo único de su ruta de hardware, por
  ejemplo `1: USB Camera [315A9F63]` y `2: USB Camera [2132A56C]`.
- Una cámara ocupada por otra aplicación (la app Cámara de Windows, OBS, Teams, etc.)
  sigue apareciendo en la lista, pero marcada como `(unavailable)` y deshabilitada.
  Cierre esa aplicación y pulse **Rescan cameras**; no hace falta reconectar la cámara.
- Ignore las entradas de cámaras virtuales (`EShare Virtual Camera`,
  `OBS Virtual Camera`) salvo que se quieran usar deliberadamente.
- El selector deshabilita el dispositivo ya asignado a la otra posición y los
  dispositivos no disponibles. Si solo hay una cámara disponible, no se puede iniciar
  la captura estéreo.
- La aplicación abre exactamente el dispositivo y el backend seleccionados
  (`DSHOW` + índice DirectShow); no mezcla índices de DirectShow con los de Media
  Foundation, que tienen otro orden.

### Solo se obtiene una resolución o FPS inferior a la solicitada

- La aplicación no fuerza capacidades no verificadas: muestra la resolución y los FPS
  que el backend aceptó. Si el modo 1920 × 1080 a 30 FPS no está disponible, elija
  1280 × 720 o menos.
- En DirectShow, el orden de negociación es FourCC, resolución, FPS y una reafirmación de
  FourCC/resolución. Algunos drivers ignoran parte de la petición.
- Compare el formato activo mostrado en la interfaz. Si aparece `YUY2` en lugar de
  `MJPG`, el ancho de banda necesario es mucho mayor.

### Ancho de banda USB insuficiente

Dos cámaras a 1920 × 1080 y 30 FPS en formato YUYV pueden superar un bus USB 2.0.

- Active **Request MJPEG**. MJPEG reduce el ancho de banda a costa de decodificación.
- Conecte cada cámara a un controlador USB distinto; dos puertos del mismo hub interno
  comparten ancho de banda.
- Use puertos USB 3.x y cables adecuados.
- Reduzca resolución y/o FPS.
- Evite hubs pasivos.
- El log muestra el backend y el FourCC efectivos; úselos para diagnosticar.

### El inicio de cámaras o el escaneo congela la interfaz unos segundos

Es el comportamiento esperado del diseño monohilo de esta etapa. El escaneo DirectShow
abre cada dispositivo y lee un fotograma para comprobar que está disponible; suele
tardar uno o dos segundos, pero se ejecuta en el hilo de la interfaz. Abrir y negociar
el modo de dos cámaras a 1080p puede tardar más. La interfaz se reanuda al terminar. Si
esto resulta problemático con el hardware final, el siguiente paso es mover adquisición
y escaneo a un hilo dedicado.

### La previsualización se congela, tarda o la interfaz va lenta

- La captura es monohilo. Abrir cámaras y `grab()` pueden bloquear, especialmente a
  1080p. Es una limitación conocida de esta etapa.
- Reduzca resolución/FPS para aliviar el costo de conversión y transferencia.
- Si se necesita fluidez con dos cámaras a máxima resolución, el siguiente paso es un
  hilo de adquisición con una cola de un solo par.

### La ventana no se crea o falla GLAD/OpenGL

- Se requiere un contexto OpenGL 3.3 Core. Actualice los drivers de la GPU.
- Los escritorios remotos, máquinas virtuales y sesiones sin aceleración gráfica pueden
  no ofrecer OpenGL 3.3. Ejecute la aplicación en una sesión local.
- El registro de la consola y el log de actividad indican el error de GLFW/GLAD.

### La imagen se ve negra, verde, invertida o con colores incorrectos

- La conversión es explícita `BGR → RGBA` antes de subir la textura; no se interpreta
  BGR como RGB.
- La orientación usa las UV por defecto de Dear ImGui. Si se modifica el código de
  `Texture2D` y se usan texturas con filas invertidas, habrá que ajustar `uv0`/`uv1`.
- La alineación se fija con `glPixelStorei(GL_UNPACK_ALIGNMENT, 1)` y se evita el stride
  no continuo.
- La textura se reutiliza; si cambia el tamaño, se recrea el almacenamiento en el mismo
  identificador OpenGL.
- Si la carga de textura falla, la aplicación registra el error y detiene las cámaras
  para no dejar una previsualización inconsistente.

### La barra espaciadora no captura

- Solo funciona con las cámaras iniciadas, un par completo disponible y almacenamiento
  inicializado.
- Debe estar cerrado cualquier popup/desplegable y la ventana debe tener el foco.
- Use **Capture pair** para confirmar que la captura manual funciona.

### El almacenamiento falla

- Compruebe permisos de escritura y espacio libre.
- Recuerde que `data/captures` es relativo al directorio de trabajo; ejecute desde la
  raíz del proyecto o use `--data-dir` con una ruta absoluta.
- Si `metadata.csv` existe con un encabezado inesperado, muévalo o renómbrelo.
- La aplicación elimina las imágenes parciales si no puede completar la fila de
  metadatos. Revise el registro para ver la causa.

### Error de compilación o dependencias con vcpkg

- Asegúrese de que `VCPKG_ROOT` está definido y de que se pasa
  `-DCMAKE_TOOLCHAIN_FILE`.
- Borre `build/` y `vcpkg_installed/` y vuelva a configurar si cambió el manifiesto.
- La primera compilación de OpenCV es la más lenta. No interrumpa el proceso.
- Verifique que Visual Studio tiene el Windows SDK y la carga de trabajo C++.
- Si usa una versión antigua de vcpkg, actualícela: el manifiesto usa versiones actuales
  de OpenCV, GLFW, GLAD y Dear ImGui.

### No se encuentran DLL al ejecutar

- Use el toolchain de vcpkg y deje `VCPKG_APPLOCAL_DEPS` activado (valor predeterminado);
  las DLL se copian junto al ejecutable.
- Alternativamente, añada `vcpkg_installed\x64-windows\bin` al `PATH`.
- Si compiló con un generador distinto, compruebe que la carpeta de salida contiene las
  DLL de OpenCV/GLFW.

## Restricciones de alcance

En v0.3 se implementan captura, detección de patrón, calibración intrínseca individual,
validación intrínseca con perfiles fijos y preparación de datasets Quick. **No** se
implementan:

- solver de calibración extrínseca estéreo (`cv::stereoCalibrate()`);
- estimación de matriz esencial o fundamental;
- rectificación estéreo;
- correspondencia estéreo, disparidad o mapas de profundidad;
- triangulación, nubes de puntos o reconstrucción de mallas;
- control de hardware (enfoque, zoom, turntable, iluminación).

Quick Recalibration no debe presentarse como completada: solo deja el dataset reducido y
la referencia a los dos perfiles intrínsecos listos para que v0.4 estime los extrínsecos
con `cv::CALIB_FIX_INTRINSIC` conservando dichos perfiles. Tampoco se ha validado aún el
flujo completo con hardware real ni se han medido líneas base o distancias de trabajo
reales en esta etapa.
