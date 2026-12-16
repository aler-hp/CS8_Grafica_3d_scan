# Proceso de reconstrucción 3D del oso (macOS)

Registro del trabajo del 16/12/2026: desde conectar las cámaras hasta obtener el
modelo 3D completo del oso. Explica cada paso, los comandos usados, los
resultados obtenidos, lo que no funcionó y por qué se cambió de método.

Hubo dos sesiones de captura:

- **Primera sesión** (secciones 1–6): oso liso, girado a mano sobre una hoja.
  Resultado: `output/oso_hull/mesh.ply`, una malla por siluetas de unos
  103 × 76 × 117 mm.
- **Segunda sesión, `oso3`** (sección 7): oso con puntos de textura, sobre una base
  giratoria, con calibración nueva. Resultado: `output/oso3_hull/mesh.ply` (malla
  cerrada, 100 × 67 × 113 mm) y `output/oso3_hull/stereo_merged.ply` (nube estéreo
  completa unida, unos 39 000 puntos). Este es el **resultado final**.

---

## 1. Hardware y detección de cámaras

Se usaron dos cámaras USB 2.0 Sonix (VID `0x0c45`, PID `0x636b`) en un soporte
fijo. En el Mac también aparecen otras cámaras, así que primero hay que
identificarlas:

```bash
system_profiler SPCameraDataType SPUSBDataType | grep -iE -A6 "camera"
```

Se probó cada índice de AVFoundation con OpenCV (resolución real, FPS, brillo y
nitidez) y se guardó un fotograma de cada una para reconocerlas:

| Índice | Cámara | Resolución máx. | FPS (las dos a la vez) | Uso |
|---|---|---|---|---|
| 0 | USB Sonix | 1920×1080 | 28.9 | **derecha** |
| 1 | USB Sonix | 1920×1080 | 28.9 | **izquierda** |
| 2 | FaceTime del MacBook | 1920×1080 | — | no usar |
| 3 | iPhone (Continuity Camera) | imagen negra | — | no usar |

Cómo se supo cuál es la izquierda: el mismo objeto aparece más a la derecha en la
imagen de la cámara izquierda. En la cámara 1 el oso salía más a la derecha que en
la 0. La calibración lo confirmó después, porque `T` salió con X negativa.

### Dificultades
- **Las dos cámaras USB tienen el mismo número de serie** (`SN0001`). En macOS
  solo se distinguen por el índice, y el índice puede cambiar al reconectar. Hay
  que revisar la asignación cada vez que se conectan.
- **El iPhone aparece como cámara** por Continuity Camera. Hay que desactivarlo o
  alejar el teléfono.
- Se comprobó que las dos cámaras a 1080p en simultáneo mantienen unos 29 FPS:
  el ancho de banda USB alcanza.

---

## 2. Calibración estéreo

### 2.1 Captura de pares del tablero
```bash
./build/StereoScanner --data-dir data/captures
```
- Izquierda = Camera 1, derecha = Camera 0, a 1920×1080.
- Pestaña **Calibration**, modo *Full Calibration*, patrón de 9×6 esquinas
  interiores (10×7 cuadros).
- **Tamaño de cuadro medido con regla: 22.4 mm.** El SVG dice 25 mm, pero la
  impresora lo escaló. Si se usa el valor equivocado, la escala del modelo sale mal.
- Se capturaron 28 pares con el tablero a distintas distancias, inclinaciones y
  zonas de la imagen. La sesión es `data/captures/calibration/session_20261216-200731`.

### 2.2 Cálculo
```bash
cp output/stereo.yml output/stereo_old_windows.yml   # respaldo de la calibración de Windows
.venv/bin/python tools/stereo_calibrate.py \
  data/captures/calibration/session_20261216-200731 -o output/stereo.yml --max-error 1.0
```

### 2.3 Resultado

