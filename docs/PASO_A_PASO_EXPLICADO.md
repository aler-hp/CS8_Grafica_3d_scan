# De las fotos al modelo 3D: paso a paso, explicado fácil

Esta guía cuenta **qué pasa con las fotos después de tomarlas**, en el orden en que
ocurre. En cada paso se indica:

- **Entra / sale:** qué recibe el paso y qué produce.
- **Algoritmo:** el nombre técnico, por si te lo preguntan.
- **En palabras simples:** cómo funciona, con una comparación de la vida diaria.
- **Para verlo:** la opción del menú (`.venv/bin/python tools/demo.py`).

Si quieres la teoría completa con fórmulas, está en [`TEORIA.md`](TEORIA.md). Los
comandos exactos están en [`DEMO_PASO_A_PASO.md`](DEMO_PASO_A_PASO.md).

---

## El mapa completo

```
 12 pares de fotos (izquierda + derecha)
        │
        ├──────────────── RAMA ESTÉREO ────────────────┐   ├──── RAMA SILUETAS ────┐
        │                                              │   │                       │
  Paso 1  Enderezar las fotos (rectificación)          │   Paso 5  Recortar la silueta
  Paso 2  Buscar parejas de píxeles (SGBM)             │   Paso 6  Tallar un bloque (visual hull)
  Paso 3  Convertir parejas en distancia (triangular)  │   Paso 7  Ajustar el ángulo de cada foto
  Paso 4  Nube de puntos de UNA cara, con color        │           (IoU)
        │                                              │                       │
        └──────────────────────┬───────────────────────┘───────────────────────┘
                               │
                    Paso 8  Corregir la distancia (anclaje estéreo)
                    Paso 9  Unir las 12 caras → nube completa
                    Paso 10 Bloque tallado → malla de triángulos
                    Paso 11 Pintar la malla con las fotos
```

Antes de todo, la **calibración** (Paso 0) mide las cámaras una sola vez.

---

## Paso 0 — Calibración: medir las cámaras

| | |
|---|---|
| **Entra** | fotos del tablero de ajedrez |
| **Sale** | `stereo.yml`: cómo es cada cámara y dónde está una respecto de la otra |
| **Algoritmo** | método de Zhang + optimización Levenberg–Marquardt (`cv2.stereoCalibrate`) |

**En palabras simples:** antes de medir con una regla hay que saber cuánto mide cada
marca. Aquí la "regla" son las cámaras. Les mostramos un tablero cuyas medidas
conocemos (cuadros de 22.4 mm), y el algoritmo deduce:
- cuánto "aumenta" cada cámara (la distancia focal),
- cuánto curva la imagen la lente (distorsión),
- a qué distancia y con qué ángulo está una cámara de la otra (67.3 mm).

Prueba un ajuste, ve cuánto se equivoca al predecir dónde están las esquinas, y
corrige hasta que el error es mínimo. Nosotros llegamos a **0.63 píxeles** de error
promedio.

---

## Paso 1 — Enderezar las fotos (rectificación)

| | |
|---|---|
| **Entra** | par de fotos original + calibración |
| **Sale** | par de fotos "alineadas" |
| **Algoritmo** | rectificación epipolar (`cv2.stereoRectify` + `cv2.remap`) |
| **Para verlo** | opción **2** |

**En palabras simples:** las dos cámaras nunca están perfectamente paralelas. El
algoritmo "gira" virtualmente las fotos para que **un mismo punto del oso quede a la
misma altura (misma fila) en las dos fotos**.

**¿Para qué?** Para que, al buscar dónde está en la foto derecha un punto de la
izquierda, solo haya que mirar **en esa fila**, de izquierda a derecha, y no en toda
la imagen. Es como buscar a alguien en un estadio sabiendo ya su número de fila.

---

## Paso 2 — Buscar parejas de píxeles (disparidad)

| | |
|---|---|
| **Entra** | par rectificado |
| **Sale** | **mapa de disparidad**: cuánto se movió cada píxel entre las dos fotos |
| **Algoritmo** | **SGBM** (Semi-Global Block Matching) |
| **Para verlo** | opción **3** |

**En palabras simples:** cierra un ojo, luego el otro: las cosas cercanas "saltan"
más que las lejanas. Ese salto se llama **disparidad**.

Para cada píxel de la foto izquierda, SGBM:
1. Toma un cuadradito de 7×7 píxeles a su alrededor (como una "huella").
2. Lo desliza por la misma fila de la foto derecha y busca dónde se parece más.
3. Además pide que los vecinos tengan saltos parecidos, porque una superficie real
   es continua y no da saltos raros salvo en los bordes. Esto es lo "semi-global":
   no decide cada píxel por separado, sino mirando a sus vecinos en 8 direcciones.

