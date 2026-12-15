# Stereo Scanner

Aplicación de escritorio en C++17 para la captura de pares de imágenes estereoscópicas
con dos cámaras USB en Windows. Utiliza OpenCV para la adquisición y el almacenamiento,
Dear ImGui para la interfaz y OpenGL 3.3 Core con GLFW y GLAD para la previsualización.

## Requisitos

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

## Instalación de vcpkg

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
  en Windows (`VCPKG_APPLOCAL_DEPS`). Si se desactiva esa opción, añada
  `vcpkg_installed\x64-windows\bin` al `PATH` o copie las DLL manualmente.
- Si cambia `vcpkg.json` o reutiliza un `build/` de una versión anterior, vuelva a
  configurar CMake para actualizar las dependencias.

## Ejecución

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
