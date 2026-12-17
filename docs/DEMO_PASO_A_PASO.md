# Demostración en vivo, paso a paso

Guía para explicar **todo lo que pasa después de tomar las fotos**. Hay dos formas
de hacerlo:

1. **Menú interactivo** (`tools/demo.py`): eliges cada paso desde la terminal y se
   abren las imágenes o las ventanas 3D. Es lo recomendado para presentar.
2. **Comando por comando**: los mismos pasos escritos a mano, por si te piden
   ver exactamente qué se ejecuta (sección 3).

La teoría de cada paso (por qué funciona) está en [`TEORIA.md`](TEORIA.md).

---

## 1. Antes de presentar (checklist)

```bash
cd CS8_Grafica_3d_scan
source .venv/bin/activate            # o usa .venv/bin/python directamente
python -c "import cv2, open3d; print('ok')"
ls output/oso3_hull                  # debe tener mesh.ply, stereo_merged.ply, poses.json
```

- [ ] La terminal con letra grande (⌘ +) para que el público lea.
- [ ] Probar una vez las opciones 7 y 8 (ventanas 3D) para que macOS no pida permisos en vivo.
- [ ] Tener abierto `TEORIA.md` por si preguntan algo concreto.

---

## 2. Menú interactivo

```bash
.venv/bin/python tools/demo.py
```

Por defecto usa la sesión `data/oso3`, la calibración `output/stereo_oso3.yml` y
el resultado `output/oso3_hull`. Para una sesión nueva:

```bash
.venv/bin/python tools/demo.py --session data/oso4 --stereo output/stereo.yml \
    --result output/oso4_hull --clouds output/oso4/clouds --scene output/oso4/scene
```

Lo que se genera en vivo se guarda en `output/demo/` y **no toca** los resultados
buenos.

### Controles

| Dónde | Tecla | Acción |
|---|---|---|
| Ventana de imagen | cualquier tecla | cerrar y volver al menú |
| Ventana 3D normal | ratón | arrastrar = girar · rueda = zoom · Shift+arrastrar = mover |
| Ventana 3D normal | `Q` o cerrar | volver al menú |
| Ventana 3D **progresiva** (opciones 7–10) | `ESPACIO` | siguiente paso (agrega la siguiente vista) |
| Ventana 3D | `+` / `-` | tamaño de los puntos |
| Terminal | `Ctrl+C` | cancelar la opción actual |

### Opciones y qué decir en cada una

#### Del par de fotos a la profundidad

| # | Opción | Qué se ve | Qué explicar |
|---|---|---|---|
| 1 | Ver fotos de un par | foto izquierda y derecha lado a lado | Son dos fotos simultáneas. El oso se ve **un poco desplazado** entre ambas: ese desplazamiento es la disparidad. |
| 2 | Rectificación | arriba: original; abajo: rectificado, con líneas verdes | Con la calibración "enderezamos" las fotos para que un punto quede en **la misma fila** en las dos. Así buscar su pareja es una búsqueda en 1D. |
| 3 | Disparidad en vivo | imagen izquierda + mapa de colores | SGBM encuentra la pareja de cada píxel. Rojo = cerca, azul = lejos, negro = sin pareja. Se calcula en ~0.05 s. |
| 4 | Nube de UNA vista | corre `reconstruct.py`, muestra disparidad y abre la nube 3D | Cada píxel con disparidad se vuelve un punto 3D con `Z = f·B/d`. **El color del punto es el color del píxel** de la foto izquierda: así la nube ya tiene textura. Es solo una "cara": una cáscara, no el objeto entero. |
| 5 | Nube SIN filtrar | la escena completa: base, mesa, fondo | Por qué filtramos por color y profundidad, y de dónde sale el plano de la mesa (RANSAC). |

#### De las vistas al objeto completo

| # | Opción | Qué se ve | Qué explicar |
|---|---|---|---|
| 6 | Siluetas de las 12 vistas | cuadrícula 3×4 con el contorno en verde | La silueta se saca por color (HSV). Cada silueta es un **cono** desde la cámara donde tiene que estar el objeto. |
| 7 | **Tallado del visual hull** | un bloque de vóxeles que se va tallando; `ESPACIO` agrega una vista | Empezamos con un bloque lleno (328 560 cubitos de 3 mm). Cada vista borra lo que cae fuera de su silueta. Con la vista 1 queda el 21 %, con las 12 solo el 4 %: ya es el oso. Las primeras vistas tallan mucho y las últimas poco (rendimientos decrecientes). |
| 8 | **Formación de la nube unida** (color real) | se agregan las 12 nubes una a una | Cada vista se gira a su lugar con su pose y las "caras" encajan. 12 vistas × ~11 000 puntos. |
| 9 | Formación de la nube (color por vista) | igual, pero cada vista de un color | Se ve **qué parte del oso aportó cada cámara** y dónde se superponen. |
| 10 | Antes / después de alinear | `ESPACIO` alterna entre las 12 nubes sin alinear (encimadas) y alineadas | Sin poses, las 12 vistas caen todas en el mismo lugar porque la cámara no se mueve. Con poses forman el objeto. |

