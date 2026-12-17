# Teoría del escáner: por qué funciona lo que hacemos

Este documento explica la teoría detrás de **todo lo que pasa después de tomar las
fotos**: cómo se obtiene la profundidad, cómo se forma la nube de puntos, de dónde
sale el color, cómo se unen las vistas y cómo se construye la malla. Para cada paso
responde tres preguntas: **qué hace**, **por qué funciona** (el principio o teorema)
y **por qué elegimos ese método**.

Para ejecutar cada paso en vivo, ver [`DEMO_PASO_A_PASO.md`](DEMO_PASO_A_PASO.md).

---

## Índice

0. [La idea en una página](#0-la-idea-en-una-página)
1. [La cámara: de un punto 3D a un píxel](#1-la-cámara-de-un-punto-3d-a-un-píxel)
2. [Calibración: medir la cámara](#2-calibración-medir-la-cámara)
3. [Geometría epipolar y rectificación](#3-geometría-epipolar-y-rectificación)
4. [Triangulación: de la disparidad a la profundidad](#4-triangulación-de-la-disparidad-a-la-profundidad)
5. [El problema de la correspondencia: SGBM](#5-el-problema-de-la-correspondencia-sgbm)
6. [Cómo se forma la nube de puntos de una vista](#6-cómo-se-forma-la-nube-de-puntos-de-una-vista)
7. [De dónde sale el color (la "textura")](#7-de-dónde-sale-el-color-la-textura)
8. [Sistemas de coordenadas y el plano de la mesa (RANSAC)](#8-sistemas-de-coordenadas-y-el-plano-de-la-mesa-ransac)
9. [Unir vistas: por qué ICP falló](#9-unir-vistas-por-qué-icp-falló)
10. [Siluetas y visual hull](#10-siluetas-y-visual-hull)
11. [Ajuste de poses con IoU y modelo de base giratoria](#11-ajuste-de-poses-con-iou-y-modelo-de-base-giratoria)
12. [Ambigüedad de profundidad y anclaje estéreo](#12-ambigüedad-de-profundidad-y-anclaje-estéreo)
13. [Nube unida: filtrado y submuestreo](#13-nube-unida-filtrado-y-submuestreo)
14. [De vóxeles a malla: marching cubes y Taubin](#14-de-vóxeles-a-malla-marching-cubes-y-taubin)
15. [Color de la malla](#15-color-de-la-malla)
16. [Por qué combinar dos técnicas](#16-por-qué-combinar-dos-técnicas)
17. [Preguntas probables del jurado](#17-preguntas-probables-del-jurado)
18. [Glosario](#18-glosario)

---

## 0. La idea en una página

Una foto **pierde la profundidad**: todos los puntos 3D sobre el mismo rayo que
sale de la cámara caen en el mismo píxel. Para recuperarla hay dos caminos, y usamos
los dos:

```
 ESTÉREO (dos ojos)                         SILUETAS (sombras chinescas)
 dos fotos desde lugares distintos          12 contornos desde ángulos distintos
 → el mismo punto se desplaza (disparidad)  → cada contorno es un cono
 → Z = f·B/d                                → intersección de conos = forma
 ✔ profundidad exacta, en mm                ✔ forma completa, 360°
 ✘ solo donde hay textura                   ✘ no fija la distancia exacta
 ✘ solo la cara visible                     ✘ no ve concavidades
                 \                         /
                  └──── anclaje estéreo ──┘
                         malla + nube unida con color
```

---

## 1. La cámara: de un punto 3D a un píxel

### Modelo estenopeico (pinhole)
Una cámara ideal es una caja con un agujero: cada punto 3D proyecta un rayo que pasa
por el centro óptico y choca con el sensor. Por **triángulos semejantes**:

$$u = f_x\frac{X}{Z} + c_x,\qquad v = f_y\frac{Y}{Z} + c_y$$

En coordenadas homogéneas (un vector con un 1 extra, que permite escribir la
división por $Z$ como producto de matrices):

$$\lambda\begin{pmatrix}u\\v\\1\end{pmatrix} = \underbrace{\begin{pmatrix}f_x&0&c_x\\0&f_y&c_y\\0&0&1\end{pmatrix}}_{K}\;[\,R\mid t\,]\begin{pmatrix}X\\Y\\Z\\1\end{pmatrix} = P\,\mathbf X$$

- $K$ (**intrínsecos**): distancia focal en píxeles ($f_x,f_y$) y centro óptico ($c_x,c_y$).
- $[R\mid t]$ (**extrínsecos**): dónde está la cámara en el mundo.
- $P = K[R\mid t]$ es la **matriz de proyección** ($3\times4$).

### Por qué una sola foto no basta
$\lambda$ (la profundidad) desaparece al dividir. Cualquier punto $\lambda\,K^{-1}(u,v,1)^\top$
proyecta al mismo píxel: **un píxel no es un punto, es un rayo**. Para saber dónde
está el punto sobre el rayo necesitamos otra información: un segundo rayo
(estéreo) o un conjunto de restricciones (siluetas).

### Distorsión
Las lentes reales curvan las líneas rectas (sobre todo en los bordes). Se modela con

$$x_d = x(1 + k_1r^2 + k_2r^4 + k_3r^6) + 2p_1xy + p_2(r^2+2x^2)$$

(radial $k_i$ + tangencial $p_i$). Se corrige antes de cualquier cálculo; si no, las
filas no quedan alineadas y el estéreo falla.

---

## 2. Calibración: medir la cámara

**Qué hace:** calcula $K$, la distorsión $D$ de cada cámara y la posición relativa
$(R, T)$ entre las dos.

**Por qué funciona — método de Zhang (2000):** el tablero es un **plano** cuyas
esquinas conocemos en mm. Entre un plano y su imagen hay una **homografía** $H$
($3\times3$), que se estima con ≥4 esquinas. Cada homografía da **dos ecuaciones**
sobre $K$ (porque las dos primeras columnas de una rotación son ortonormales):

$$h_1^\top K^{-\top}K^{-1}h_2 = 0,\qquad h_1^\top K^{-\top}K^{-1}h_1 = h_2^\top K^{-\top}K^{-1}h_2$$

Con ≥3 fotos del tablero en distintas orientaciones hay suficientes ecuaciones para
despejar $K$. Después, **Levenberg–Marquardt** refina todos los parámetros a la vez
minimizando el **error de reproyección**:

$$E = \sum_{i,j}\left\| x_{ij} - \pi(K, D, R_i, t_i, X_j)\right\|^2$$

(distancia en píxeles entre la esquina detectada y donde el modelo dice que debería
estar). Un RMS de **0.63 px** significa que el modelo explica las fotos con error
sub-píxel.

**`stereoCalibrate`** hace lo mismo con las dos cámaras a la vez y además encuentra
$R, T$ entre ellas. $|T|$ = **baseline** = 67.3 mm.

**Por qué este método:** es el estándar (OpenCV), solo necesita un papel impreso, y
el tablero da esquinas con precisión sub-píxel.

**Lección práctica:** la escala de todo el modelo sale del tamaño del cuadro. Si el
archivo dice 25 mm y la impresora lo dejó en 22.4 mm, el oso sale un 12 % más
grande. Por eso se mide con regla.

---

## 3. Geometría epipolar y rectificación

### La restricción epipolar
Un punto $x$ en la imagen izquierda es un rayo en 3D. Ese rayo, visto desde la
cámara derecha, es una **línea** (la *línea epipolar*). La pareja de $x$ tiene que
estar sobre esa línea:

$$x'^\top F\,x = 0, \qquad F = K'^{-\top}\,[T]_\times R\,K^{-1}$$

$F$ es la **matriz fundamental** y $E=[T]_\times R$ la **esencial**.

**Consecuencia clave:** la búsqueda de correspondencias pasa de 2D (toda la imagen)
a **1D** (una línea). Es más rápida y, sobre todo, hay muchos menos errores.

### Rectificación
`stereoRectify` calcula dos rotaciones virtuales $R_1,R_2$ que dejan los dos planos
de imagen **coplanares y paralelos a la línea base**. Así los epipolos se van al
infinito y **las líneas epipolares son horizontales y coinciden fila a fila**:

> el punto de la fila $v$ de la izquierda está en la **misma fila $v$** de la derecha.

`initUndistortRectifyMap` + `remap` aplican distorsión inversa + rotación a cada
píxel. En la demo (opción 2) se ve con las líneas verdes.

**Prueba de calidad:** el **error vertical tras rectificar** (diferencia de fila
entre parejas). Si sube (pasó de 2 a 62 px), las cámaras se movieron y la
calibración ya no vale.

---

## 4. Triangulación: de la disparidad a la profundidad

En imágenes rectificadas, con las dos cámaras separadas $B$ en horizontal, por
**triángulos semejantes**:

```
        X (punto)
       /|\
      / | \           x_izq / f = X / Z
     /  Z  \          x_der / f = (X − B) / Z
    /   |   \         ───────────────────────
   ●----B----●        d = x_izq − x_der = f·B / Z
  izq        der
```

$$\boxed{Z = \frac{f\,B}{d}} \qquad X = \frac{(u-c_x)Z}{f},\quad Y = \frac{(v-c_y)Z}{f}$$

OpenCV lo empaqueta en la matriz $Q$ ($4\times4$):

$$\begin{pmatrix}X'\\Y'\\Z'\\W\end{pmatrix} = Q\begin{pmatrix}u\\v\\d\\1\end{pmatrix},\qquad (X,Y,Z) = \left(\tfrac{X'}{W},\tfrac{Y'}{W},\tfrac{Z'}{W}\right)$$

### Cuánto error tiene: propagación de errores
Derivando $Z = fB/d$:

$$\Delta Z = \frac{fB}{d^2}\Delta d = \frac{Z^2}{f\,B}\,\Delta d$$

- El error **crece con el cuadrado de la distancia**: el doble de lejos, cuatro
  veces más error. Por eso el objeto se pone cerca (~35 cm).
- Con $f=1404$ px, $B=67$ mm, $Z=350$ mm: **≈1.3 mm por píxel de disparidad**. SGBM
  da disparidad con precisión de 1/16 px, así que el ruido real es menor.
- **Compromiso del baseline:** $B$ grande da más precisión, pero las dos cámaras ven
  el objeto más distinto (más oclusiones, más difícil emparejar). 67 mm es parecido
  a la distancia entre los ojos humanos.

---

## 5. El problema de la correspondencia: SGBM

### Por qué es difícil
Triangular es fácil; lo difícil es **saber qué píxel de la derecha es el mismo que
uno de la izquierda**. Es un problema mal planteado:
- En una zona de **un solo color**, todos los píxeles de la fila se parecen: hay
  infinitas parejas posibles (problema de apertura).
- En **oclusiones** (zonas que solo ve una cámara) no hay pareja.
- **Brillos** especulares se mueven con el punto de vista: no son del objeto.

### Block matching
Para cada píxel se compara un **bloque** ($7\times7$) a su alrededor con bloques de
la misma fila en la otra imagen, desplazados $d = 0 … 191$, y se elige el más
parecido. Solo con eso el resultado es muy ruidoso.

### Semi-Global Matching (Hirschmüller, 2008)
Se busca el mapa de disparidad $D$ que minimiza una **energía**:

$$E(D)=\sum_p C(p,d_p) + \sum_{q\in N_p}P_1\,\mathbb 1[|d_p-d_q|=1] + \sum_{q\in N_p}P_2\,\mathbb 1[|d_p-d_q|>1]$$

- $C$: **costo de parecido** (qué tan distintos son los bloques).
- $P_1$: penalización **pequeña** a cambios de 1 nivel → permite superficies
  inclinadas y curvas.
- $P_2$: penalización **grande** a saltos → solo se permiten en bordes reales.

En el código: `P1 = 8·3·block²`, `P2 = 32·3·block²`.

**Por qué "semi-global":** minimizar esto en 2D es NP-difícil (es un campo aleatorio
de Markov). SGM lo **aproxima** resolviendo el problema exacto en 1D (programación
dinámica) a lo largo de 8 direcciones y sumando los resultados:

$$L_r(p,d) = C(p,d) + \min\big(L_r(p-r,d),\;L_r(p-r,d\pm1)+P_1,\;\min_k L_r(p-r,k)+P_2\big) - \min_k L_r(p-r,k)$$

Es casi tan bueno como un método global y lo bastante rápido para correr en vivo
(0.04 s a 960×540).

**Filtros que lo acompañan:**
| Parámetro | Qué hace | Por qué |
|---|---|---|
| `uniquenessRatio=5` | descarta si la 2.ª mejor disparidad es casi igual de buena | evita parejas ambiguas |
| `disp12MaxDiff=1` | compara izquierda→derecha con derecha→izquierda | detecta oclusiones |
| `speckleWindowSize=100` | borra manchas pequeñas aisladas | quita ruido |
| salida /16 | disparidad en punto fijo con 4 bits decimales | precisión sub-píxel |

**Filtro WLS** (*Weighted Least Squares*): suaviza la disparidad usando la imagen
de color como guía (no suaviza a través de bordes de color). Con un objeto de un
solo color **no hay bordes que lo frenen y aplana la forma**; por eso se puede
desactivar.

### Por qué le dibujamos puntos al oso
Ningún parámetro arregla la falta de textura: **no hay información que emparejar**.
Al dibujar puntos, cada zona se vuelve distinguible y SGBM pasa de medir solo los
bordes a medir **12 000–16 000 puntos por vista**. (Es el mismo principio por el que
los escáneres comerciales proyectan patrones de luz: *crean* textura.)

---

## 6. Cómo se forma la nube de puntos de una vista

`tools/reconstruct.py`, para cada par:

1. **Rectificar** las dos fotos (§3).
2. **Reducir a la mitad** (`--scale 0.5`): 4× más rápido y promedia ruido del sensor.
   Se ajusta $Q$ (se escalan $f$, $c_x$, $c_y$).
3. **SGBM** → mapa de disparidad (§5).
4. **Máscara de validez:** disparidad > 0, profundidad entre `zmin` y `zmax`
   (250–900 mm), y con `--object-only`, solo píxeles con saturación HSV > 100
   (el oso), erosionada 5 px para quitar el borde (donde la disparidad mezcla
   objeto y fondo).
5. **`reprojectImageTo3D(disp, Q)`**: cada píxel válido $(u,v,d)$ → punto
   $(X,Y,Z)$ (§4).
6. **Color:** el del píxel $(u,v)$ de la foto izquierda rectificada (§7).
7. Se guarda como **PLY** (lista de $x,y,z,r,g,b$).

**Qué se obtiene:** una nube **2.5D**: para cada píxel, a lo más un punto (el más
cercano). Es una *cáscara* de la cara visible; lo de atrás está oculto. Por eso se
necesitan varias vistas.

**Por qué ~16 000 puntos y no 518 400 (960×540):** solo cuentan los píxeles del
oso, con pareja válida y dentro del rango de profundidad.

---

## 7. De dónde sale el color (la "textura")

### En la nube
Cada punto viene de un píxel, así que **hereda el color de ese píxel**. No es una
textura "pegada" después: la geometría y el color salen del **mismo píxel**, por eso
están perfectamente alineados. Esto se llama **color por punto** (*per-point
color*).

### Por qué el color no es perfecto
El color que ve la cámara no es solo el del objeto:

$$\text{color observado} = \text{albedo (color real)} \times \text{iluminación}(\mathbf n,\mathbf l) + \text{especular}(\mathbf n,\mathbf l,\mathbf v)$$

- **Iluminación:** una zona que mira a la luz se ve más clara (ley de Lambert,
  $\propto \mathbf n\cdot\mathbf l$).
- **Brillo especular:** el plástico refleja la luz como un espejo y aparece una
  mancha blanca que **depende del punto de vista** → en la malla aparecen manchas
  blancas.
- Las 12 vistas ven el mismo punto con luz distinta: al unirlas, el color de un
  mismo lugar puede variar un poco.

### "Textura" en dos sentidos
En este proyecto la palabra se usa con dos significados distintos:
1. **Textura visual del objeto** (patrón, manchas): lo que **SGBM necesita** para
   emparejar. Sin ella no hay profundidad.
2. **Textura del modelo 3D** (color sobre la superficie): lo que obtenemos al final
   (§15).

---

## 8. Sistemas de coordenadas y el plano de la mesa (RANSAC)

Hay tres sistemas de coordenadas:

| Sistema | Origen y ejes | Quién lo usa |
|---|---|---|
| **Cámara** | centro de la cámara izquierda, $z$ hacia adelante, $y$ hacia abajo | nubes de `reconstruct.py` |
| **Mesa** | sobre el plano de apoyo, $z$ = "arriba" | poses de cada vista |
| **Objeto** | fijo al oso | nube unida y malla |

Las transformaciones son **rígidas** (rotación + traslación, grupo $SE(3)$):
$X_{mesa} = R\,X_{cam} + t$.

### RANSAC para encontrar la mesa
**Qué hace:** en la nube de escena busca el plano $ax+by+cz+d=0$ con más puntos.

**Cómo:** repite muchas veces: toma **3 puntos al azar**, calcula el plano que pasa
por ellos y cuenta cuántos puntos quedan a < 4 mm (*inliers*). Se queda con el mejor.

**Por qué funciona — probabilidad:** si una fracción $w$ de los puntos está en el
plano, la probabilidad de que **ninguna** de $N$ muestras de 3 puntos sea toda buena
es $(1-w^3)^N$. Con $w=0.3$ y $N=3000$: $(1-0.027)^{3000}\approx 10^{-36}$. Es
robusto aunque la mayoría de los puntos sean "basura" (objeto, fondo, ruido), algo
que mínimos cuadrados no tolera.

**Detalle:** el plano con más puntos resultó ser **la pared del fondo**. Por eso se
extraen varios planos y se elige uno **horizontal** ($|n_y|>0.6$ en la cámara)
que esté **justo debajo del objeto**.

---

## 9. Unir vistas: por qué ICP falló

Lo primero que intentamos fue el método genérico para unir nubes.

### ICP (Iterative Closest Point — Besl y McKay, 1992)
Repite:
1. Para cada punto de la nube A, busca el **más cercano** en B (KD-tree).
2. Calcula la **rotación y traslación óptimas** que acercan esas parejas
   (**Kabsch/Procrustes**, con SVD):
   $$H=\sum(a_i-\bar a)(b_i-\bar b)^\top=U\Sigma V^\top \;\Rightarrow\; R=VU^\top,\; t=\bar b-R\bar a$$
3. Aplica la transformación y vuelve a 1.

**Teorema:** el error baja en cada iteración (converge **monótonamente**), pero a un
**mínimo local**: si arranca lejos, se queda en una alineación incorrecta.

### Por qué falló aquí
- Las nubes de un objeto **liso y redondeado** encajan "igual de bien" en muchas
  posiciones: el mínimo no es único. Sin textura dibujada, los dos sentidos de giro
  daban el **mismo** error (0.61).
- El registro global (FPFH + RANSAC) necesita **rasgos geométricos** (esquinas,
  bordes); una superficie suave casi no los tiene.
- Rellenar huecos por software empeoró las cosas: **no se puede alinear con
  geometría inventada**, porque una superficie interpolada es lisa y encaja en
  cualquier posición.

**Lección:** en vez de dejar 6 grados de libertad libres, usamos lo que sabemos del
montaje (cámaras fijas, base giratoria) y otra fuente de información más fiable: las
siluetas.

---

## 10. Siluetas y visual hull

### Silueta por color
Se pasa la imagen a **HSV** (tono, saturación, brillo), porque ahí "qué color es"
está separado de "cuánta luz recibe":
- **Saturación > 100**: el rosa del oso es muy saturado; el fondo blanco o gris, no.
- **Brillo > 140**: el reflejo del oso en la base es rosa pero oscuro; así se quita.
- **Apertura** morfológica (quita puntitos) y **cierre** (tapa grietas).
- **Componente conexo más grande** (el oso) y **relleno** de huecos interiores
  (las letras blancas).

### Visual hull (Laurentini, 1994)
Cada silueta $S_k$, vista desde el centro de la cámara $k$, define un **cono**
generalizado $C_k$: el conjunto de rayos que pasan por la silueta. El objeto $O$
tiene que estar dentro de cada cono:

$$O \subseteq VH = \bigcap_{k=1}^{12} C_k$$

**Propiedades (teoremas):**
1. **Contención:** el visual hull **siempre contiene** al objeto. Nunca "corta" de
   más si las siluetas y las poses son correctas.
2. **Monotonía:** agregar una vista solo puede **quitar** volumen, nunca agregar. Por
   eso en la demo el bloque solo se achica.
3. **Límite:** aun con infinitas vistas, el VH converge al *visual hull exacto*, no
   al objeto. Un punto de una **concavidad** (como el hueco entre brazo y panza)
   queda tapado en toda silueta, así que **ninguna silueta puede quitarlo**. Es una
   limitación teórica, no de implementación.

### Tallado de vóxeles (*voxel carving*)
En vez de intersectar conos (geometría complicada), se discretiza el espacio:
1. Una caja de $220\times220\times180$ mm dividida en cubitos (3 mm para afinar,
   1.5 mm al final).
2. Cada vóxel se lleva a la cámara de la vista $k$ y se **proyecta** con $P_1$:
   $$X_{mesa}=R_z(\theta_k)X_{obj}+c_k,\quad X_{cam}=R^\top(X_{mesa}-t),\quad (u,v)=\pi(P_1X_{cam})$$
3. Si $(u,v)$ cae **fuera** de la silueta en **alguna** vista → se borra.

En `oso3`: de 328 560 vóxeles quedan ~13 000 (4 %). La vista 1 sola deja el 21 %;
las primeras 4 vistas hacen casi todo el trabajo (rendimientos decrecientes).

**Por qué este método:** las siluetas son la información **más fiable** que tenemos:
el oso rosa contra un fondo claro es inequívoco, aunque no tenga textura. Y el
tallado es simple, robusto y paralelizable.

---

## 11. Ajuste de poses con IoU y modelo de base giratoria

Las poses (giro $\theta_k$ y centro $c_k$ de cada vista) no se conocen con exactitud:
la base se gira a mano. Si una pose está mal, esa silueta talla en el lugar
equivocado y destruye parte del modelo (la intersección no perdona).

### IoU como medida de calidad
Se proyecta el modelo tallado a cada vista y se compara con la silueta real:

$$\text{IoU}=\frac{|\text{proyección}\cap\text{silueta}|}{|\text{proyección}\cup\text{silueta}|}\in[0,1]$$

Si las poses son correctas, el modelo proyectado coincide con todas las siluetas
(IoU → 1). Si una está mal, el hull se encoge y su proyección deja de cubrir las
siluetas (IoU baja).

### Optimización
**Descenso por coordenadas**: se mueve un parámetro a la vez mientras mejore el IoU,
**de grueso a fino** (8°→4°→2°, 6→3→1.5 mm; siluetas al 25 % y luego al 50 %).
Se prueban **los dos sentidos de giro** y se queda el mejor.

¿Por qué no gradiente? El IoU es una función **escalonada** de los parámetros
(cuenta píxeles): no tiene derivada útil. La búsqueda directa es simple y robusta.

### Modelo de base giratoria
En una base giratoria, el objeto no se mueve libre: **gira alrededor de un eje fijo
$a$**, con un desplazamiento $o$ respecto del eje:

$$c_k = a + R_z(\theta_k)\,o$$

Esto baja los parámetros de **36** (3 por vista × 12) a **15** (2 del eje + 2 del
desplazamiento + 11 giros). **Menos parámetros = menos formas de equivocarse**
(menos sobreajuste); el IoU subió a 0.966. El modelo inicial se obtiene por
**mínimos cuadrados** a partir de las poses libres.

---

## 12. Ambigüedad de profundidad y anclaje estéreo

### El síntoma
La nube estéreo quedaba **~28 mm detrás** del hull en las 12 vistas, siempre en la
misma dirección: un error **sistemático**, no ruido.

### La causa: ambigüedad escala–profundidad
La proyección perspectiva cumple que si se escala un objeto por $s$ **respecto del
centro de la cámara**, su imagen no cambia:

$$\pi(s\,X) = \pi(X)$$

Un oso un poco más chico y más cerca produce casi la misma silueta. Con varias
vistas, la profundidad sale del **paralaje** al girar; pero el oso giraba casi
sobre su propio centro (a ~7 mm del eje), así que **casi no había paralaje**. La
prueba: moviendo el hull 0→30 mm, el IoU pasaba de 0.967 a 0.965 (prácticamente
igual). **Las siluetas solas no pueden fijar la distancia.**

### La solución
El estéreo **sí** mide la distancia en mm (§4), y lo validamos con el tablero
(22.5–22.7 mm medidos contra 22.4 mm reales). Entonces buscamos un desplazamiento
común $d$ que acerque el hull a la nube estéreo **sin empeorar el IoU**:

$$d^*=\arg\min_d\ \text{mediana}\,\big|\text{SDF}_{hull}(X_{estéreo})\big|\quad\text{s.a.}\quad\text{IoU}(d)\ge\text{IoU}_0-0.01$$

- **SDF** (*signed distance field*): para cada punto del espacio, la distancia a la
  superficie del hull (negativa dentro, positiva fuera). Se calcula con dos
  **transformadas de distancia euclidiana** sobre la rejilla de vóxeles, lo que
  permite evaluar miles de puntos al instante.
- **Mediana** en lugar de promedio: es **robusta a valores atípicos**; un 30 % de
  puntos malos no la mueve.
- Búsqueda en rejilla de grueso a fino (10 → 4 → 1.5 mm).

**Resultado:** distancia estéreo–hull de 9.7 → 4.5 mm, IoU intacto.

---

## 13. Nube unida: filtrado y submuestreo

Con las poses finales, cada nube se lleva al sistema del objeto:

$$X_{obj}=R_z(\theta_k)^\top\big(R\,X_{cam}+t-c_k\big)$$

y luego:

| Paso | Qué hace | Por qué |
|---|---|---|
| **Filtro por hull** | descarta puntos a > 5 mm del hull | el hull **contiene** al objeto (§10): lo que queda lejos es fondo o error de emparejamiento |
| **Unión** | junta las 12 vistas (~139 000 puntos) | cada vista aporta una cara |
| **Submuestreo por vóxel** (1 mm) | promedia los puntos de cada cubito de 1 mm | las zonas vistas por varias cámaras tienen puntos repetidos; así la densidad queda uniforme y se promedia el ruido |
| **Filtro estadístico** | para cada punto, distancia media a sus 20 vecinos; borra los que superan $\mu + 2\sigma$ | quita puntos sueltos (*outliers*) |

Resultado: **~46 000 puntos** (en la versión actual de `stereo_merged.ply`), con
distancia mediana a la malla de ~2 mm.

---

## 14. De vóxeles a malla: marching cubes y Taubin

### Marching cubes (Lorensen y Cline, 1987)
**Problema:** el visual hull es un volumen de cubitos (lleno / vacío); queremos una
**superficie de triángulos**.

**Cómo:** se recorre la rejilla mirando cada cubo de 2×2×2 vóxeles. Sus 8 esquinas
pueden estar dentro o fuera: $2^8=256$ casos, que por simetría se reducen a **15
patrones**. Cada patrón dice qué triángulos poner. La posición exacta del vértice
sobre cada arista se **interpola linealmente** donde el valor cruza 0.5 (la
**isosuperficie**).

**Detalle:** antes se suaviza el volumen binario con un filtro gaussiano ($\sigma=0.8$).
Así los valores ya no son solo 0 o 1, y la interpolación coloca los vértices con
precisión **sub-vóxel** (superficie menos escalonada).

### Suavizado de Taubin (1995)
El suavizado laplaciano (mover cada vértice hacia el promedio de sus vecinos) quita
el ruido pero **encoge** la malla, porque es un filtro paso-bajo que también atenúa
la forma global.

Taubin alterna dos pasos: uno que encoge ($\lambda>0$) y otro que **expande**
($\mu<-\lambda$):

$$x \leftarrow x+\lambda\,\Delta x,\qquad x\leftarrow x+\mu\,\Delta x$$

En frecuencia, es un filtro que deja pasar las bajas frecuencias (la forma) **sin
atenuarlas** y elimina las altas (escalones, ruido). La malla queda suave y del
mismo tamaño.

### Por qué no Poisson
La reconstrucción de Poisson (resolver $\nabla^2\chi=\nabla\cdot\vec V$ con las
normales de la nube) es excelente con nubes **densas, limpias y bien alineadas**.
Con nuestras primeras nubes (solo bordes, mal alineadas) inventaba masas deformes o
fallaba. Marching cubes sobre el hull es estable porque el volumen ya es cerrado y
consistente.

---

## 15. Color de la malla

Cada vértice de la malla se proyecta en las 12 fotos. ¿De cuál tomamos el color?

**Regla:** de la vista cuya cámara lo ve **más de frente**: máximo de
$\mathbf n\cdot\mathbf v$ ($\mathbf n$ = normal del vértice, $\mathbf v$ =
dirección hacia la cámara).

**Por qué:**
- **Escorzo** (*foreshortening*): una superficie vista de lado ocupa pocos píxeles,
  así que su color está muy comprimido y borroso. De frente, cada mm de superficie
  tiene más píxeles.
- **Menos riesgo de oclusión:** de frente es menos probable que otra parte del
  objeto tape el punto.
- Es simple y no necesita parametrización UV.

**Limitaciones:** en el límite entre dos vistas el color salta (costuras); los
brillos especulares de una foto pasan a la malla (manchas blancas). Mejoras
posibles: mezclar varias vistas con pesos $(\mathbf n\cdot\mathbf v)^k$, o generar
una textura UV.

**Diferencia con la nube:** la nube tiene el color **medido** en cada punto; la
malla tiene un color **reproyectado** desde las fotos sobre una superficie que viene
de las siluetas.

---

## 16. Por qué combinar dos técnicas

| | Estéreo | Siluetas |
|---|---|---|
| Información que usa | textura (correspondencias) | contorno (color vs fondo) |
| Da | profundidad **absoluta** en mm | forma **completa** 360° |
| Falla en | zonas lisas, oclusiones, brillos | concavidades, distancia exacta |
| Tipo de error | ruido aleatorio local | sesgo global (escala/posición) |

Los errores son **complementarios**: lo que una no ve, la otra sí. El anclaje (§12)
usa el estéreo para corregir el sesgo de las siluetas, y el hull (§13) usa las
siluetas para filtrar el ruido del estéreo. Es una forma simple de **fusión de
sensores**.

---

## 17. Preguntas probables del jurado

**¿Por qué dos cámaras y no una?**
Una foto pierde la profundidad (un píxel es un rayo). Con dos cámaras calibradas,
el punto es la intersección de dos rayos (§1, §4).

**¿Cómo sabe la profundidad?**
Por la disparidad: $Z=fB/d$. Más desplazamiento entre las fotos = más cerca.

**¿Por qué rectifican?**
Para que la pareja de cada píxel esté en la misma fila (geometría epipolar): la
búsqueda pasa de 2D a 1D, es más rápida y comete menos errores (§3).

**¿Por qué le dibujaron puntos al oso?**
El estéreo necesita textura para emparejar. Una superficie lisa no tiene nada que
distinguir; ningún parámetro lo arregla (§5).

**¿De dónde sale el color de la nube?**
Del mismo píxel que generó el punto (foto izquierda rectificada). Geometría y color
salen juntos (§7).

**¿Cómo unieron las 12 vistas?**
No con ICP (falló con superficies lisas), sino con las poses obtenidas ajustando
las siluetas (visual hull + IoU) con el modelo de base giratoria (§9–§11).

**¿Qué es el visual hull y cuál es su limitación?**
La intersección de los conos de las siluetas. Siempre contiene al objeto pero no
puede ver concavidades (§10).

**¿Por qué la malla no tiene el hueco entre brazos y panza?**
Es una concavidad: ninguna silueta la deja ver. Es un límite teórico del visual hull.

**¿Qué precisión tiene?**
Tablero medido: 22.5–22.7 mm vs 22.4 mm reales (< 1.5 % de error). Nube–malla:
mediana ~2 mm. Teórica: ~1.3 mm por píxel de disparidad a 35 cm (§4).

**¿Por qué la nube estéreo estaba desplazada 28 mm?**
No era el estéreo: las siluetas no fijan la profundidad (ambigüedad
escala–profundidad, poco paralaje). Lo corregimos con el anclaje estéreo (§12).

**¿Por qué marching cubes y no Poisson?**
Poisson necesita una nube densa y bien alineada con normales. El hull ya es un
volumen cerrado: marching cubes lo convierte en malla de forma estable (§14).

**¿Cuánto tarda?**
Nubes de 12 vistas: segundos. Visual hull completo con anclaje: 3–4 minutos.

**¿Qué mejorarían?**
Tallar el hull con la profundidad estéreo para recuperar concavidades, una vuelta
desde arriba, una base mate (sin reflejos) y mezclar colores de varias vistas.

---

## 18. Glosario

| Término | Significado |
|---|---|
| **Baseline ($B$)** | distancia entre los centros de las dos cámaras (67.3 mm) |
| **Disparidad ($d$)** | diferencia de columna de un mismo punto entre izquierda y derecha |
| **Intrínsecos ($K$, $D$)** | focal, centro óptico y distorsión de una cámara |
| **Extrínsecos ($R$, $T$)** | rotación y traslación entre cámaras (o cámara–mundo) |
| **Rectificación** | transformar las imágenes para que las líneas epipolares sean filas |
| **Error de reproyección** | distancia en px entre un punto detectado y su proyección por el modelo |
| **SGBM** | Semi-Global Block Matching: algoritmo de disparidad densa |
| **Nube de puntos** | conjunto de puntos 3D $(x,y,z)$, aquí con color $(r,g,b)$ |
| **PLY** | formato de archivo para nubes y mallas |
| **Vóxel** | píxel en 3D: un cubito de la rejilla |
| **Visual hull** | intersección de los conos definidos por las siluetas |
| **IoU** | Intersection over Union: parecido entre dos máscaras (0 a 1) |
| **Pose** | posición y orientación de algo (aquí: giro + centro de cada vista) |
| **RANSAC** | ajuste robusto por muestreo aleatorio |
| **ICP** | registro de nubes por puntos más cercanos iterativo |
| **SDF** | campo de distancia con signo a una superficie |
| **Marching cubes** | algoritmo que extrae una malla de un volumen |
| **Taubin** | suavizado de mallas que no encoge |
| **HSV** | espacio de color: tono, saturación, brillo |
| **Outlier** | punto atípico que no corresponde a la superficie real |

---

### Referencias
- Zhang, *A flexible new technique for camera calibration*, IEEE TPAMI, 2000.
- Hartley y Zisserman, *Multiple View Geometry in Computer Vision*, 2004.
- Hirschmüller, *Stereo processing by semiglobal matching and mutual information*, IEEE TPAMI, 2008.
- Laurentini, *The visual hull concept for silhouette-based image understanding*, IEEE TPAMI, 1994.
- Fischler y Bolles, *Random sample consensus*, CACM, 1981.
- Besl y McKay, *A method for registration of 3-D shapes*, IEEE TPAMI, 1992.
- Lorensen y Cline, *Marching cubes*, SIGGRAPH, 1987.
- Taubin, *A signal processing approach to fair surface design*, SIGGRAPH, 1995.
- Kazhdan, Bolitho y Hoppe, *Poisson surface reconstruction*, SGP, 2006.
- Documentación de OpenCV (`calib3d`) y Open3D.
