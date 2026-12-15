# Instalación y ejecución en macOS (Apple Silicon / Intel)

Probado en macOS 15 (Apple Silicon, arm64) con Apple clang 17 y CMake de Homebrew.
En Mac las cámaras se abren con **AVFoundation** (en Windows se usa DirectShow).

## 1. Requisitos

```bash
# Herramientas de línea de comandos de Apple (compilador clang, git, make)
xcode-select --install

# Homebrew: https://brew.sh
brew install cmake pkg-config
```

No hace falta instalar OpenCV, GLFW ni ImGui con Homebrew: **vcpkg** los descarga y
compila según `vcpkg.json`, igual que en Windows.

## 2. Instalar vcpkg (una sola vez)

```bash
mkdir -p ~/dev && cd ~/dev
git clone https://github.com/microsoft/vcpkg.git
./vcpkg/bootstrap-vcpkg.sh -disableMetrics

# Dejar VCPKG_ROOT definido para siempre (zsh es el shell por defecto en macOS)
echo 'export VCPKG_ROOT="$HOME/dev/vcpkg"' >> ~/.zshrc
source ~/.zshrc
```

## 3. Compilar

Desde la raíz del proyecto:

```bash
cd ~/Documents/323/CS8_Grafica_3d_scan

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"

cmake --build build -j
```

- La **primera** configuración compila OpenCV desde cero (en un Mac M-series tarda
  unos 10–25 min). Las siguientes veces vcpkg usa su caché binaria y tarda segundos.
- Si cambias `vcpkg.json` o `CMakeLists.txt`, basta con volver a ejecutar los dos
  comandos.
- Para usar Ninja (más rápido): `brew install ninja` y añade `-G Ninja` al primer
  comando.

## 4. Ejecutar

```bash
./build/StereoScanner            # desde la raíz, para que use data/captures
./build/StereoScanner --data-dir ~/capturas/escaneo1
```

### Permiso de cámara (importante)
La primera vez macOS pregunta si la **Terminal** (o iTerm / VS Code, la app desde la
que lanzas el programa) puede usar la cámara. Hay que aceptar. Si lo rechazaste:

**Ajustes del Sistema → Privacidad y seguridad → Cámara →** activar Terminal
(o la app que uses) y volver a abrir esa app.

Si no hay permiso, la app dice *"No AVFoundation cameras responded"*.

## 5. Pruebas automáticas (sin cámaras)

```bash
ctest --test-dir build --output-on-failure
# o directamente:
./build/CalibrationTests
```

## 6. Cámaras en Mac: diferencias con Windows

| Tema | Windows (DirectShow) | macOS (AVFoundation) |
|------|---------------------|----------------------|
| Nombre de la cámara | nombre real ("USB Camera") | genérico "Camera 0", "Camera 1"… |
| Identidad persistente | ruta de hardware única | índice (puede cambiar al reconectar) |
| MJPEG | se pide explícitamente | el sistema elige el formato; la opción viene desactivada |
| Índice 0 | primera cámara USB | normalmente la **cámara FaceTime** integrada del Mac |

Consejos:
- La cámara integrada del Mac aparece en la lista: **no la elijas** como izquierda o
  derecha; usa las dos USB.
- Usa el truco de tapar una cámara con el dedo para saber cuál es cuál.
- Si conectas/desconectas cámaras, pulsa **Rescan cameras** y revisa la asignación;
  los perfiles de calibración usan el índice como identidad en Mac, así que confirma
  que cada perfil corresponde a la cámara correcta.
- Dos cámaras 1080p por el mismo hub USB pueden no tener ancho de banda suficiente;
  usa 1280×720 o puertos separados (en Mac con USB-C, un adaptador por cámara).
- Los iPhone cercanos pueden aparecer como cámara (*Continuity Camera*); ignóralos o
  desactívalo en el iPhone.

## 7. Problemas frecuentes

| Síntoma | Causa / solución |
|---------|------------------|
| `Could not find a package configuration file provided by "OpenCV"` | Falta `-DCMAKE_TOOLCHAIN_FILE=...vcpkg.cmake` o `VCPKG_ROOT` no está definido. Borra `build/` y vuelve a configurar. |
| `Failed to create an OpenGL 3.3 window` | Versión antigua del código sin el hint `GLFW_OPENGL_FORWARD_COMPAT`; actualiza la rama. |
| La ventana abre pero no hay cámaras | Permiso de cámara (sección 4). |
| Una cámara "opened but did not deliver a frame" | Otra app la está usando (FaceTime, Zoom, Photo Booth, el navegador). Ciérrala. |
| Avisos de OpenGL "deprecated" al compilar | Normales en macOS: Apple marcó OpenGL como obsoleto, pero sigue funcionando (3.3/4.1). |