Filtros que descartan respuestas dudosas:
- si hay **dos lugares igual de parecidos**, no se arriesga (*uniqueness*);
- si al buscar al revés (de derecha a izquierda) no da lo mismo, ese punto está
  **tapado** para una cámara y se descarta;
- se borran **manchitas sueltas** (*speckles*).

**Por qué le dibujamos puntos al oso:** si toda la superficie es del mismo rosa,
todas las "huellas" son iguales y no hay forma de saber cuál es la pareja correcta.
Los puntos dibujados hacen que cada zona sea distinguible. Sin ellos, SGBM solo
encontraba los bordes.

---

## Paso 3 — Convertir parejas en distancia (triangulación)

| | |
|---|---|
| **Entra** | mapa de disparidad + calibración |
| **Sale** | la distancia (profundidad) de cada píxel en milímetros |
| **Algoritmo** | triangulación con la matriz `Q` (`cv2.reprojectImageTo3D`) |

**En palabras simples:** con dos cámaras a una distancia conocida $B$ y el salto $d$
de cada punto, la geometría de triángulos da la distancia:

$$\text{distancia} = \frac{\text{focal} \times B}{d}$$

**Salto grande = cerca. Salto pequeño = lejos.** Es lo mismo que hace tu cerebro con
los dos ojos. A 35 cm, equivocarse en 1 píxel de salto produce ~1.3 mm de error.

---

## Paso 4 — Nube de puntos de UNA cara (con color)

| | |
|---|---|
| **Entra** | distancias + foto izquierda |
| **Sale** | `output/oso3/clouds/000001.ply`: ~16 000 puntos 3D con color |
| **Algoritmo** | reproyección + filtrado por color (HSV) y por distancia |
| **Para verlo** | opción **4** (y **5** para ver la escena sin filtrar) |

**En palabras simples:** cada píxel con distancia válida se convierte en un punto en
el espacio $(x, y, z)$. Después se filtra:
- solo puntos entre 25 y 90 cm (lo que está más lejos es el fondo);
- solo píxeles **rosa intenso** (el oso), quitando un borde de 5 px donde la medida
  mezcla oso y fondo.

**El color:** cada punto toma el color **del mismo píxel** de la foto del que salió.
Por eso la nube ya tiene color desde el primer momento.

**Qué se obtiene:** solo la **cara que ve la cámara**, como una máscara: una cáscara,
no un objeto entero. Por eso se toman 12 vistas.

---

## Paso 5 — Recortar la silueta

| | |
|---|---|
| **Entra** | foto izquierda de cada vista |
| **Sale** | una máscara blanco/negro con la forma del oso (12 en total) |
| **Algoritmo** | umbral en espacio **HSV** + morfología + componente conexo |
| **Para verlo** | opción **6** |

**En palabras simples:** es como recortar el oso con tijeras usando su color.
1. Se pasa la foto de RGB a **HSV** (tono, saturación, brillo). En HSV es fácil decir
   "rosa intenso", sin importar si está a la sombra o con luz.
2. Se queda con lo muy saturado (rosa fuerte) **y** brillante. El brillo quita el
   reflejo del oso en la base, que es rosa pero oscuro.
3. **Apertura y cierre** (morfología): borran puntitos sueltos y tapan grietas, como
   pasar una goma y un plumón.
4. Se queda con la **mancha más grande** (el oso) y rellena los huecos interiores
   (las letras blancas).

La silueta **no necesita textura**: funciona aunque el oso fuera totalmente liso.

---

## Paso 6 — Tallar un bloque (visual hull)

| | |
|---|---|
| **Entra** | 12 siluetas + ángulo de cada foto |
| **Sale** | un volumen de cubitos (vóxeles) con la forma del oso |
| **Algoritmo** | **visual hull** por tallado de vóxeles (*voxel carving*) |
| **Para verlo** | opción **7** (ESPACIO = agregar una vista) |

**En palabras simples:** imagina un escultor con un bloque de plastilina.
1. Empieza con un bloque de 22 × 22 × 18 cm hecho de **328 560 cubitos** de 3 mm.
2. Mira el bloque desde donde estaba la cámara en la foto 1. Todo cubito que, visto
   desde ahí, **cae fuera de la silueta** del oso, se quita.
3. Repite con la foto 2 (girada 30°), la 3, … hasta la 12.