#### Resultado final

| # | Opción | Qué se ve |
|---|---|---|
| 11 | Nube estéreo unida | `stereo_merged.ply`, ~46 000 puntos medidos |
| 12 | Malla 3D con color | `mesh.ply`, ~20 500 vértices, ~41 000 triángulos |
| 13 | Malla en alambre | los triángulos de la malla |
| 14 | Nube sobre malla | malla gris + nube en color; imprime la distancia mediana (≈1.9 mm) |

#### Ejecutar el pipeline por comandos

| # | Opción | Tiempo |
|---|---|---|
| 15 | A. Calibrar (`stereo_calibrate.py`) | segundos |
| 16 | B. Nubes de las 12 vistas + escena (`reconstruct.py`) | ~5 s |
| 17 | C. Visual hull completo (`visual_hull.py`) — **pregunta antes de sobrescribir** | 3–4 min |

Cada opción **imprime el comando en amarillo** antes de ejecutarlo, para que se vea
qué se corre.

### Guion sugerido (5 minutos)

1. **Opción 1 → 2 → 3**: "de dos fotos sacamos profundidad".
2. **Opción 4**: "esto es lo que ve una vista: una cara con color".
3. **Opción 6 → 7**: "con las siluetas tallamos la forma completa" (`ESPACIO` despacio).
4. **Opción 9**: "cada color es una vista; así se arma el objeto".
5. **Opción 12 → 14**: "resultado final y cuánto coinciden las dos fuentes".
6. Si sobra tiempo o lo piden: **opción 16**, para mostrar el comando real corriendo.

---

## 3. Comando por comando

Todos se ejecutan desde la raíz del repositorio. Las variables son solo para
abreviar:

```bash
PY=.venv/bin/python
SES=data/oso3                      # carpeta con left/, right/, metadata.csv
CAL=output/stereo_oso3.yml         # calibración estéreo
```

### Paso 0 — Captura (ya hecho en vivo)
```bash
./build/StereoScanner --data-dir data/oso3
```
Guarda `left/000001.png … 000012.png`, `right/…` y `metadata.csv`.

### Paso 1 — Calibración estéreo
```bash
$PY tools/stereo_calibrate.py data/oso2/calibration/session_20261216-213953 \
    -o output/stereo_oso3.yml --max-error 1.0
```
| Argumento | Significado |
|---|---|
| `session` | sesión de calibración (fotos del tablero, esquinas ya detectadas por la app) |
| `-o` | dónde guardar `K1 D1 K2 D2 R T E F R1 R2 P1 P2 Q` |
| `--max-error 1.0` | descarta los pares con error de reproyección > 1 px |

Qué mirar en la salida: **RMS estéreo < 1 px** (fue 0.63) y **T.x negativa**
(izquierda/derecha bien asignadas).

### Paso 2 — Nube de una sola vista ("una cara")
```bash
$PY tools/reconstruct.py $SES $CAL --ids 1 -o output/demo/clouds \
    --zmin 250 --zmax 900 --scale 0.5 --block 7 --uniqueness 5 \
    --min-conf 0 --object-only --fill-sat 100
```
Para verla:
```bash
$PY -c "import open3d as o3d; o3d.visualization.draw_geometries([o3d.io.read_point_cloud('output/demo/clouds/000001.ply')])"
open output/demo/clouds/debug/000001_disparity.jpg     # mapa de disparidad
open output/demo/clouds/debug/000001_rectified.jpg     # par rectificado con líneas
```

| Argumento | Significado |
|---|---|
| `--ids 1` | qué vistas procesar (sin `--ids`, todas) |
| `--zmin 250 --zmax 900` | solo puntos entre 25 y 90 cm de la cámara |
| `--scale 0.5` | trabaja a media resolución (4× más rápido, menos ruido) |
| `--block 7` | tamaño del bloque que compara SGBM (px) |
| `--uniqueness 5` | descarta píxeles cuya mejor pareja no gana por al menos 5 % |
| `--min-conf 0` | no descarta por la confianza del filtro WLS |
| `--object-only` | guarda solo los píxeles del objeto (color saturado) |
| `--fill-sat 100` | umbral de saturación HSV que define "objeto" |
| `--wls-lambda 0` | (opcional) desactiva el filtro WLS |

