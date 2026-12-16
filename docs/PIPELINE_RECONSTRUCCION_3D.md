# Reconstrucción 3D con dos cámaras: el proceso desde cero

Este documento explica **cómo se pasa de dos cámaras USB a un modelo 3D completo**
de un objeto. Cubre la teoría de cada etapa, los algoritmos que se probaron, cuáles
funcionaron y cuáles no (y por qué), y los obstáculos que aparecieron.

El registro detallado de la sesión, con todos los comandos y números, está en
[`PROCESO_RECONSTRUCCION_OSO.md`](PROCESO_RECONSTRUCCION_OSO.md). Este documento
es la versión conceptual.

---

## 0. Resumen del pipeline final

```
 Cámaras USB  ──►  Calibración estéreo  ──►  Captura sobre base giratoria
                    (K, D, R, T, Q)            (12 pares, cada 30°)
                                                      │
              ┌───────────────────────────────────────┤
              ▼                                       ▼
   Estéreo denso por vista                 Silueta por vista
   rectificar → SGBM → 3D                  (color HSV)
              │                                       │
              ▼                                       ▼
   Plano de apoyo (RANSAC) ──► marco de la mesa ──► Visual hull + ajuste de poses
              │                                       │   (IoU, modelo de base giratoria)
              └──────── anclaje de profundidad ◄──────┘
                                   │
                                   ▼
             Malla (marching cubes) + nube estéreo unida
```

La idea central: **las siluetas dan la forma completa y el estéreo da la escala y
la profundidad.** Ninguna de las dos fuentes basta por sí sola.

---

## 1. Fundamentos: de un punto 3D a un píxel

### 1.1 Modelo de cámara estenopeica (pinhole)
Un punto 3D `X = (X, Y, Z)` en coordenadas de la cámara se proyecta al píxel `(u, v)`:

```
u = fx · X/Z + cx
v = fy · Y/Z + cy          K = | fx  0  cx |
                               |  0 fy  cy |
                               |  0  0   1 |
```

`K` es la **matriz intrínseca**: distancia focal en píxeles y centro óptico. Las
lentes reales también deforman la imagen (distorsión radial y tangencial), lo que
se modela con los coeficientes `D = (k1, k2, p1, p2, k3)`.

### 1.2 Dos cámaras: estéreo
Con dos cámaras separadas una distancia **B** (baseline), un mismo punto aparece en
posiciones distintas en cada imagen. Si las imágenes están *rectificadas*, es decir,
alineadas para que el punto quede en la misma fila, la diferencia horizontal es la
**disparidad** `d = x_izq − x_der`, y la profundidad sale de:

```
Z = f · B / d
```

Consecuencias prácticas:
- Más disparidad significa más cerca. Un error de 1 px en `d` produce un error en
  Z de `Z² / (f·B)`. A 350 mm, con f = 1400 px y B = 67 mm, son unos 1.3 mm por
  píxel.
- **Para medir `d` hay que encontrar el mismo punto en las dos imágenes.** Si la
  superficie no tiene textura (un color liso), no hay nada que emparejar. Este fue
  el obstáculo principal del proyecto.

---

## 2. Calibración

### 2.1 Intrínsecos: `cv2.calibrateCamera`
Se fotografía un **tablero de ajedrez** de medidas conocidas (9×6 esquinas
interiores, cuadros de 22.4 mm) en muchas posiciones. Como se conocen las
coordenadas 3D reales de las esquinas, se resuelve por mínimos cuadrados
(Levenberg–Marquardt) para obtener `K` y `D` de cada cámara, minimizando el
**error de reproyección**: la distancia en píxeles entre la esquina detectada y la
proyectada.

### 2.2 Extrínsecos: `cv2.stereoCalibrate`
Con las mismas fotos, tomadas a la vez por ambas cámaras, se obtiene la rotación
**R** y la traslación **T** entre las cámaras. `|T|` es el baseline.

### 2.3 Rectificación: `cv2.stereoRectify`
Calcula rotaciones `R1, R2` y nuevas proyecciones `P1, P2` que dejan las dos
imágenes coplanares y con las filas alineadas. También devuelve **Q**, la matriz
que convierte (u, v, disparidad) en (X, Y, Z).

### 2.4 Criterios de calidad que se usaron