| Métrica | Valor | Criterio |
|---|---|---|
| RMS intrínseco izq / der | 0.625 / 0.616 px | < 1 px ✅ |
| RMS estéreo | 0.661 px | < 1 px ✅ |
| fx izq / der | 1404.2 / 1402.8 px | parecidos ✅ |
| T | [-68.2, 0.1, -1.4] mm | X negativa: orden izq/der correcto ✅ |
| Baseline | 68.2 mm | conviene medirlo con regla |
| Pares usados | 12 de 28 | se descartaron 16 con error > 1 px |

### Dificultades
- **El tablero detrás del oso no sirve para calibrar.** Si el objeto tapa una sola
  esquina, OpenCV descarta el par. Se calibra solo con el tablero, sin el objeto.
- **El papel tiene que estar rígido.** Una hoja curvada sube el error. Va pegada a
  un cartón.
- **Se descartaron muchos pares (16 de 28).** Probablemente el tablero se movió
  durante la captura. Con 12 pares la calibración es suficiente, pero para más
  precisión conviene repetir pares con el tablero quieto.
- **Después de calibrar no se pueden mover, girar ni reenfocar las cámaras.**
  Cualquier cambio invalida la calibración.
- La calibración anterior, hecha en Windows, tenía un baseline de 145.6 mm. Las
  cámaras se habían movido, así que había que calibrar de nuevo.

---

## 3. Captura del objeto

Se tomaron 12 pares del oso (ids 2–13; el id 1 es anterior a la calibración):

- Cámaras fijas.
- El oso, sobre una hoja blanca, se giró a mano una vuelta completa, unos 30° por toma.

```bash
./build/StereoScanner --data-dir data/captures
```

Las capturas quedan en `data/captures/left`, `data/captures/right` y
`data/captures/metadata.csv`.

### Dificultades
- **¿Ayuda el tablero de fondo al escanear?** No. El estéreo empareja bloques de
  imagen, y un patrón que se repite produce emparejamientos falsos. Además está
  detrás del objeto y no aporta nada a su forma. Si se quiere textura de fondo, es
  mejor algo aleatorio, como papel periódico. Al final el fondo se recorta de
  todas formas.
- **El oso se desplazó 10–15 mm sobre la hoja entre tomas,** y los ángulos no
  quedaron anotados. Esto complicó la alineación (sección 5).

---

## 4. Primer intento: estéreo denso (SGBM) + fusión genérica

### 4.1 Nubes de puntos por vista
```bash
.venv/bin/python tools/reconstruct.py data/captures output/stereo.yml \
  -o output/oso/clouds --ids 2 3 4 5 6 7 8 9 10 11 12 13 --zmin 250 --zmax 700
```
`reconstruct.py` rectifica cada par, calcula la disparidad con StereoSGBM y el
filtro WLS, y la reproyecta a 3D con la matriz `Q`.

**La rectificación quedó bien:** las líneas horizontales cruzan el oso a la misma
altura en las dos imágenes (`debug/*_rectified.jpg`). Eso confirma la calibración.

**La disparidad, no:** solo aparecían los **bordes** del oso (orejas, contorno,
hocico, base). La cara y la panza quedaban vacías.

Se probaron más parámetros: escala completa (`--scale 1.0`), bloques de 7 y 9,
`--uniqueness 5` y `--min-conf 0`. Ninguno arregló el hueco. El problema no son
los parámetros: **la superficie rosa lisa no tiene textura**, y sin textura no hay
nada que emparejar entre las dos imágenes.

### 4.2 Fusión con `fuse.py`
```bash
.venv/bin/python tools/fuse.py output/oso/clouds/*.ply -o output/oso --show
```
El resultado fue una nube y una malla deformes, con pedazos del oso en ángulos
distintos y restos del papel blanco.

**Por qué:** `fuse.py` alinea las vistas con FPFH + RANSAC + ICP genérico, de 6
grados de libertad. Con nubes que solo tienen bordes, no hay geometría suficiente
para encajarlas, y Poisson convierte el desorden en una masa.

