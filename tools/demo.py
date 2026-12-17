"""Menú interactivo para la demostración en vivo del escáner 3D.

Muestra, paso a paso, todo lo que pasa después de tomar las fotos:
rectificación, disparidad, nube de una vista, siluetas, tallado del visual hull,
formación de la nube unida y resultado final.

Uso (desde la raíz del repositorio):
    .venv/bin/python tools/demo.py
    .venv/bin/python tools/demo.py --session data/oso3 --stereo output/stereo_oso3.yml \
        --result output/oso3_hull

En las ventanas 3D: ESPACIO = siguiente paso, Q o cerrar la ventana = volver al menú.
Ratón: arrastrar = girar, rueda = zoom, Shift+arrastrar = mover.
En las ventanas de imágenes: cualquier tecla para cerrar.
"""
import argparse
import json
import shlex
import subprocess
import sys
import time
from pathlib import Path

import cv2
import numpy as np
import open3d as o3d

sys.path.insert(0, str(Path(__file__).resolve().parent))
from visual_hull import Hull, silhouette  # noqa: E402

PY = sys.executable
ROOT = Path(__file__).resolve().parent.parent

# ----------------------------------------------------------------------------- utilidades
B, D, C, Y, G, R0 = "\033[1m", "\033[2m", "\033[36m", "\033[33m", "\033[32m", "\033[0m"


def titulo(t):
    print(f"\n{B}{C}{'=' * 70}\n  {t}\n{'=' * 70}{R0}")


def explica(texto):
    for linea in texto.strip("\n").splitlines():
        print(f"  {D}│{R0} {linea}")


def ejecutar(cmd):
    """Muestra el comando y lo ejecuta, para que se vea qué se corre."""
    vis = [".venv/bin/python" if c == PY else str(c) for c in cmd]
    print(f"\n{Y}$ {' '.join(shlex.quote(c) for c in vis)}{R0}\n")
    t0 = time.time()
    r = subprocess.run([str(c) for c in cmd], cwd=ROOT)
    print(f"\n{G}Terminado en {time.time() - t0:.1f} s (código {r.returncode}){R0}")
    return r.returncode == 0


def pausa():
    input(f"\n{D}[Enter para continuar]{R0} ")


def leer_ids(texto, defecto):
    s = input(f"{texto} [{defecto}]: ").strip()
    return int(s) if s.isdigit() else defecto


def mostrar_imagen(nombre, img, ancho=1500):
    if img.shape[1] > ancho:
        img = cv2.resize(img, None, fx=ancho / img.shape[1], fy=ancho / img.shape[1])
    cv2.imshow(nombre, img)
    print(f"{D}(cualquier tecla sobre la imagen para cerrar){R0}")
    cv2.waitKey(0)
    cv2.destroyAllWindows()
    cv2.waitKey(1)


def ver(geoms, nombre):
    print(f"{D}(se abrió una ventana 3D: ciérrala para volver al menú){R0}")
    o3d.visualization.draw_geometries(geoms, window_name=nombre, width=1280, height=850,
                                      mesh_show_back_face=True)


def progresivo(pasos, nombre):
    """pasos: lista de (texto, puntos Nx3, colores Nx3). ESPACIO avanza, Q sale."""
    todos = np.vstack([p for _, p, _ in pasos if len(p)])
    pc = o3d.geometry.PointCloud(o3d.utility.Vector3dVector(todos))
    pc.paint_uniform_color([1, 1, 1])        # fija el encuadre con el tamaño final
    estado = {"i": -1, "avanzar": True}

    def siguiente(_vis):
        estado["avanzar"] = True
        return False

    vis = o3d.visualization.VisualizerWithKeyCallback()
    vis.create_window(nombre, 1280, 850)
    vis.add_geometry(pc)
    vis.get_render_option().point_size = 2.5
    vis.register_key_callback(32, siguiente)  # espacio
    print(f"{D}(ESPACIO en la ventana = siguiente paso · Q = salir){R0}")
    while vis.poll_events():
        if estado["avanzar"] and estado["i"] < len(pasos) - 1:
            estado["avanzar"] = False
            estado["i"] += 1
            texto, p, c = pasos[estado["i"]]
            pc.points = o3d.utility.Vector3dVector(p)
            pc.colors = o3d.utility.Vector3dVector(c)
            vis.update_geometry(pc)
            print(f"  {G}[{estado['i'] + 1}/{len(pasos)}]{R0} {texto}")
            if estado["i"] == len(pasos) - 1:
                print(f"  {D}Último paso. Gira el modelo con el ratón; Q para salir.{R0}")
        vis.update_renderer()
        time.sleep(0.01)
    vis.destroy_window()