Al final quedan unos 13 000 cubitos (4 %): el oso. Es como el juego de las **sombras
chinescas**: el objeto tiene que caber dentro de todas sus sombras a la vez.

**Lo que no puede hacer:** los **huecos hacia adentro** (entre el brazo y la panza)
nunca se ven en ninguna silueta, así que quedan rellenos. Es un límite del método,
no un error.

---

## Paso 7 — Ajustar el ángulo de cada foto (poses)

| | |
|---|---|
| **Entra** | siluetas + ángulos aproximados (0°, 30°, 60°…) |
| **Sale** | ángulo y posición exactos de cada vista (`poses.json`) |
| **Algoritmo** | maximizar el **IoU** con búsqueda de grueso a fino + modelo de base giratoria |

**En palabras simples:** la base se gira a mano, así que "30°" en realidad pudo ser 34°
o 28°. Si se talla con un ángulo equivocado, el bloque se corta donde no debía.

Para corregirlo se usa el **IoU** (*Intersection over Union*), una nota de 0 a 1 que
dice cuánto coincide la sombra del modelo tallado con la silueta real:

$$\text{IoU} = \frac{\text{zona donde coinciden}}{\text{zona total que cubren entre las dos}}$$

El programa mueve un poco cada ángulo, primero en pasos grandes (8°) y luego en
pequeños (2°), y se queda con el cambio solo si la nota sube. Es como **afinar una
guitarra cuerda por cuerda**.

**Truco de la base giratoria:** sabemos que el oso gira alrededor de un **eje fijo**.
Eso reduce de 36 a 15 los números a adivinar, y con menos incógnitas hay menos formas
de equivocarse. Resultado: **IoU 0.96**.

---

## Paso 8 — Corregir la distancia (anclaje estéreo)

| | |
|---|---|
| **Entra** | modelo tallado + nubes estéreo de las 12 vistas |
| **Sale** | el modelo movido a la distancia correcta |
| **Algoritmo** | búsqueda en rejilla minimizando la **distancia con signo (SDF)**, sin bajar el IoU |

**En palabras simples:** las sombras tienen una trampa: un oso **un poco más pequeño
y más cerca** de la cámara proyecta casi la misma sombra. Por eso el modelo de
siluetas quedaba unos 28 mm corrido.

El estéreo, en cambio, **sí mide la distancia en milímetros** (lo comprobamos con el
tablero). Entonces se desliza el modelo hasta que la nube estéreo quede pegada a
su superficie, sin estropear la coincidencia con las siluetas. La distancia entre
ambos bajó de **9.7 a 4.5 mm**.

---

## Paso 9 — Unir las 12 caras en una nube completa

| | |
|---|---|
| **Entra** | 12 nubes (una por vista) + poses del paso 7–8 |
| **Sale** | `stereo_merged.ply`: ~46 000 puntos de todo el oso |
| **Algoritmo** | transformación rígida + filtro por distancia + submuestreo por vóxel + filtro estadístico |
| **Para verlo** | opciones **8**, **9** (un color por vista) y **10** (antes/después) |

**En palabras simples:** cada nube está "mirando" desde su cámara. Usando el ángulo
de cada foto, se **gira cada cara a su lugar**, como armar un rompecabezas cuyas
piezas ya sabes cómo van.

Luego se limpia:
1. Se tiran los puntos a más de 5 mm del modelo tallado (son fondo o errores).
2. **Submuestreo:** donde dos vistas midieron el mismo lugar hay puntos repetidos;
   se divide el espacio en cubitos de 1 mm y se deja un punto promedio por cubito.
3. **Filtro estadístico:** se borran los puntos que están mucho más solos que sus
   vecinos (puntos sueltos).

**¿Por qué no usamos ICP?** ICP es el algoritmo típico para unir nubes: busca el
punto más cercano y ajusta, una y otra vez. Lo probamos y **falló**: el oso es liso
y redondeado, así que encaja "igual de bien" en muchas posiciones, y ICP se queda
en la equivocada. Las siluetas resultaron una guía mucho más confiable.

---

## Paso 10 — Del bloque tallado a una malla de triángulos

| | |
|---|---|
| **Entra** | volumen de cubitos del paso 6 (a 1.5 mm) |
| **Sale** | `mesh.ply`: superficie de ~41 000 triángulos |
| **Algoritmo** | **marching cubes** + suavizado de **Taubin** |
| **Para verlo** | opciones **12** y **13** (alambre) |