### Dificultades
- **Trampa de zsh:** un bucle `for cfg in "..."; set -- $cfg` no separa las
  palabras en zsh como en bash. Los parámetros no llegaban al script, y dos
  pruebas "distintas" daban exactamente el mismo número de puntos. Conviene
  escribir los comandos completos.

---

## 5. Segundo intento: rellenar los huecos y fusión por plato giratorio

### 5.1 Una sola cara con relleno (`--fill`)
Se añadieron dos opciones a `tools/reconstruct.py`:

- `--fill`:
  1. separa el objeto por color (saturación HSV > `--fill-sat`, 60 por defecto);
  2. descarta las disparidades dentro del objeto que se alejan más de ±15 % de la
     mediana (había una mancha falsa "lejana" en la cara);
  3. rellena los huecos con una **convolución normalizada**, un promedio gaussiano
     de los vecinos válidos a varias escalas.
- `--object-only`: guarda solo los píxeles del objeto.

```bash
.venv/bin/python tools/reconstruct.py data/captures output/stereo.yml --ids 2 \
  -o output/oso_cara/clouds --zmin 250 --zmax 700 --scale 0.5 --block 9 \
  --uniqueness 5 --min-conf 0 --fill --roi 700 320 520 580
.venv/bin/python tools/fuse.py output/oso_cara/clouds/000002.ply -o output/oso_cara --show
```

De frente, el oso se reconoce bien. **Pero la superficie rellenada es
interpolada, no medida.** De perfil, el volumen es aproximado.

Intentos de relleno que fallaron en el camino:
- Conservar el relleno del filtro WLS no sirvió: WLS también deja vacías esas
  zonas.
- `cv2.inpaint` en float no rellenaba bien huecos grandes y dejaba el centro de
  la cara casi en cero.

### 5.2 `tools/fuse_turntable.py`
Como las cámaras y la mesa no se mueven, entre dos vistas el oso solo cambia por
**un giro alrededor de la vertical y un desplazamiento sobre la mesa** (3 grados
de libertad, no 6). El script:

1. obtiene el plano de la mesa con RANSAC sobre una nube de escena;
2. pasa cada vista a coordenadas de la mesa;
3. registra cada vista con un ICP 2D (giro, tx, ty) y búsqueda de giro.

Se probó primero con búsqueda libre de 360° y después con ángulos estimados
(`--angles`). **Falló:** la vista de la espalda salía a -54° en vez de ~180°, y los
dos sentidos de giro daban la misma fitness (0.61 contra 0.61).

**Conclusión clave:** una superficie inventada y lisa encaja igual de "bien" en
cualquier ángulo, así que **la geometría rellenada no sirve para alinear**. Además
Poisson se caía (`Failed to close loop`) con estas nubes.

---

## 6. Solución: reconstrucción por siluetas (visual hull)

El oso no tiene textura, pero **su color rosa saturado se separa perfectamente del
fondo blanco y gris**. La silueta es un dato fiable en las 12 fotos, mientras que
la profundidad estéreo no lo es.

### 6.1 Cómo funciona `tools/visual_hull.py`
1. **Siluetas:** en cada imagen izquierda rectificada:
   - umbral de saturación HSV;
   - apertura y cierre morfológicos;
   - se queda con el componente más grande;
   - rellena los huecos interiores (letras y marcas blancas de la cara).

   Se guardan en `debug/*_silueta.jpg` para revisarlas.
2. **Marco de la mesa:** el plano RANSAC de la nube estéreo de escena define
   "arriba". Aquí el estéreo sí sirve: la mesa de madera tiene textura.
3. **Pose inicial de cada vista:**
   - el giro viene de `--angles`, estimado mirando las fotos;
   - la posición, del centroide de la nube estéreo de esa vista.
