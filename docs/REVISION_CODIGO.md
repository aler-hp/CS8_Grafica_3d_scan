# Revisión de calidad de código (rama `devsoph`)

Revisión completa del código en `main` (v0.3). Cada hallazgo indica **gravedad**,
**dónde está**, **qué pasa** y si **ya se corrigió en esta rama**.

Gravedad: 🔴 bloqueante · 🟠 importante · 🟡 mejora · ⚪ estilo

---

## A. Hallazgos corregidos en esta rama

| # | Grav. | Dónde | Problema | Corrección |
|---|:---:|------|----------|-----------|
| A1 | 🔴 | `src/Application.cpp` (`initialize`) | En macOS no se podía crear la ventana: macOS solo da contextos OpenGL 3.2+ *core* si se pide `GLFW_OPENGL_FORWARD_COMPAT`. La app moría con "Failed to create an OpenGL 3.3 window". | Hint añadido bajo `#ifdef __APPLE__`. |
| A2 | 🔴 | `vcpkg.json` | Las *features* `dshow` y `msmf` de OpenCV solo existen en Windows → vcpkg fallaba en Mac/Linux. | Marcadas con `"platform": "windows"`. |
| A3 | 🟠 | `CMakeLists.txt` | Los 5 `.cpp` de calibración/almacenamiento se compilaban **dos veces** (app y tests) y las opciones del compilador estaban copiadas. | Nueva librería estática `scanner_core` que enlazan la app y los tests; función `scanner_configure_target()` con las opciones comunes. |
| A4 | 🟠 | `CMakeLists.txt` | Con clang/gcc no había **ningún warning** activado (solo `/W4` en MSVC), así que en Mac/Linux los errores silenciosos pasaban desapercibidos. | `-Wall -Wextra -Wpedantic` para compiladores no-MSVC. Además `CMAKE_EXPORT_COMPILE_COMMANDS` para que VS Code/clangd entiendan el proyecto. |
| A5 | 🟠 | `CaptureStorage.cpp`, `CalibrationStorage.cpp`, `CameraProfiles.cpp` | **8 funciones copiadas y pegadas** en 2–3 archivos (`utcTimestamp`, `removeFileQuietly`, `writeBytes`, `numericStem`, `read/writeCameraIdentity`, `read/writeCaptureConfiguration`). Un arreglo en una copia no llegaba a las otras. | Unificadas en `include/StorageUtils.hpp` + `src/StorageUtils.cpp` (namespace `storage_utils`). −250 líneas aprox. |
| A6 | 🟡 | `Application.cpp`, `CapturePanel.cpp` | Textos fijos "DirectShow" en la UI y logs, falsos en Mac. El aviso de "no hay cámaras" no mencionaba el permiso de cámara de macOS (la causa nº 1 en Mac). | `StereoCapture::platformBackendName()` devuelve DirectShow / AVFoundation / V4L2; el aviso en Mac indica dónde dar el permiso. |
| A8 | 🟠 | `IntrinsicCalibration.cpp:483`, `CapturePanel.cpp:218` | Los coeficientes de distorsión se leían con `at<double>(0, i)`, que asume una matriz 1×N. OpenCV también admite vectores N×1 (por ejemplo, un YAML editado a mano): en ese caso se leía **fuera de rango**. Además había una comparación `int` contra `size_t`. | Indexado lineal `at<double>(i)`, válido para 1×N y N×1. |
| A9 | ⚪ | `StereoCapture.cpp` | `normalizeDeviceId`, `shortDeviceId` y `toUpperCopy` solo se usan con DirectShow, pero se compilaban en todas las plataformas (warnings de función sin usar). | Movidas dentro de `#ifdef _WIN32`. |
| A10 | ⚪ | `Application.cpp` | El bloque de "reset de la vista de calibración en vivo" estaba copiado en `startCapture()` y `stopCapture()`. | Extraído a `resetLiveCalibrationDisplay()`. |
| A7 | 🟡 | `StereoCapture.hpp`, `CapturePanel.hpp` | "Request MJPEG" venía activado en todas las plataformas; AVFoundation ignora el FOURCC y la app mostraba siempre un aviso falso "MJPEG was requested but…". El valor por defecto además estaba duplicado en dos clases. | Por defecto solo en Windows; `CapturePanel` toma el valor de `CameraRequest{}` (una sola fuente de verdad). |

---

**Verificación (macOS 15, arm64, Apple clang 17, OpenCV 4.14 vía vcpkg):** compila
**sin warnings** con `-Wall -Wextra -Wpedantic`, `ctest` pasa al 100 % y la app abre
su ventana OpenGL 3.3. **No se compiló en Windows** desde esta rama: hay que
comprobarlo en la PC con MSVC antes de unir los cambios a `dev`.

## B. Hallazgos pendientes (propuestas)

### B1 🟠 Captura bloqueante en el hilo de la interfaz
`Application::run()` llama a `updateCapture()` → `StereoCapture::grabPair()` en cada
frame de la UI. `grab()` **bloquea** hasta que la cámara entrega imagen, así que la UI
va al ritmo de la cámara más lenta; si una cámara se cuelga, se congela toda la
ventana. Abrir cámaras (`start`) y `Rescan` también bloquean varios segundos.
**Propuesta:** hilo de captura dedicado que publique el último par completo bajo un
`std::mutex` (o doble búfer); la UI solo copia el último par. La API de
`StereoCapture` puede quedarse igual.