| Métrica | Bueno | Obtenido (`oso3`) |
|---|---|---|
| RMS de reproyección estéreo | < 1 px | 0.63 px |
| fx izquierda ≈ fx derecha | similares | 1457 / 1466 |
| Signo de T.x | negativo si izq/der están bien asignadas | −67.3 mm |
| **Error vertical tras rectificar** | 1–2 px | 2–4 px (SIFT), 0.3 px (esquinas del tablero) |

El **error vertical tras rectificar** resultó ser la prueba más útil. Se mide
emparejando puntos (SIFT) entre la imagen izquierda y la derecha ya rectificadas y
mirando cuánto difieren en `y`. Así se detectó que las cámaras se habían movido
(67 px de error).

### 2.5 Obstáculos de la calibración
- **Tamaño de cuadro real distinto del archivo.** El SVG dice 25 mm, pero impreso
  mide 22.4 mm. Si se usa el valor equivocado, todo el modelo sale con la escala
  mal. Siempre hay que medir con regla.
- **El objeto delante del tablero.** OpenCV necesita ver *todas* las esquinas en
  *ambas* cámaras. Se calibra solo con el tablero.
- **Papel curvado.** Va pegado a un cartón rígido.
- **Las cámaras se movieron entre sesiones** (al montar la base giratoria). Toda
  la calibración queda inválida. Detectado por el error vertical, se corrigió
  calibrando de nuevo.
- **Cámaras idénticas en macOS.** Las dos USB tienen el mismo número de serie, así
  que solo se distinguen por el índice de AVFoundation, que puede cambiar al
  reconectar. Para saber cuál es la izquierda: el objeto aparece más a la derecha
  en la imagen de la cámara izquierda.

---

## 3. Estéreo denso: una nube de puntos por vista

### 3.1 Algoritmo: Semi-Global Block Matching (SGBM)
`cv2.StereoSGBM` busca, para cada píxel de la imagen izquierda, la disparidad que
minimiza un costo:

```
E(d) = Σ costo_de_emparejamiento(p, d_p)
     + Σ P1 · [|d_p − d_q| = 1]        (penaliza cambios pequeños)
     + Σ P2 · [|d_p − d_q| > 1]        (penaliza saltos)
```

El costo compara bloques de `block × block` píxeles. Los términos `P1` y `P2`
imponen **suavidad**: se optimiza a lo largo de varias direcciones (de ahí
"semi-global").

Se probaron estos parámetros:
- `--scale`: 0.5 o 1.0. La mitad de resolución es 4× más rápida.
- `--block`: 5, 7, 9 u 11.
- `--uniqueness`: 5 o 10. Descarta disparidades ambiguas.
- `numDisparities`: se calcula solo a partir de la distancia mínima esperada.

### 3.2 Filtro WLS (Weighted Least Squares)
`cv2.ximgproc.createDisparityWLSFilter` suaviza la disparidad respetando los bordes
de la imagen de color y combina el emparejamiento izquierda→derecha con el
derecha→izquierda para dar un mapa de confianza.

**Obstáculo descubierto:** con `lambda = 8000` y un objeto de color uniforme, el
filtro **aplana** la profundidad (no hay bordes que lo frenen). Se agregó
`--wls-lambda` (0 = sin filtro).

### 3.3 Reproyección a 3D
`cv2.reprojectImageTo3D(disp, Q)` convierte cada píxel válido en (X, Y, Z). Se
recorta por profundidad (`--zmin/--zmax`) y se guarda un `.ply` con color.

### 3.4 Obstáculo principal: el objeto sin textura
Con el oso rosa liso, SGBM solo encontraba disparidad en los **bordes**: orejas,
contorno, hocico. La cara y la panza quedaban vacías. **Ningún parámetro lo
arregla**, porque no hay información que emparejar.

Lo que se intentó por software (opción `--fill`):
1. **Conservar el relleno del WLS:** WLS también deja esas zonas vacías.
2. **`cv2.inpaint` (Telea) sobre la disparidad:** en float no rellena bien huecos
   grandes y dejaba el centro en cero.
3. **Rechazo de valores atípicos + convolución normalizada:**
   - se separa el objeto por color (saturación HSV);
   - se descartan disparidades a más de ±15 % de la mediana;
   - se rellenan los huecos con `Σ G·d·w / Σ G·w` (promedio gaussiano de los
     vecinos válidos, a escalas σ = 5, 15 y 40 px).

   Funciona visualmente, pero **la superficie es interpolada, no medida.**

La solución real fue física: **dibujar puntos de textura sobre el oso.** Con eso,
SGBM ya mide casi toda la superficie (12 000–16 000 puntos por vista contra los
bordes de antes).