4. **Ajuste de poses:** búsqueda por coordenadas sobre (giro, cx, cy) de cada
   vista, maximizando el **IoU medio** entre el modelo proyectado y las 12
   siluetas. Se prueban los dos sentidos de giro y se queda el mejor.
   - Primero a baja resolución: siluetas al 25 % y vóxeles de 3 mm.
   - Después una ronda fina: siluetas al 50 % y vóxeles de 2 mm.
5. **Tallado final:** vóxeles de 1.5 mm; se borra todo lo que cae fuera de alguna
   silueta.
6. **Malla:** marching cubes (scikit-image) y suavizado de Taubin. Cada vértice
   toma el color de la vista que lo ve más de frente.

### 6.2 Comandos
```bash
# nubes solo del objeto, para la posición inicial
.venv/bin/python tools/reconstruct.py data/captures output/stereo.yml \
  --ids 2 3 4 5 6 7 8 9 10 11 12 13 -o output/oso_full/clouds \
  --zmin 250 --zmax 700 --scale 0.5 --block 9 --uniqueness 5 --min-conf 0 \
  --fill --object-only

# nube de escena (con mesa), para el plano
.venv/bin/python tools/reconstruct.py data/captures output/stereo.yml \
  --ids 2 -o output/oso_full/scene --zmin 250 --zmax 900 --scale 0.5

# reconstrucción por siluetas
.venv/bin/python tools/visual_hull.py data/captures output/stereo.yml \
  --ids 2 3 4 5 6 7 8 9 10 11 12 13 \
  --angles 0 75 35 110 150 175 185 215 260 290 330 350 \
  --clouds output/oso_full/clouds --scene output/oso_full/scene/000002.ply \
  -o output/oso_hull --show
```

### 6.3 Resultado

| | Valor |
|---|---|
| IoU medio inicial → final | 0.742 → **0.892** |
| Sentido de giro | + (IoU 0.879 contra 0.820 del sentido contrario) |
| Giros ajustados | 0, 33, 63, 90, 118, 143, 209, 223, 258, 280, 318, 342° |
| Tamaño | ~103 × 76 × 117 mm |
| Malla | ~22 700 vértices, cerrada y con color |
| Tiempo | ~50 s |

Que los giros ajustados salgan **en orden y espaciados de forma regular**, aunque
la estimación inicial no lo estaba (la toma 3 se había estimado en 75°), indica
que la alineación es coherente.

### 6.4 Limitaciones
- **El visual hull no ve concavidades.** El hueco entre los brazos y la panza o
  entre las patas queda relleno, porque ninguna silueta lo "corta".
- **La parte superior** depende de que alguna cámara la vea desde arriba. Aquí
  las cámaras miraban casi de lado.
- **El color sale algo más oscuro** que el real, por la iluminación y la mezcla
  entre vistas.
- **La escala depende del tamaño de cuadro (22.4 mm) y del baseline.** Conviene
  comprobarla midiendo el oso con regla.

---

## 7. Segunda sesión (`oso3`): base giratoria, textura y nube unida

### 7.1 Qué cambió en la captura
Se aplicaron las mejoras de la sección 8:

- **Base giratoria** con giros de 30° (12 tomas: 0, 30 … 330°).
- **Puntos de textura** dibujados sobre el oso.
- **Fondo oscuro** con una pantalla detrás y luz sobre el objeto.

```bash
./build/StereoScanner --data-dir data/oso3
```

### 7.2 Hubo que calibrar de nuevo (las cámaras se habían movido)
El primer intento con estas capturas (`data/oso2`) dio **IoU 0.000**: el bloque de
vóxeles quedaba vacío.

Diagnóstico: se midió el error vertical tras rectificar, emparejando puntos SIFT
entre la imagen izquierda y la derecha. Con una calibración válida debería ser de
1–2 px; **daba unos 67 px**. Además, el desfase vertical entre las imágenes sin
rectificar había pasado de +36 px a −25 px. Una cámara se había movido respecto a
la otra al montar la base giratoria.