def colores_vista(n):
    cmap = cv2.applyColorMap(np.linspace(0, 255, n).astype(np.uint8)[:, None], cv2.COLORMAP_HSV)
    return cmap[:, 0, ::-1] / 255.0


# ----------------------------------------------------------------------------- demo
class Demo:
    def __init__(self, a):
        self.a = a
        self.session, self.stereo, self.result = a.session, a.stereo, a.result
        self.work = a.work
        self.ids = list(range(1, 13))
        self.angles = list(range(0, 360, 30))
        self._calib = None

    # ---------- datos
    def calib(self):
        if self._calib is None:
            fs = cv2.FileStorage(str(ROOT / self.stereo), cv2.FILE_STORAGE_READ)
            c = {k: fs.getNode(k).mat() for k in
                 ["K1", "D1", "K2", "D2", "R1", "R2", "P1", "P2", "Q", "T"]}
            c["size"] = (int(fs.getNode("image_width").real()), int(fs.getNode("image_height").real()))
            c["rms"] = fs.getNode("rms_stereo").real()
            fs.release()
            c["m1"] = cv2.initUndistortRectifyMap(c["K1"], c["D1"], c["R1"], c["P1"], c["size"], cv2.CV_32FC1)
            c["m2"] = cv2.initUndistortRectifyMap(c["K2"], c["D2"], c["R2"], c["P2"], c["size"], cv2.CV_32FC1)
            self._calib = c
        return self._calib

    def par(self, cid):
        L = cv2.imread(str(ROOT / self.session / "left" / f"{cid:06d}.png"))
        Rr = cv2.imread(str(ROOT / self.session / "right" / f"{cid:06d}.png"))
        if L is None or Rr is None:
            raise SystemExit(f"No encuentro el par {cid:06d} en {self.session}")
        return L, Rr

    def poses(self):
        pj = ROOT / self.result / "poses.json"
        if not pj.exists():
            print(f"{Y}No existe {pj}. Ejecuta antes el paso 9 (visual hull).{R0}")
            return None
        return json.load(open(pj))

    # ---------- 1. fotos originales
    def p_fotos(self):
        titulo("1. Fotos originales de un par estéreo")
        explica("""
Cada toma son DOS fotos al mismo tiempo: cámara izquierda y derecha.
El objeto aparece un poco desplazado entre ambas: ese desplazamiento
(disparidad) es lo que después se convierte en profundidad (Z = f·B/d).
""")
        cid = leer_ids("Número de vista (1-12)", 1)
        L, Rr = self.par(cid)
        mostrar_imagen(f"Par {cid:06d}: izquierda | derecha", np.hstack([L, Rr]))

    # ---------- 2. rectificación
    def p_rectificar(self):
        titulo("2. Rectificación: alinear las filas de las dos imágenes")
        c = self.calib()
        explica(f"""
Con la calibración (archivo {self.stereo}) se 'enderezan' las dos fotos para que
un mismo punto quede en la MISMA FILA en ambas. Así, para encontrar su pareja,
solo hay que buscar en horizontal (geometría epipolar).
Calibración: RMS {c['rms']:.2f} px · baseline {np.linalg.norm(c['T']):.1f} mm
Las líneas verdes son filas: el mismo detalle debe caer sobre la misma línea.
""")
        cid = leer_ids("Número de vista (1-12)", 1)
        L, Rr = self.par(cid)
        antes = np.hstack([L, Rr])
        Lr = cv2.remap(L, *c["m1"], cv2.INTER_LINEAR)
        Rrr = cv2.remap(Rr, *c["m2"], cv2.INTER_LINEAR)
        despues = np.hstack([Lr, Rrr])
        for img in (antes, despues):
            for y in range(0, img.shape[0], 60):
                cv2.line(img, (0, y), (img.shape[1], y), (0, 255, 0), 2)
        cv2.putText(antes, "ANTES (sin rectificar)", (30, 70), cv2.FONT_HERSHEY_SIMPLEX, 2, (0, 0, 255), 4)
        cv2.putText(despues, "DESPUES (rectificado)", (30, 70), cv2.FONT_HERSHEY_SIMPLEX, 2, (0, 0, 255), 4)
        mostrar_imagen("Rectificacion", np.vstack([antes, despues]))

    # ---------- 3. disparidad en vivo
    def p_disparidad(self):
        titulo("3. Mapa de disparidad (SGBM) calculado en vivo")
        explica("""
Para cada píxel de la izquierda, SGBM busca en la misma fila de la derecha el
bloque más parecido, y prefiere que los vecinos tengan disparidades parecidas
(superficie suave). Colores: rojo = cerca (mucha disparidad), azul = lejos,
negro = no se encontró pareja (zonas sin textura u ocultas para una cámara).
""")
        cid = leer_ids("Número de vista (1-12)", 1)
        c = self.calib()
        L, Rr = self.par(cid)
        s = 0.5
        Ls = cv2.resize(cv2.remap(L, *c["m1"], cv2.INTER_LINEAR), None, fx=s, fy=s, interpolation=cv2.INTER_AREA)
        Rs = cv2.resize(cv2.remap(Rr, *c["m2"], cv2.INTER_LINEAR), None, fx=s, fy=s, interpolation=cv2.INTER_AREA)
        bs = 7
        sgbm = cv2.StereoSGBM_create(0, 192, bs, P1=8 * 3 * bs * bs, P2=32 * 3 * bs * bs, disp12MaxDiff=1,
                                     uniquenessRatio=5, speckleWindowSize=100, speckleRange=2,
                                     mode=cv2.STEREO_SGBM_MODE_SGBM_3WAY)
        t0 = time.time()
        disp = sgbm.compute(Ls, Rs).astype(np.float32) / 16.0
        print(f"  SGBM: {Ls.shape[1]}x{Ls.shape[0]} px, 192 disparidades, {time.time() - t0:.2f} s")
        valid = disp > 0
        print(f"  píxeles con disparidad válida: {valid.mean() * 100:.1f} %")
        vis = np.zeros_like(Ls)
        if valid.any():
            lo, hi = np.percentile(disp[valid], [2, 98])
            n = np.clip((disp - lo) / max(hi - lo, 1e-3) * 255, 0, 255).astype(np.uint8)
            vis = cv2.applyColorMap(n, cv2.COLORMAP_TURBO)
            vis[~valid] = 0
        mostrar_imagen("Izquierda rectificada | disparidad", np.hstack([Ls, vis]))

    # ---------- 4. nube de una vista (una cara)
    def p_nube_vista(self):
        titulo("4. Nube de puntos de UNA vista (una cara del objeto)")
        explica("""
Cada píxel con disparidad válida se convierte en un punto 3D con la matriz Q:
[X Y Z W]ᵀ = Q·[u v d 1]ᵀ  →  (X/W, Y/W, Z/W).   El COLOR del punto es el color de
ese mismo píxel en la foto izquierda rectificada: por eso la nube ya tiene textura.
Solo se ve la cara que mira a la cámara: un escáner de una sola vista da una
'cáscara', no un objeto completo.
""")
        cid = leer_ids("Número de vista (1-12)", 1)
        out = ROOT / self.work / "clouds"
        ok = ejecutar([PY, "tools/reconstruct.py", self.session, self.stereo, "--ids", cid, "-o", out,
                       "--zmin", 250, "--zmax", 900, "--scale", 0.5, "--block", 7, "--uniqueness", 5,
                       "--min-conf", 0, "--object-only", "--fill-sat", 100])
        if not ok:
            return
        dimg = cv2.imread(str(out / "debug" / f"{cid:06d}_disparity.jpg"))
        if dimg is not None:
            mostrar_imagen("Disparidad usada (zonas oscuras = descartadas)", dimg)
        pc = o3d.io.read_point_cloud(str(out / f"{cid:06d}.ply"))
        print(f"  {len(pc.points)} puntos en la nube de la vista {cid}")
        ver([pc, o3d.geometry.TriangleMesh.create_coordinate_frame(30)],
            f"Nube de la vista {cid} (coordenadas de la camara)")

    def p_escena(self):
        titulo("4b. Nube SIN filtrar: toda la escena")
        explica("""
La misma vista pero sin quedarnos solo con el objeto: aparecen la base, la mesa y
el fondo. Sirve para ver por qué filtramos y de dónde sale el plano de apoyo
(RANSAC) que define el sistema de coordenadas de la mesa.
""")
        cid = leer_ids("Número de vista (1-12)", 1)
        out = ROOT / self.work / "scene"
        if ejecutar([PY, "tools/reconstruct.py", self.session, self.stereo, "--ids", cid, "-o", out,
                     "--zmin", 250, "--zmax", 1200, "--scale", 0.5]):
            pc = o3d.io.read_point_cloud(str(out / f"{cid:06d}.ply"))
            print(f"  {len(pc.points)} puntos")
            ver([pc], f"Escena completa, vista {cid}")

    # ---------- 5. siluetas
    def p_siluetas(self):
        titulo("5. Siluetas de las 12 vistas")
        explica("""
La silueta se obtiene por color (HSV): saturación > 100 (rosa fuerte) y brillo > 140
(quita el reflejo en la base). Luego se limpia con morfología, se toma la mancha
más grande y se rellenan sus huecos. Cada silueta define un CONO desde la cámara
dentro del cual tiene que estar el objeto.
""")
        c = self.calib()
        tiles = []
        for cid in self.ids:
            L, _ = self.par(cid)
            Lr = cv2.remap(L, *c["m1"], cv2.INTER_LINEAR)
            s = silhouette(Lr, 100, 140)
            v = Lr.copy(); v[s == 0] //= 4
            cnts, _ = cv2.findContours(s, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)
            cv2.drawContours(v, cnts, -1, (0, 255, 0), 4)
            v = cv2.resize(v, (480, 270))
            cv2.putText(v, f"{cid}  ~{self.angles[cid - 1]} grados", (10, 30),
                        cv2.FONT_HERSHEY_SIMPLEX, 0.8, (255, 255, 255), 2)
            tiles.append(v)
        grid = np.vstack([np.hstack(tiles[i:i + 4]) for i in range(0, 12, 4)])
        mostrar_imagen("Siluetas (contorno verde)", grid, ancho=1900)

    # ---------- 6. tallado progresivo
    def p_tallado(self):
        titulo("6. Visual hull: tallado de vóxeles vista por vista")
        explica("""
Empezamos con un bloque lleno de cubitos (vóxeles). Con cada vista, proyectamos
cada vóxel a la foto y BORRAMOS los que caen fuera de la silueta.
Mira cómo el bloque se va pareciendo al oso con cada vista que se agrega.
(Usa las poses ya ajustadas guardadas en poses.json.)
""")
        pj = self.poses()
        if pj is None:
            return
        c = self.calib()
        R = np.array(pj["R_cam_to_table"]); t = np.array(pj["t_cam_to_table"])
        poses = [[np.deg2rad(p["yaw_deg"]), p["cx_mm"], p["cy_mm"]] for p in pj["poses"]]
        ids = pj["ids"]
        sc = 0.25
        sils = []
        for cid in ids:
            L, _ = self.par(cid)
            s = silhouette(cv2.remap(L, *c["m1"], cv2.INTER_LINEAR), 100, 140)
            sils.append(cv2.resize(s, None, fx=sc, fy=sc, interpolation=cv2.INTER_NEAREST))
        hull = Hull(sils, c["P1"], R, t, (110, 110, 180), 3.0, sc)
        g = hull.grid
        col = lambda p: cv2.applyColorMap(((p[:, 2] / 180) * 255).clip(0, 255).astype(np.uint8)[:, None],
                                          cv2.COLORMAP_VIRIDIS)[:, 0, ::-1] / 255.0
        keep = np.ones(len(g), bool)
        pasos = [(f"bloque inicial: {len(g)} vóxeles de 3 mm", g, col(g))]
        for k, (pose, sil, cid) in enumerate(zip(poses, sils, ids)):
            idx = np.where(keep)[0]
            keep[idx] = hull.inside(g[idx], pose, sil)
            p = g[keep]
            pasos.append((f"+ vista {cid} (giro {np.rad2deg(pose[0]) % 360:.0f}°): "
                          f"quedan {keep.sum()} vóxeles ({keep.mean() * 100:.1f} %)", p, col(p)))
        print(f"  IoU medio con las siluetas: {hull.score(keep, poses):.3f}")
        progresivo(pasos, "Tallado del visual hull (ESPACIO = siguiente vista)")

    # ---------- 7. nube unida progresiva
    def p_union(self, por_vista=False):
        titulo("7. Cómo se forma la nube unida" + (" (color por vista)" if por_vista else ""))
        explica("""
Cada vista se mide en coordenadas de SU cámara. Con la pose de esa vista (giro θ y
centro c) se lleva al sistema del objeto:  X_obj = Rz(θ)ᵀ · (R·X_cam + t − c).
Al girar cada 'cara' a su lugar, las 12 cáscaras encajan y forman el objeto completo.
Se descartan puntos a más de 5 mm del hull (ruido y fondo).
""" + ("Cada color = una vista distinta: se ve qué parte aportó cada cámara." if por_vista else ""))
        d = ROOT / self.result / "stereo_views"
        files = sorted(d.glob("*.ply"))
        if not files:
            print(f"{Y}No hay nubes en {d}. Ejecuta antes el paso 9.{R0}")
            return
        cv_ = colores_vista(len(files))
        P, Cc, pasos = [], [], []
        for k, f in enumerate(files):
            pc = o3d.io.read_point_cloud(str(f))
            p = np.asarray(pc.points)
            c = np.tile(cv_[k], (len(p), 1)) if por_vista else np.asarray(pc.colors)
            P.append(p); Cc.append(c)
            pasos.append((f"+ vista {f.stem}: {len(p)} puntos  → total {sum(map(len, P))}",
                          np.vstack(P), np.vstack(Cc)))
        progresivo(pasos, "Formacion de la nube unida (ESPACIO = siguiente vista)")

    def p_alinear(self):
        titulo("7b. Antes y después de alinear")
        explica("""
Izquierda del menú: las 12 nubes tal como salen de la cámara (todas encimadas en el
mismo lugar, porque la cámara no se mueve: lo que gira es el objeto).
Después: las mismas nubes con su pose aplicada. Pulsa ESPACIO para pasar de una a otra.
""")
        crudas = sorted((ROOT / self.a.clouds).glob("*.ply"))
        alineadas = sorted((ROOT / self.result / "stereo_views").glob("*.ply"))
        if not crudas or not alineadas:
            print(f"{Y}Faltan nubes en {self.a.clouds} o {self.result}/stereo_views.{R0}")
            return
        cv_ = colores_vista(len(crudas))

        def junta(files, centrar):
            P, Cc = [], []
            for k, f in enumerate(files):
                p = np.asarray(o3d.io.read_point_cloud(str(f)).points)
                P.append(p); Cc.append(np.tile(cv_[k], (len(p), 1)))
            P = np.vstack(P)
            return (P - P.mean(0)) if centrar else P, np.vstack(Cc)

        a, ca = junta(crudas, True)
        b, cb = junta(alineadas, True)
        progresivo([("SIN alinear: las 12 vistas encimadas (coordenadas de cámara)", a, ca),
                    ("ALINEADAS con las poses del hull: forman el objeto", b, cb)],
                   "Antes / despues de alinear (ESPACIO)")

    # ---------- 8. resultados finales
    def p_final_nube(self):
        titulo("8a. Resultado: nube estéreo unida")
        f = ROOT / self.result / "stereo_merged.ply"
        pc = o3d.io.read_point_cloud(str(f))
        print(f"  {f.relative_to(ROOT)}: {len(pc.points)} puntos medidos (submuestreados a 1 mm)")
        ver([pc], "Nube estereo unida")

    def p_final_malla(self):
        titulo("8b. Resultado: malla 3D con color")
        explica("""
Marching cubes convierte el volumen de vóxeles en triángulos; el suavizado de Taubin
quita los escalones sin encoger la malla. Cada vértice toma el color de la foto cuya
cámara lo ve más de frente (mayor producto punto normal·dirección de vista).
""")
        f = ROOT / self.result / "mesh.ply"
        m = o3d.io.read_triangle_mesh(str(f)); m.compute_vertex_normals()
        print(f"  {f.relative_to(ROOT)}: {len(m.vertices)} vértices, {len(m.triangles)} triángulos")
        ver([m], "Malla final")

    def p_final_wire(self):
        titulo("8c. Malla en alambre (triángulos)")
        m = o3d.io.read_triangle_mesh(str(ROOT / self.result / "mesh.ply"))
        ls = o3d.geometry.LineSet.create_from_triangle_mesh(m)
        ls.paint_uniform_color([0.2, 0.2, 0.2])
        ver([ls], "Malla en alambre")

    def p_final_comparar(self):
        titulo("8d. Nube estéreo sobre la malla (¿coinciden?)")
        explica("""
Malla en gris y nube medida en color. Si la nube 'cubre' la malla, las dos fuentes
(siluetas y estéreo) están de acuerdo. Las zonas donde la nube se hunde bajo la malla
son concavidades que el visual hull no puede representar.
""")
        m = o3d.io.read_triangle_mesh(str(ROOT / self.result / "mesh.ply"))
        m.compute_vertex_normals(); m.paint_uniform_color([0.75, 0.75, 0.75])
        pc = o3d.io.read_point_cloud(str(ROOT / self.result / "stereo_merged.ply"))
        d = np.asarray(pc.compute_point_cloud_distance(o3d.geometry.PointCloud(m.vertices)))
        print(f"  distancia nube→malla: mediana {np.median(d):.2f} mm, p90 {np.percentile(d, 90):.2f} mm")
        ver([m, pc], "Nube (color) sobre malla (gris)")

    # ---------- 9. pipeline completo por comandos
    def p_calibrar(self):
        titulo("A. Calibración estéreo")
        explica("Lee las esquinas del tablero de la sesión de calibración y calcula K, D, R, T, Q.")
        ejecutar([PY, "tools/stereo_calibrate.py", self.a.calib_session,
                  "-o", Path(self.work) / "stereo.yml", "--max-error", 1.0])
        print(f"{D}(Se guardó en {self.work}/stereo.yml; la demo sigue usando {self.stereo}){R0}")

    def p_nubes_todas(self):
        titulo("B. Nubes de las 12 vistas + nube de escena")
        ejecutar([PY, "tools/reconstruct.py", self.session, self.stereo, "--ids", *self.ids,
                  "-o", self.a.clouds, "--zmin", 250, "--zmax", 900, "--scale", 0.5, "--block", 7,
                  "--uniqueness", 5, "--min-conf", 0, "--object-only", "--fill-sat", 100])
        ejecutar([PY, "tools/reconstruct.py", self.session, self.stereo, "--ids", 1,
                  "-o", self.a.scene, "--zmin", 250, "--zmax", 1200, "--scale", 0.5])

    def p_hull(self):
        titulo("C. Visual hull + base giratoria + anclaje estéreo (3-4 min)")
        explica("""
Afina el giro de cada vista maximizando el IoU con las siluetas, prueba ambos
sentidos de giro, aplica el modelo de base giratoria, ancla la profundidad con el
estéreo, talla a 1.5 mm, genera la malla y une las nubes.
""")
        if input(f"Sobrescribir {self.result}? (s/N): ").strip().lower() != "s":
            print("Cancelado."); return
        ejecutar([PY, "tools/visual_hull.py", self.session, self.stereo, "--ids", *self.ids,
                  "--angles", *self.angles, "--clouds", self.a.clouds,
                  "--scene", Path(self.a.scene) / "000001.ply",
                  "--extent", 110, 110, 180, "--sat", 100, "--val", 140,
                  "--turntable", "--stereo-anchor", "-o", self.result])

    # ---------- menú
    def menu(self):
        ops = [
            ("Ver fotos de un par", self.p_fotos),
            ("Ver rectificación (antes / después)", self.p_rectificar),
            ("Calcular mapa de disparidad en vivo", self.p_disparidad),
            ("Generar y ver la nube de UNA vista (una cara)", self.p_nube_vista),
            ("Ver la nube de una vista SIN filtrar (escena)", self.p_escena),
            ("Ver las siluetas de las 12 vistas", self.p_siluetas),
            ("Tallado del visual hull, vista por vista", self.p_tallado),
            ("Formación de la nube unida (color real)", lambda: self.p_union(False)),
            ("Formación de la nube unida (un color por vista)", lambda: self.p_union(True)),
            ("Antes / después de alinear las vistas", self.p_alinear),
            ("RESULTADO: nube estéreo unida", self.p_final_nube),
            ("RESULTADO: malla 3D con color", self.p_final_malla),
            ("RESULTADO: malla en alambre", self.p_final_wire),
            ("RESULTADO: nube sobre malla (comparación)", self.p_final_comparar),
            ("[pipeline] A. Calibrar", self.p_calibrar),
            ("[pipeline] B. Nubes de las 12 vistas", self.p_nubes_todas),
            ("[pipeline] C. Visual hull completo (3-4 min)", self.p_hull),
        ]
        while True:
            titulo("STEREO SCANNER — demostración paso a paso")
            print(f"  {D}sesión {self.session} · calibración {self.stereo} · resultado {self.result}{R0}\n")
            secciones = {0: "Del par de fotos a la profundidad", 5: "De las vistas al objeto completo",
                         10: "Resultado final", 14: "Ejecutar el pipeline por comandos"}
            for i, (txt, _) in enumerate(ops):
                if i in secciones:
                    print(f"\n  {B}{secciones[i]}{R0}")
                print(f"   {C}{i + 1:2d}{R0}. {txt}")
            print(f"\n   {C} 0{R0}. Salir")
            s = input(f"\n{B}Elige una opción: {R0}").strip()
            if s in ("0", "q", "salir"):
                break
            if s.isdigit() and 1 <= int(s) <= len(ops):
                try:
                    ops[int(s) - 1][1]()
                except KeyboardInterrupt:
                    print("\n(interrumpido)")
                except SystemExit as e:
                    print(f"{Y}{e}{R0}")
            else:
                print(f"{Y}Opción no válida{R0}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--session", type=Path, default=Path("data/oso3"))
    ap.add_argument("--stereo", type=Path, default=Path("output/stereo_oso3.yml"))
    ap.add_argument("--result", type=Path, default=Path("output/oso3_hull"))
    ap.add_argument("--clouds", type=Path, default=Path("output/oso3/clouds"))
    ap.add_argument("--scene", type=Path, default=Path("output/oso3/scene"))
    ap.add_argument("--calib-session", type=Path,
                    default=Path("data/oso2/calibration/session_20261216-213953"))
    ap.add_argument("--work", type=Path, default=Path("output/demo"),
                    help="carpeta para lo que se genera en vivo (no toca los resultados)")
    Demo(ap.parse_args()).menu()


if __name__ == "__main__":
    main()