---

## 4. Unir las vistas: el problema del registro

Cada nube está en las coordenadas de la cámara en el momento de la foto. Para
unirlas hay que saber **cómo se movió el objeto entre tomas** (su pose).

### 4.1 Intento 1: registro genérico de 6 grados de libertad (`fuse.py`)
1. Se aísla el objeto: recorte por profundidad, eliminación del plano de la mesa
   (RANSAC), limpieza estadística y el cluster principal (DBSCAN).
2. **Registro global:** descriptores FPFH (histogramas de normales locales) +
   RANSAC para una alineación inicial.
3. **Refinamiento:** ICP (Iterative Closest Point), que alterna entre emparejar
   cada punto con el más cercano y resolver la transformación rígida óptima.
4. **Malla:** reconstrucción de Poisson (resuelve una ecuación de Poisson sobre un
   campo de normales para obtener una superficie implícita).

**Resultado: falló.** Con nubes que solo tienen bordes, FPFH no encuentra
correspondencias fiables, ICP converge a mínimos falsos y Poisson convierte el
desorden en una masa deforme.

### 4.2 Intento 2: registro restringido a la base giratoria (`fuse_turntable.py`)
Observación clave: **las cámaras y la mesa no se mueven.** Entre tomas el objeto
solo puede girar alrededor de la vertical y desplazarse sobre la mesa: **3 grados
de libertad** (giro, tx, ty) en lugar de 6.

1. **Marco de la mesa:** el plano de apoyo (RANSAC) define el eje z ("arriba").
2. **ICP 2D:** en cada iteración, vecinos más cercanos (KD-tree de SciPy) y
   alineación de Procrustes/Kabsch solo en el plano xy:
   ```
   H = Σ (a_i − ā)(b_i − b̄)ᵀ      Δθ = atan2(H₀₁ − H₁₀, H₀₀ + H₁₁)
   ```
3. **Búsqueda de giro:** 360° completos o ±30° alrededor de un ángulo estimado.
4. **Sentido de giro automático:** se prueban + y − y se queda el de mejor ajuste.

**Resultado con el oso liso: falló.** La superficie rellenada (interpolada) es
lisa y redondeada, y **encaja igual de "bien" en cualquier ángulo**. Los dos
sentidos de giro daban exactamente la misma fitness (0.61). Conclusión importante:
**no se puede alinear con geometría inventada.**

Con el oso texturizado, el ICP encadenado se desvía en algunas vistas: la nube de
un solo lado de un objeto redondeado sigue siendo algo ambigua.

---

## 5. La solución: reconstrucción por siluetas (visual hull)

### 5.1 Idea
Aunque el oso no tenga textura, **su silueta es inequívoca**: rosa saturado sobre
fondo blanco o gris. Cada silueta define un **cono** desde la cámara. El objeto
tiene que estar dentro de la intersección de todos los conos. Esa intersección es
el *visual hull* (shape-from-silhouette, Laurentini 1994).

### 5.2 Algoritmo (`visual_hull.py`)
1. **Silueta por imagen:**
   - umbral HSV de saturación (y de brillo, ver 5.4);
   - apertura y cierre morfológicos;
   - componente conexo más grande;
   - relleno de huecos interiores (letras blancas, marcas).
2. **Rejilla de vóxeles** en el marco del objeto (por ejemplo 220 × 220 × 180 mm,
   con celdas de 1.5–3 mm).
3. **Tallado (voxel carving):** cada vóxel se lleva a coordenadas de la mesa con la
   pose de la vista, luego a la cámara, y se proyecta con `P1`. Si cae fuera de la
   silueta en *alguna* vista, se elimina:
   ```
   X_mesa = Rz(giro)·X_obj + [cx, cy, 0]
   X_cam  = Rᵀ (X_mesa − t)
   (u, v) = proyección con P1
   ```
4. **Ajuste de poses** (las poses no se conocen con exactitud). Se maximiza el
   **IoU medio** entre la proyección del modelo tallado y cada silueta:
   ```
   IoU = |proyección ∩ silueta| / |proyección ∪ silueta|
   ```
   - Optimización por coordenadas: se mueve un parámetro por vez mientras mejore.
   - Grueso a fino: pasos de 8° → 4° → 2° y de 6 → 3 → 1.5 mm; siluetas al 25 % y
     luego al 50 %.
   - Se prueban los dos sentidos de giro.
5. **Malla:** marching cubes (scikit-image) sobre el volumen suavizado y luego
   suavizado de Taubin (que no encoge la malla como el laplaciano).