### Paso 3 — Nubes de las 12 vistas + nube de escena
```bash
$PY tools/reconstruct.py $SES $CAL --ids 1 2 3 4 5 6 7 8 9 10 11 12 \
    -o output/oso3/clouds --zmin 250 --zmax 900 --scale 0.5 --block 7 \
    --uniqueness 5 --min-conf 0 --object-only --fill-sat 100

$PY tools/reconstruct.py $SES $CAL --ids 1 -o output/oso3/scene \
    --zmin 250 --zmax 1200 --scale 0.5
```
La nube de **escena** (sin `--object-only`) incluye la mesa: se usa para encontrar
el plano de apoyo.

### Paso 4 — Visual hull, poses, anclaje, malla y nube unida
```bash
$PY tools/visual_hull.py $SES $CAL \
    --ids 1 2 3 4 5 6 7 8 9 10 11 12 \
    --angles 0 30 60 90 120 150 180 210 240 270 300 330 \
    --clouds output/oso3/clouds --scene output/oso3/scene/000001.ply \
    --extent 110 110 180 --sat 100 --val 140 \
    --turntable --stereo-anchor -o output/oso3_hull --show
```

| Argumento | Significado |
|---|---|
| `--angles` | giro **aproximado** de cada vista; luego se afina |
| `--clouds` | nubes por vista del paso 3 |
| `--scene` | nube con la mesa visible (plano de apoyo) |
| `--extent 110 110 180` | caja de vóxeles: semiancho x, semiancho y, alto (mm) |
| `--sat 100 --val 140` | umbrales HSV de la silueta (el brillo quita el reflejo) |
| `--turntable` | las poses siguen el modelo de base giratoria (eje fijo) |
| `--stereo-anchor` | fija la profundidad con las nubes estéreo |
| `--voxel 3 --final-voxel 1.5` | (por defecto) vóxel para afinar / para la malla final |
| `--show` | al terminar, abre la nube unida y la malla |

Qué imprime y qué significa:
```
Afinando poses (sentido de giro +)       ← prueba giro horario y antihorario
  IoU medio inicial: … ronda 1/2/3: …    ← el IoU sube en cada ronda
Sentido elegido: +
Modelo de base giratoria: eje (...) mm, objeto a 7 mm del eje
Anclaje de profundidad con las nubes estéreo
  sin anclaje: distancia estéreo-hull 9.7 mm
  con anclaje: ... distancia estéreo-hull 4.5 mm
IoU medio final: 0.96   tamaño [100 67 113] mm
Unión de nubes estéreo: 000001: 12149/16000 puntos a < 5 mm del hull ...
```

Archivos de salida en `output/oso3_hull/`:

| Archivo | Qué es |
|---|---|
| `mesh.ply` | malla con color |
| `stereo_merged.ply` | nube estéreo unida (medida real) |
| `stereo_views/0000NN.ply` | cada vista ya alineada |
| `hull_points.ply` | vértices de la malla como nube |
| `poses.json` | giro y centro de cada vista + transformación cámara→mesa |
| `debug/*_silueta.jpg` | silueta usada en cada vista |

### Paso 5 — Ver los resultados
```bash
# nube unida
$PY -c "import open3d as o3d; o3d.visualization.draw_geometries([o3d.io.read_point_cloud('output/oso3_hull/stereo_merged.ply')])"
# malla
$PY -c "import open3d as o3d; m=o3d.io.read_triangle_mesh('output/oso3_hull/mesh.ply'); m.compute_vertex_normals(); o3d.visualization.draw_geometries([m])"
```
También se pueden abrir en **MeshLab** o **Blender** (Archivo → Importar → PLY).

---

## 4. Si algo falla en vivo

| Síntoma | Causa probable | Qué hacer |
|---|---|---|
| IoU = 0.000, malla vacía | una silueta mala (mano en el encuadre) o la calibración ya no sirve | revisar `debug/*_silueta.jpg`; medir el error vertical tras rectificar |
| La nube sale plana o solo con bordes | objeto sin textura | dibujarle puntos; probar `--wls-lambda 0` |
| El modelo mide el doble o la mitad | tamaño de cuadro del tablero mal | medir con regla (22.4 mm) |
| La imagen izquierda y derecha intercambiadas | índices de cámara cambiaron al reconectar | en la izquierda el objeto aparece **más a la derecha** |
| La ventana 3D no responde | se abrió detrás de la terminal | ⌘+Tab a "Python" |
| `No se encontró un plano horizontal` | la nube de escena no ve la mesa | repetir el paso 3 con `--zmax 1200` y sin `--object-only` |