La calibración nueva se hizo con la app abierta sobre `data/oso2`, así que las
sesiones quedaron en `data/oso2/calibration/` y no en `data/captures/calibration/`.

```bash
.venv/bin/python tools/stereo_calibrate.py \
  data/oso2/calibration/session_20261216-213953 -o output/stereo_oso3.yml --max-error 1.0
```

| Métrica | Valor |
|---|---|
| Pares usados | 21 de 27 |
| RMS intrínseco izq / der | 0.643 / 0.517 px |
| RMS estéreo | **0.628 px** |
| Baseline | 67.3 mm, T = [-67.3, 1.1, 1.0] |
| Error vertical en `oso3` | 62 px → **2–4 px** |

Otros problemas de `oso2`: en las tomas 10 y 12 la mano salía en el encuadre, y
la silueta elegía la piel en lugar del oso. Por eso se repitió la captura como
`oso3`, sin manos.

### 7.3 Nubes de puntos por vista
Con la textura, el estéreo ya mide casi toda la superficie, no solo los bordes:

```bash
.venv/bin/python tools/reconstruct.py data/oso3 output/stereo_oso3.yml \
  --ids 1 2 3 4 5 6 7 8 9 10 11 12 -o output/oso3/clouds \
  --zmin 250 --zmax 900 --scale 0.5 --block 7 --uniqueness 5 --min-conf 0 \
  --object-only --fill-sat 100

.venv/bin/python tools/reconstruct.py data/oso3 output/stereo_oso3.yml \
  --ids 1 -o output/oso3/scene --zmin 250 --zmax 1200 --scale 0.5
```
Resultado: entre 12 000 y 16 000 puntos por vista.

### 7.4 Modelo completo: tres problemas y sus soluciones

**a) El plano de apoyo elegido era la pared.**
Al principio el IoU era de 0.61 y el modelo medía 281 mm de alto. RANSAC tomaba
como mesa el plano más grande, que era la pantalla del fondo (normal hacia la
cámara), así que "arriba" apuntaba a la cámara.

*Solución:* `find_support_plane()`, en `visual_hull.py` y `fuse_turntable.py`.
Extrae varios planos, se queda con los horizontales (|n_y| > 0.6 en coordenadas
de la cámara) y elige el que está justo debajo del objeto: la base giratoria.

**b) El reflejo del oso sobre la base negra brillante.**
La silueta incluía el reflejo rosa bajo las patas, y eso agregaba una "falda"
oscura al modelo. Por brillo se separan bien: el oso tiene V = 200–250 y el
reflejo V < 100.

*Solución:* opción `--val 140`. El IoU pasó de 0.83 a 0.955.

**c) Las siluetas no fijan la profundidad.**
Al unir las nubes estéreo con las poses del hull, solo el 20–35 % de los puntos
caía cerca de la superficie. En las 12 vistas el estéreo quedaba unos 28 mm más
lejos de la cámara que el hull, con muy poca dispersión: un error sistemático.
La investigación fue así:

1. **¿Está mal el estéreo?** Se probó con el tablero de calibración. Las esquinas
   trianguladas dan cuadros de 22.5–22.7 mm (reales: 22.4), error vertical de
   0.3 px, y la disparidad de SGBM coincide con la exacta a menos del 1 %.
   **El estéreo es correcto.**
2. **¿El piso de la caja recortaba el hull?** Se permitió que la caja bajara 25 mm
   del plano. Sin cambios.
3. **Corte horizontal visto desde arriba** (hull en gris, nubes por vista en
   color). Cada nube estéreo aparecía como una línea que cruzaba el *centro* del
   oso, y las vistas opuestas casi coincidían. Es imposible para un objeto de
   ~65 mm de fondo: las poses tenían que estar desplazadas.
   - De paso se descubrió que el filtro WLS con lambda = 8000 puede aplanar la
     profundidad de objetos de color uniforme. Se agregó `--wls-lambda` (0 = sin
     WLS) a `reconstruct.py`, pero aquí no era la causa principal.