### B2 🟠 Clases "Dios": `Application.cpp` (2660 líneas) y `CapturePanel.cpp` (2780)
`Application` mezcla ventana/OpenGL, captura, flujo de calibración, validación,
perfiles y metadatos. `CapturePanel` dibuja todas las pestañas. Es difícil de leer, de
explicar en la defensa y de extender (las etapas v0.4–v0.9 harán crecer aún más estos
archivos). **Propuesta de división:**
- `CalibrationController` (sesiones, muestras, calibrar, validar, perfiles) ← sale de `Application`.
- `CaptureTab`, `CalibrationTab`, `ProfilesTab`, `ResultsTab` ← salen de `CapturePanel`.
- Para lo nuevo: `StereoCalibration`, `StereoRectifier`, `DisparityEngine`,
  `PointCloud`, `PointCloudRenderer`, cada uno en su archivo, sin ImGui dentro.

### B3 🟠 Identidad de cámara en macOS/Linux basada en índice
En Windows se usa la ruta de hardware de DirectShow (única y estable). En otros SO el
`deviceId` es `"<backend>:<índice>"`; el índice puede cambiar al reconectar, y los
perfiles de calibración se asocian a esa identidad. Además el nombre es genérico
("Camera 0"). **Propuesta:** en macOS enumerar con `AVCaptureDevice` (Objective-C++)
para obtener `localizedName` y `uniqueID` reales.

### B4 🟡 `PanelContext` se reconstruye entero cada frame
`buildPanelContext()` copia vectores (esquinas, cobertura, compatibilidad de todos los
perfiles) 60 veces por segundo y recalcula `checkProfileCompatibility` para cada perfil.
Hoy es barato, pero crecerá con nubes de puntos. **Propuesta:** pasar referencias
`const&` o recalcular solo cuando cambie la selección/los perfiles.

### B5 🟡 Detección del tablero con el detector clásico
`findChessboardCorners` + `cornerSubPix(5x5)`. `cv::findChessboardCornersSB` es más
robusto a desenfoque/iluminación y más preciso, y ya devuelve subpíxel. Conviene
probar ambos y reportar el RMS en el informe.

### B6 🟡 Autofoco y autoexposición no se controlan
Si la cámara reenfoca, cambia `fx, fy` y la calibración deja de valer. **Propuesta:**
intentar `CAP_PROP_AUTOFOCUS = 0`, `CAP_PROP_FOCUS` fijo y
`CAP_PROP_AUTO_EXPOSURE` manual al abrir, registrando en el log si el driver lo acepta.

### B7 🟡 Sincronización temporal no medida
`grab()` L → `grab()` R reduce el desfase, pero no se mide. `metadata.csv` guarda
`left_timestamp_ms` / `right_timestamp_ms`; mostrar `|tL − tR|` en la UI ayudaría a
detectar pares desincronizados (importante si el objeto o la mano se mueven).

### B8 🟡 Pruebas: solo calibración intrínseca, en un único `main()`
`tests/calibration_tests.cpp` es un `main()` de 1200 líneas con `check()`. Si falla
algo al principio, los pasos siguientes dependen de estado previo. **Propuesta:**
separar en funciones `test_xxx()` independientes; añadir pruebas sintéticas de
`StorageUtils` y, más adelante, de estéreo (dos cámaras virtuales con R, T conocidos →
`stereoCalibrate` debe recuperar el baseline).

### B9 ⚪ Duplicados menores restantes
- `formatFps()` está igual en `StereoCapture.cpp` y `CapturePanel.cpp`.
- Arrays `char[...]` para entradas de texto ImGui: funcionan, pero `std::string` con
  `imgui_stdlib` (`ImGui::InputText(std::string*)`) evita límites fijos.

### B10 ⚪ Mensajes de UI solo en inglés
Para la demo frente al jurado puede ser útil traducirlos o al menos los principales.

---

## C. Lo que está bien hecho (para defender en la presentación)

- **Separación UI / lógica**: `CapturePanel` solo devuelve *intenciones*
  (`PanelActions`); nunca abre cámaras ni escribe archivos.
- **Pares atómicos**: un par solo se publica si `grab` y `retrieve` de **ambas**
  cámaras funcionan; nunca se guarda media pareja.
- **Escritura segura**: las imágenes se codifican antes de tocar disco; los YAML se
  escriben a un temporal y se reemplazan; si falla algo, se deshace (`removeFileQuietly`).
- **Detección asíncrona** del tablero con `std::async` + contador de *generación* para
  descartar resultados obsoletos.
- **Orden de esquinas normalizado** entre las dos cámaras (requisito para estéreo).
- **Métricas de calidad** de calibración: RMS por imagen, cobertura, diversidad de poses
  y validación independiente con intrínsecos fijos.
- **Pruebas sintéticas** que corren sin cámaras.
