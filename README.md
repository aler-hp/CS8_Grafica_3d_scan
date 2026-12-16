# Stereo Scanner

Aplicación de escritorio en C++17 para la captura de pares de imágenes estereoscópicas
con dos cámaras USB en Windows y macOS. Utiliza OpenCV para la adquisición y el
almacenamiento, Dear ImGui para la interfaz y OpenGL 3.3 Core con GLFW y GLAD para la
previsualización. En Windows las cámaras se abren con DirectShow y en macOS con
AVFoundation.

## Requisitos

### Windows

- Windows 10/11 de 64 bits.
- Visual Studio 2022 o superior con la carga de trabajo **Desarrollo para el escritorio
  con C++** y un Windows SDK instalado.
- CMake 3.21 o superior.
- Git.
- vcpkg.
- Dos cámaras USB. El proyecto está preparado para las Xiaomi IMILAB CMSXJ22A, pero
  funciona con cámaras expuestas por DirectShow en Windows.
- Recomendado: conectar cada cámara a un controlador USB distinto y evitar hubs sin
  alimentación.

### macOS

Probado en macOS 15 (Apple Silicon, arm64) con Apple clang 17 y CMake de Homebrew.
Funciona en Apple Silicon e Intel.

- Herramientas de línea de comandos de Apple (compilador clang, git, make):
  `xcode-select --install`.
- Homebrew (<https://brew.sh>) y `cmake` y `pkg-config`: `brew install cmake pkg-config`.
- vcpkg.
- Dos cámaras USB.
- Recomendado: conectar cada cámara a un puerto USB-C/controlador distinto.

No hace falta instalar OpenCV, GLFW ni ImGui con Homebrew: **vcpkg** los descarga y
compila según `vcpkg.json`, igual que en Windows.

## Instalación de vcpkg

### Windows

```powershell
git clone https://github.com/microsoft/vcpkg.git C:\dev\vcpkg
C:\dev\vcpkg\bootstrap-vcpkg.bat
$env:VCPKG_ROOT = "C:\dev\vcpkg"
[Environment]::SetEnvironmentVariable("VCPKG_ROOT", $env:VCPKG_ROOT, "User")
```

Abra una terminal nueva después de definir `VCPKG_ROOT`.

No es necesario ejecutar `vcpkg integrate install`: el proyecto usa el modo manifiesto
(`vcpkg.json`) y el toolchain de CMake. vcpkg descarga y compila las dependencias la
primera vez. OpenCV se compila desde fuente y puede tardar entre 15 y 40 minutos según
el equipo.

### macOS

```bash
mkdir -p ~/dev && cd ~/dev
git clone https://github.com/microsoft/vcpkg.git
./vcpkg/bootstrap-vcpkg.sh -disableMetrics

# Dejar VCPKG_ROOT definido para siempre (zsh es el shell por defecto en macOS)
echo 'export VCPKG_ROOT="$HOME/dev/vcpkg"' >> ~/.zshrc
source ~/.zshrc
```

## Compilación

### Windows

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
  en Windows (`VCPKG_APPLOCAL_DEPS`). Si se desactiva esa opción, añada
  `vcpkg_installed\x64-windows\bin` al `PATH` o copie las DLL manualmente.
- Si cambia `vcpkg.json` o reutiliza un `build/` de una versión anterior, vuelva a
  configurar CMake para actualizar las dependencias.

### macOS

Desde la raíz del proyecto:

```bash
cd ~/Documents/323/CS8_Grafica_3d_scan

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"

cmake --build build -j
```

Notas:

- La **primera** configuración compila OpenCV desde cero (en un Mac M-series tarda
  unos 10–25 min). Las siguientes veces vcpkg usa su caché binaria y tarda segundos.
- Si cambia `vcpkg.json` o `CMakeLists.txt`, basta con volver a ejecutar los dos
  comandos.
- Para usar Ninja (más rápido): `brew install ninja` y añade `-G Ninja` al primer
  comando.

## Ejecución

### Windows

```powershell
cd C:\ruta\al\proyecto\3d-scan
.\build\Release\StereoScanner.exe
```

Con generadores de configuración única (por ejemplo Ninja), el ejecutable suele estar
en `.\build\StereoScanner.exe`.

El directorio de salida predeterminado es `data/captures`, relativo al directorio de
trabajo, y se crea automáticamente al iniciar. Por eso conviene lanzar el ejecutable
desde la raíz del proyecto. También se puede indicar otra ruta:

```powershell
.\build\Release\StereoScanner.exe --data-dir D:\capturas\escaneo
```

Al depurar desde Visual Studio, CMake configura el directorio de trabajo del depurador
a la raíz del proyecto.

### macOS

```bash
cd ~/Documents/323/CS8_Grafica_3d_scan
./build/StereoScanner            # desde la raíz, para que use data/captures
./build/StereoScanner --data-dir ~/capturas/escaneo1
```

#### Permiso de cámara (importante)

La primera vez macOS pregunta si la **Terminal** (o iTerm / VS Code, la app desde la que
lanzas el programa) puede usar la cámara. Hay que aceptar. Si lo rechazaste:

**Ajustes del Sistema → Privacidad y seguridad → Cámara →** activar Terminal (o la app
que uses) y volver a abrir esa app.

Si no hay permiso, la app dice *"No AVFoundation cameras responded"*.

### Pruebas automáticas (sin cámaras)

En Windows:

```powershell
ctest --test-dir build -C Release --output-on-failure
# o directamente:
.\build\Release\CalibrationTests.exe
```

En macOS:

```bash
ctest --test-dir build --output-on-failure
# o directamente:
./build/CalibrationTests
```

## Cámaras en macOS: diferencias con Windows

| Tema | Windows (DirectShow) | macOS (AVFoundation) |
| --- | --- | --- |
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

## Problemas frecuentes en macOS

| Síntoma | Causa / solución |
| --- | --- |
| `Could not find a package configuration file provided by "OpenCV"` | Falta `-DCMAKE_TOOLCHAIN_FILE=...vcpkg.cmake` o `VCPKG_ROOT` no está definido. Borra `build/` y vuelve a configurar. |
| `Failed to create an OpenGL 3.3 window` | Versión antigua del código sin el hint `GLFW_OPENGL_FORWARD_COMPAT`; actualiza a una versión que lo incluya. |
| La ventana abre pero no hay cámaras | Permiso de cámara (ver **Permiso de cámara**). |
| Una cámara "opened but did not deliver a frame" | Otra app la está usando (FaceTime, Zoom, Photo Booth, el navegador). Ciérrala. |
| Avisos de OpenGL "deprecated" al compilar | Normales en macOS: Apple marcó OpenGL como obsoleto, pero sigue funcionando (3.3/4.1). |