4. **Ambigüedad de profundidad de las siluetas.** Se desplazó el eje de giro del
   hull alejándolo de la cámara y se midieron el IoU y la distancia estéreo–hull:

   | Eje desplazado | IoU siluetas | Distancia estéreo–hull |
   |---|---|---|
   | 0 mm | 0.967 | 9.7 mm |
   | +10 mm | 0.969 | 7.8 mm |
   | +20 mm | 0.969 | 5.7 mm |
   | +30 mm | 0.965 | **3.5 mm** |
   | +40 mm | 0.938 | 8.7 mm |

   El IoU casi no cambia entre 0 y +30 mm: **con siluetas solas, un objeto un poco
   más cerca y más chico proyecta casi igual.** Aquí se nota todavía más porque el
   oso gira casi sobre su propio centro (a ~7 mm del eje), y eso da muy poco
   paralaje. El estéreo, en cambio, fija la profundidad con claridad.

*Solución:* dos opciones nuevas en `visual_hull.py`:

- `--turntable`: modela la base giratoria. El centro del objeto gira alrededor de
  un eje fijo, así que en lugar de un centro libre por vista hay solo eje +
  desplazamiento compartidos (de 36 parámetros a 15). El IoU sube a 0.966.
- `--stereo-anchor`: busca en 2D el desplazamiento común de los centros que
  minimiza la distancia de las nubes estéreo a la superficie del hull, sin bajar
  el IoU más de 0.01. Usa un campo de distancia con signo del volumen de vóxeles.

Resultado del anclaje: centros desplazados 24.5 mm y distancia estéreo–hull de
9.7 → 4.5 mm, con el IoU intacto (0.962 → 0.964).

### 7.5 Comando final
```bash
.venv/bin/python tools/visual_hull.py data/oso3 output/stereo_oso3.yml \
  --ids 1 2 3 4 5 6 7 8 9 10 11 12 \
  --angles 0 30 60 90 120 150 180 210 240 270 300 330 \
  --clouds output/oso3/clouds --scene output/oso3/scene/000001.ply \
  --extent 110 110 180 --sat 100 --val 140 --turntable --stereo-anchor \
  -o output/oso3_hull --show
```
Tarda unos 3–4 minutos. Con `--show` se abren dos ventanas: la nube estéreo unida
y la malla.

### 7.6 Resultado

| | Primera sesión | **`oso3`** |
|---|---|---|
| IoU con las siluetas | 0.89 | **0.960** |
| Giros ajustados | irregulares (a mano) | 0, 34, 62, 90, 121, 153, 184, 214, 242, 274, 300, 333° |
| Tamaño | 103 × 76 × 117 mm | 100 × 67 × 113 mm |
| Puntos estéreo a < 5 mm del hull | — | 60–83 % por vista |
| Nube estéreo unida | — | **~39 000 puntos**, distancia mediana al hull 2.3 mm |

Archivos en `output/oso3_hull/`:

| Archivo | Qué es |
|---|---|
| `mesh.ply` | malla cerrada con color (visual hull) |
| `stereo_merged.ply` | **nube estéreo completa**: las 12 vistas unidas, medida real |
| `stereo_views/<id>.ply` | cada vista ya alineada en el marco del objeto |
| `hull_points.ply` | vértices de la malla como nube |
| `poses.json` | giro y centro de cada vista, y transformación cámara → mesa |
| `debug/*_silueta.jpg` | silueta usada en cada toma |

Para ver la nube unida:
```bash
.venv/bin/python -c "import open3d as o3d; o3d.visualization.draw_geometries([o3d.io.read_point_cloud('output/oso3_hull/stereo_merged.ply')])"
```