**En palabras simples:**
1. **Marching cubes:** recorre el volumen cubito por cubito. En cada uno mira cuáles
   de sus 8 esquinas están "dentro" del oso y cuáles "fuera", y coloca uno o varios
   triángulos justo en la frontera. Solo hay 15 patrones posibles, así que es rápido.
   Antes se difumina un poco el volumen para que la superficie no salga como
   escalera.
2. **Taubin:** suaviza la malla. Un suavizado simple (promediar cada punto con sus
   vecinos) la encoge, como un globo que se desinfla. Taubin alterna un paso que
   encoge con otro que **vuelve a inflar**: se quitan los escalones y el tamaño se
   mantiene.

---

## Paso 11 — Pintar la malla con las fotos

| | |
|---|---|
| **Entra** | malla + las 12 fotos + poses |
| **Sale** | color en cada vértice de la malla |
| **Algoritmo** | proyección + selección de la **vista más frontal** (máximo de normal · dirección de vista) |

**En palabras simples:** cada punto de la malla se "mira" desde las 12 cámaras, y se
toma el color de la foto en la que **ese punto se ve más de frente**. De frente se
ve más grande y nítido; de lado se ve aplastado y borroso, y hay más riesgo de que
otra parte del oso lo tape.

Por eso a veces se notan **costuras** (cambios de color entre una foto y otra) y
**manchas blancas** (brillos de la luz en el plástico que aparecían en alguna foto).

---

## ¿Por qué el color (textura) aparece primero y la malla después?

Porque en este método **el color viene "gratis" con cada medición**, mientras que la
malla necesita **todas las vistas juntas**.

1. **Cada punto 3D nace de un píxel de una foto.** Ese píxel ya tiene color. Al
   convertir el píxel en punto (paso 4), el punto se lleva su color en el mismo
   instante. No hay que calcular nada extra, y color y forma quedan perfectamente
   alineados porque vienen del mismo lugar.

2. **Una malla necesita saber qué está conectado con qué.** Con una sola vista solo
   tienes una cara suelta; no sabes cómo se cierra el objeto por detrás. Para hacer
   una malla cerrada primero hay que:
   - tener **las 12 vistas**,
   - saber **dónde va cada una** (poses, paso 7),
   - corregir la distancia (paso 8),
   - y recién ahí construir la superficie (paso 10).

3. **La malla, de hecho, se pinta al final** (paso 11), volviendo a mirar las fotos.
   Hay dos tipos de color en el resultado:
   - **Nube:** color medido directamente, punto por punto.
   - **Malla:** color proyectado desde las fotos sobre una superficie que salió de
     las siluetas.

> En resumen: **medir → color incluido; unir → forma completa; superficie → al
> final, y se vuelve a pintar.** Es el orden natural: no se puede cerrar una
> superficie sin haber visto el objeto entero.

**Y la otra "textura":** la textura que le **dibujamos al oso** (los puntos con
marcador) tiene que estar **antes de todo**, incluso antes de tomar las fotos.
Sin ella, el paso 2 no encuentra parejas, y sin parejas no hay distancia, ni nube,
ni anclaje. Las siluetas sí funcionarían sin textura, pero darían un oso de tamaño y
posición incorrectos (paso 8).

---

## Resumen en una tabla

| Paso | Qué hace | Algoritmo | Comparación cotidiana | Menú |
|---|---|---|---|---|
| 0 | Medir las cámaras | Zhang + Levenberg–Marquardt | calibrar una balanza | — |
| 1 | Alinear filas | rectificación epipolar | buscar en el estadio por número de fila | 2 |
| 2 | Encontrar parejas | SGBM | cerrar un ojo y luego el otro | 3 |
| 3 | Pareja → distancia | triangulación $Z=fB/d$ | cómo calcula el cerebro la distancia | — |
| 4 | Nube de una cara | reproyección + filtro HSV | una máscara del oso | 4, 5 |
| 5 | Silueta | umbral HSV + morfología | recortar con tijeras por color | 6 |
| 6 | Forma completa | visual hull (tallado) | escultor / sombras chinescas | 7 |
| 7 | Ángulos exactos | maximizar IoU, grueso a fino | afinar una guitarra | — |
| 8 | Distancia correcta | anclaje estéreo (SDF) | ajustar con una regla | — |
| 9 | Unir las caras | transformación rígida + filtros | armar un rompecabezas | 8, 9, 10 |
| 10 | Superficie | marching cubes + Taubin | envolver con papel y alisar | 12, 13 |
| 11 | Color de la malla | vista más frontal | elegir la mejor foto de cada lado | 12 |
| — | Resultado final | — | — | 11, 14 |