6. **Color:** cada vértice toma el color de la vista cuya cámara lo ve más de
   frente (máximo producto punto entre la normal y la dirección de vista).

### 5.3 Modelo de base giratoria (`--turntable`)
Con una base giratoria, el centro del objeto no es libre en cada vista: gira
alrededor de un eje fijo `a` con un desplazamiento `o`:

```
X_mesa = a + Rz(giro)·(o + X_obj)   ⇒   centro_k = a + Rz(giro_k)·o
```

Los parámetros bajan de 3 por vista (36 en total) a 4 + 11 giros = 15. El
modelo inicial se obtiene ajustando `a` y `o` por mínimos cuadrados a las poses
libres.

### 5.4 Obstáculos del visual hull
- **Ángulos desconocidos (primera sesión).** El oso se giró a mano sin anotar los
  ángulos. Se estimaron mirando las fotos y el optimizador los corrigió. Al final
  quedaron en orden y espaciados de forma regular.
- **La mano en el encuadre** (sesión `oso2`). La piel también tiene color, así que
  el "componente más grande" era la mano. Una sola silueta mala vacía todo el
  modelo (IoU = 0), porque la intersección es implacable.
- **El plano de apoyo era la pared.** RANSAC devuelve el plano con más puntos, que
  era la pantalla del fondo. Solución (`find_support_plane`): extraer varios planos,
  quedarse con los horizontales (|n_y| > 0.6 en la cámara, donde "abajo" es +y) y
  elegir el que está justo debajo del objeto.
- **Reflejo en la base brillante.** El reflejo rosa del oso entraba en la
  silueta. El oso tiene un brillo V de 200–250 y el reflejo menos de 100. Con
  `--val 140` el IoU pasó de 0.83 a 0.955.
- **Concavidades.** El visual hull no puede representarlas: el hueco entre los
  brazos y la panza queda relleno. Es una limitación teórica del método.

---

## 6. Combinar siluetas y estéreo: el anclaje de profundidad

### 6.1 El síntoma
Al proyectar las nubes estéreo (ya con textura) sobre el hull, el estéreo quedaba
**~28 mm más lejos** de la cámara en las 12 vistas, con muy poca dispersión: un
error sistemático, no ruido.

### 6.2 La investigación (cómo se descartaron hipótesis)
1. **¿Falla el estéreo?** Se validó con el tablero: las esquinas trianguladas dan
   cuadros de 22.5–22.7 mm (reales: 22.4) y la disparidad de SGBM coincide con la
   exacta a menos del 1 %. *Descartado.*
2. **¿El piso de la rejilla recorta el hull?** Se permitió bajar 25 mm del plano.
   Nada cambió. *Descartado.*
3. **Corte horizontal visto desde arriba.** Cada nube aparecía como una línea que
   cruzaba el *centro* del hull, y las vistas opuestas coincidían. Es físicamente
   imposible: las poses del hull estaban desplazadas.
4. **Prueba de sensibilidad.** Se desplazó el eje del hull alejándolo de la cámara:

   | Desplazamiento | IoU siluetas | Distancia estéreo–hull |
   |---|---|---|
   | 0 mm | 0.967 | 9.7 mm |
   | +20 mm | 0.969 | 5.7 mm |
   | +30 mm | 0.965 | 3.5 mm |
   | +40 mm | 0.938 | 8.7 mm |

### 6.3 La causa: ambigüedad de escala de las siluetas
Una silueta es un **cono de rayos**. Un objeto un poco más chico y más cerca de la
cámara proyecta casi la misma silueta. Con una base giratoria, la información de
profundidad viene del **paralaje** al girar, y el oso giraba casi sobre su propio
centro (a ~7 mm del eje): casi no había paralaje. El IoU es prácticamente plano en
un rango de unos 30 mm.

### 6.4 La solución (`--stereo-anchor`)
El estéreo sí mide la profundidad con precisión. Se busca un desplazamiento común
`d` de todos los centros que minimice la distancia mediana de las nubes estéreo a
la superficie del hull, con la condición de que el IoU no baje más de 0.01:

```
d* = argmin_d  mediana |SDF_hull(X_estéreo)|    sujeto a  IoU(d) ≥ IoU₀ − 0.01
```

La distancia con signo (SDF) se calcula con dos transformadas de distancia
euclidiana (`scipy.ndimage.distance_transform_edt`) sobre la rejilla de vóxeles,
lo que hace muy rápida cada evaluación. La búsqueda es en rejilla 2D de grueso a
fino: pasos de 10 → 4 → 1.5 mm.