### 7.7 Limitaciones que quedan
- **La nube unida tiene huecos** donde ninguna vista midió bien: el cuello (entre
  la cabeza y los brazos) y algunas zonas de la cara. Abajo quedan algunos puntos
  oscuros del reflejo en la base.
- **La malla sigue siendo un visual hull,** sin concavidades. La nube estéreo sí
  las contiene, pero todavía no se usa para tallar la malla.
- **El ajuste de profundidad es un solo desplazamiento común.** Es suficiente
  aquí, pero no corrige errores por vista.

---

## 8. Cómo mejorar el resultado

En orden de impacto:

1. ✅ *(hecho en `oso3`)* **Darle textura al objeto** con puntos aleatorios.
   Conviene que sean más densos y más grandes, para que se vean bien a media
   resolución.
2. ✅ *(hecho en `oso3`)* **Base giratoria** con giros constantes.
3. **Centrar el objeto sobre el eje de la base.** Así cambia menos de posición
   entre tomas. (En `oso3` quedó a ~8 mm del eje, que está bien.)
4. **Tomar una segunda vuelta con las cámaras más altas** (~45° hacia abajo) para
   cubrir la parte de arriba. Hay que calibrar de nuevo después de mover las
   cámaras.
5. **Base mate en lugar de brillante,** para evitar el reflejo del objeto.
6. **No mover las cámaras después de calibrar.** Si se mueven, calibrar de nuevo
   y verificar el error vertical.
7. **Tallar la malla con la profundidad estéreo:** quitar del hull los vóxeles que
   quedan delante de la superficie medida. Eso recupera las concavidades.

---

## 9. Resumen de herramientas

| Script | Qué hace | Estado |
|---|---|---|
| `tools/stereo_calibrate.py` | intrínsecos, R/T y rectificación a partir de una sesión de la app | funciona |
| `tools/reconstruct.py` | rectificación → SGBM + WLS → nube `.ply`; opciones nuevas `--fill`, `--object-only`, `--fill-sat`, `--wls-lambda` | funciona; mucho mejor con textura |
| `tools/fuse.py` | aislar objeto, registro genérico de 6 grados de libertad, Poisson | falla con nubes pobres |
| `tools/fuse_turntable.py` | registro restringido a giro y desplazamiento sobre la mesa; elige el plano de apoyo horizontal | falló con el oso liso; con `oso3` el ICP se desvía en vistas de un solo lado |
| `tools/visual_hull.py` | siluetas + ajuste de poses; `--val` (reflejos), `--turntable` (eje fijo), `--stereo-anchor` (profundidad con estéreo); une las nubes estéreo | **dio el modelo y la nube final** |

Dependencias de Python (`tools/requirements.txt`): `opencv-contrib-python`,
`numpy`, `open3d`, `scipy`, `scikit-image`.

```bash
.venv/bin/pip install -r tools/requirements.txt
```

## 10. Archivos generados

| Ruta | Contenido |
|---|---|
| `output/stereo.yml` | calibración de la primera sesión (Mac, baseline 68.2 mm) |
| `output/stereo_sesion1.yml` | copia de la anterior |
| `output/stereo_oso3.yml` | **calibración de la segunda sesión** (baseline 67.3 mm) |
| `output/stereo_old_windows.yml` | calibración anterior (Windows, baseline 145.6 mm) |
| `output/oso/` | primer intento (SGBM + `fuse.py`) |
| `output/oso_cara/` | una sola cara con `--fill` |
| `output/oso_full/` | nubes por vista solo del objeto + intento de `fuse_turntable.py` |
| `output/oso_hull/mesh.ply` | modelo por siluetas de la primera sesión |
| `output/oso_hull/debug/` | siluetas de cada toma |
| `output/oso3/clouds/`, `output/oso3/scene/` | nubes estéreo por vista y escena de `oso3` |
| `output/oso3_hull/` | **resultado final**: `mesh.ply`, `stereo_merged.ply`, `stereo_views/`, `poses.json` |