Resultado: la distancia estéreo–hull bajó de 9.7 a 4.5 mm con el IoU intacto, y
el porcentaje de puntos estéreo a menos de 5 mm de la superficie subió del 20–35 %
al 60–83 %.

### 6.5 Nube estéreo unida
Con las poses ya ancladas, cada nube se lleva al marco del objeto
(`X_obj = Rz(giro)ᵀ (R·X_cam + t − c)`). Se conservan los puntos a menos de 5 mm
del hull (lo demás es ruido o fondo), se unen, se submuestrean a 1 mm y se limpian
los valores atípicos. Resultado: **~39 000 puntos medidos** del oso completo.

---

## 7. Tabla de algoritmos probados

| Etapa | Algoritmo | Resultado | Por qué |
|---|---|---|---|
| Estéreo | SGBM + WLS | ✅ con textura / ❌ sin textura | sin textura no hay correspondencias |
| Estéreo | Variar escala, bloque, unicidad | ❌ no resolvía los huecos | el problema no eran los parámetros |
| Relleno | Relleno del WLS | ❌ | WLS también deja vacío |
| Relleno | `cv2.inpaint` (Telea) | ❌ | malo en huecos grandes en float |
| Relleno | Convolución normalizada + rechazo de atípicos | ⚠️ visualmente bien | superficie inventada |
| Registro | FPFH + RANSAC + ICP de 6 GdL | ❌ | nubes pobres |
| Registro | ICP 2D (base giratoria) | ❌ con relleno / ⚠️ con textura | geometría lisa ambigua |
| Malla | Poisson | ❌ se caía (`Failed to close loop`) | nubes desordenadas |
| Forma | **Visual hull + IoU** | ✅ | las siluetas son fiables |
| Poses | Modelo de base giratoria | ✅ IoU 0.966 | menos parámetros, más robusto |
| Profundidad | **Anclaje estéreo** | ✅ 9.7 → 4.5 mm | resuelve la ambigüedad de escala |
| Malla | Marching cubes + Taubin | ✅ | estable sobre vóxeles |

---

## 8. Lecciones

1. **La textura importa más que cualquier parámetro.** El estéreo no puede medir
   lo que no puede emparejar. Con puntos dibujados, pasa de ver solo bordes a ver
   la superficie.
2. **Restringir los grados de libertad con lo que se sabe del montaje** (cámaras
   fijas, base giratoria) vuelve robusto lo que el algoritmo genérico no logra.
3. **No alinear con datos inventados:** una superficie interpolada encaja en
   cualquier posición.
4. **Cada fuente tiene un punto ciego.** Las siluetas no fijan la profundidad; el
   estéreo no ve las zonas sin textura. Combinadas se cubren.
5. **Validar contra algo conocido.** El tablero (22.4 mm) permitió decidir cuál
   de las dos fuentes estaba bien.
6. **Visualizar el problema.** El corte horizontal visto desde arriba reveló en
   una imagen lo que los números solo insinuaban.
7. **Verificar la calibración antes de cada sesión,** con el error vertical tras
   rectificar. Mover un poco una cámara la invalida.

## 9. Trabajo futuro
- **Tallar la malla con la profundidad estéreo:** quitar del hull los vóxeles que
  quedan delante de la superficie medida, para recuperar concavidades.
- **Anclaje por vista** (no solo un desplazamiento común) y optimización conjunta
  de IoU + distancia estéreo.
- **Segunda vuelta desde arriba** para cubrir la parte superior.
- **Base mate** para evitar reflejos.
- Reconstrucción de superficie a partir de la nube unida (Poisson o *ball pivoting*)
  una vez que la nube sea densa y limpia.

## 10. Herramientas y dependencias

| Script | Función |
|---|---|
| `tools/stereo_calibrate.py` | calibración estéreo a partir de una sesión de StereoScanner |
| `tools/reconstruct.py` | rectificación + SGBM (+ WLS) → nube `.ply` por vista |
| `tools/fuse.py` | registro genérico + Poisson (primer intento) |
| `tools/fuse_turntable.py` | registro restringido a la base giratoria |
| `tools/visual_hull.py` | siluetas, poses, anclaje estéreo, malla y nube unida |

Python: `opencv-contrib-python`, `numpy`, `open3d`, `scipy`, `scikit-image`
(`tools/requirements.txt`).
