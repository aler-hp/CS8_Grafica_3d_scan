"""Reconstrucción completa por siluetas (visual hull / shape-from-silhouette).

Pensado para objetos con poca textura (el estéreo no encuentra correspondencias)
pero con un color que se separa bien del fondo. Cámaras fijas; el objeto se gira
sobre la mesa entre tomas.

  1. Plano de la mesa (RANSAC sobre una nube de escena del estéreo) -> marco de mesa.
  2. Silueta del objeto en cada imagen izquierda rectificada (saturación HSV).
  3. Pose del objeto en cada vista = giro alrededor de la vertical + posición en la
     mesa. El giro inicial viene de --angles; la posición inicial, de la nube
     estéreo de esa vista. Luego se afinan maximizando la coincidencia (IoU)
     entre el modelo proyectado y las siluetas.
  4. Tallado de vóxeles, malla por marching cubes, color tomado de la vista más
     frontal a cada vértice.

Uso:
  python tools/visual_hull.py data/captures output/stereo.yml \
      --ids 2 3 4 5 6 7 8 9 10 11 12 13 \
      --angles 0 75 35 110 150 175 185 215 260 290 330 350 \
      --clouds output/oso_full/clouds --scene output/oso_full/scene/000002.ply \
      -o output/oso_hull --show
"""
import argparse
import json
from pathlib import Path

import cv2
import numpy as np
import open3d as o3d
from scipy.ndimage import distance_transform_edt, gaussian_filter
from skimage import measure


def read_stereo(path):
    fs = cv2.FileStorage(str(path), cv2.FILE_STORAGE_READ)
    d = {k: fs.getNode(k).mat() for k in ["K1", "D1", "R1", "P1"]}
    d["size"] = (int(fs.getNode("image_width").real()), int(fs.getNode("image_height").real()))
    fs.release()
    return d


def silhouette(img, sat_min, val_min=0):
    hsv = cv2.cvtColor(img, cv2.COLOR_BGR2HSV)
    m = ((hsv[:, :, 1] > sat_min) & (hsv[:, :, 2] > val_min)).astype(np.uint8)
    m = cv2.morphologyEx(m, cv2.MORPH_OPEN, np.ones((5, 5), np.uint8))
    m = cv2.morphologyEx(m, cv2.MORPH_CLOSE, np.ones((15, 15), np.uint8))
    n, lab, stats, _ = cv2.connectedComponentsWithStats(m)
    if n <= 1:
        return m
    big = 1 + np.argmax(stats[1:, cv2.CC_STAT_AREA])
    m = (lab == big).astype(np.uint8)
    # rellenar huecos interiores (letras y marcas blancas)
    cnts, _ = cv2.findContours(m, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)
    out = np.zeros_like(m)
    cv2.drawContours(out, cnts, -1, 1, cv2.FILLED)
    return out


def find_support_plane(scene_path, obj_pts, plane_dist=4.0, max_planes=6, log=print):
    """Plano horizontal sobre el que descansa el objeto (mesa o base giratoria).

    Extrae varios planos con RANSAC y descarta los que no son horizontales
    (paredes, pantallas: su normal apunta hacia la cámara). En la cámara, "abajo"
    es +y, así que un plano horizontal tiene |n_y| grande. Entre los horizontales
    elige el que queda justo debajo del objeto.
    Devuelve (n, d) con n apuntando hacia el objeto: altura = n·X + d.
    """
    sc = o3d.io.read_point_cloud(str(scene_path)).voxel_down_sample(2.0)
    best = None
    for _ in range(max_planes):
        if len(sc.points) < 200:
            break
        (a, b, c, d), inl = sc.segment_plane(plane_dist, 3, 3000)
        sc_in = sc.select_by_index(inl)
        sc = sc.select_by_index(inl, invert=True)
        n = np.array([a, b, c]); k = np.linalg.norm(n); n, d = n / k, d / k
        h = obj_pts @ n + d
        if np.median(h) < 0:
            n, d, h = -n, -d, -h
        horizontal = abs(n[1]) > 0.6
        base = np.percentile(h, 2)
        log(f"  plano normal={n.round(2)} puntos={len(inl)} horizontal={horizontal} "
            f"objeto a {base:.0f} mm")
        if horizontal and base > -15 and (best is None or base < best[2]):
            best = (n, d, base)
    if best is None:
        raise SystemExit("No se encontró un plano horizontal bajo el objeto en la nube de escena.")
    log(f"  plano de apoyo elegido: objeto empieza a {best[2]:.0f} mm")
    return best[0], best[1]


def table_frame(scene_path, obj_pts, plane_dist=4.0):
    """Devuelve (R, t) que llevan puntos de cámara a coordenadas de la mesa."""
    n, d = find_support_plane(scene_path, obj_pts, plane_dist)
    z = n  # "arriba": desde el plano hacia el objeto
    x = np.array([1.0, 0, 0]) - z[0] * z; x /= np.linalg.norm(x)
    y = np.cross(z, x)
    R = np.stack([x, y, z])
    c0 = obj_pts.mean(0); c0 = c0 - (c0 @ n + d) * n
    return R, -R @ c0          # X_mesa = R X_cam + t


def rot_z(a):
    c, s = np.cos(a), np.sin(a)
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1.0]])


class Hull:
    def __init__(self, sils, P, R, t, extent, voxel, scale):
        self.sils = sils                    # siluetas a escala reducida
        self.P = P.copy(); self.P[:2] *= scale
        self.R, self.t = R, t
        h, w = sils[0].shape
        self.hw = (h, w)
        hx, hy, hz = extent
        xs = np.arange(-hx, hx, voxel); ys = np.arange(-hy, hy, voxel); zs = np.arange(0, hz, voxel)
        self.shape = (len(xs), len(ys), len(zs))
        g = np.stack(np.meshgrid(xs, ys, zs, indexing="ij"), -1).reshape(-1, 3)
        self.grid, self.axes, self.voxel = g, (xs, ys, zs), voxel

    def project(self, pts_obj, pose):
        yaw, cx, cy = pose
        Xt = pts_obj @ rot_z(yaw).T + np.array([cx, cy, 0.0])
        Xc = (Xt - self.t) @ self.R               # R^T (Xt - t)
        uvw = Xc @ self.P[:, :3].T + self.P[:, 3]
        z = uvw[:, 2]
        u = uvw[:, 0] / z; v = uvw[:, 1] / z
        return u, v, z

    def inside(self, pts, pose, sil):
        u, v, z = self.project(pts, pose)
        h, w = self.hw
        ui = np.round(u).astype(int); vi = np.round(v).astype(int)
        ok = (z > 0) & (ui >= 0) & (ui < w) & (vi >= 0) & (vi < h)
        res = np.zeros(len(pts), bool)
        res[ok] = sil[vi[ok], ui[ok]] > 0
        return res

    def carve(self, poses, skip=None):
        keep = np.ones(len(self.grid), bool)
        for i, (pose, sil) in enumerate(zip(poses, self.sils)):
            if i == skip:
                continue
            idx = np.where(keep)[0]
            keep[idx] = self.inside(self.grid[idx], pose, sil)
        return keep

    def iou(self, pts, pose, sil):
        u, v, z = self.project(pts, pose)
        h, w = self.hw
        img = np.zeros((h, w), np.uint8)
        ui = np.round(u).astype(int); vi = np.round(v).astype(int)
        ok = (ui >= 0) & (ui < w) & (vi >= 0) & (vi < h)
        img[vi[ok], ui[ok]] = 1
        img = cv2.morphologyEx(img, cv2.MORPH_CLOSE, np.ones((5, 5), np.uint8))
        inter = np.logical_and(img, sil).sum(); union = np.logical_or(img, sil).sum()
        return inter / max(union, 1)

    def score(self, keep, poses):
        pts = self.grid[keep]
        if len(pts) == 0:
            return 0.0
        return float(np.mean([self.iou(pts, p, s) for p, s in zip(poses, self.sils)]))


def refine(hull, poses, rounds, log=print):
    poses = [list(p) for p in poses]
    best = hull.score(hull.carve(poses), poses)
    log(f"  IoU medio inicial: {best:.3f}")
    steps = [(np.deg2rad(8), 6.0), (np.deg2rad(4), 3.0), (np.deg2rad(2), 1.5)]
    for r in range(rounds):
        dyaw, dxy = steps[min(r, len(steps) - 1)]
        for i in range(len(poses)):
            for k, delta in ((0, dyaw), (1, dxy), (2, dxy)):
                if i == 0 and k == 0:
                    continue        # la vista 0 fija la orientación del modelo
                for sgn in (+1, -1):
                    while True:
                        trial = [p[:] for p in poses]
                        trial[i][k] += sgn * delta
                        s = hull.score(hull.carve(trial), trial)
                        if s > best + 1e-4:
                            best, poses = s, trial
                        else:
                            break
        log(f"  ronda {r + 1}: IoU medio {best:.3f}")
    return poses, best


# --- modelo de base giratoria -------------------------------------------------
# El objeto gira un ángulo yaw alrededor de un eje vertical fijo a=(ax, ay) de la
# mesa; su centro está a un desplazamiento o=(ox, oy) del eje (en la vista 0).
#   X_mesa = a + Rz(yaw) (o + X_obj)  ->  pose = (yaw, a + Rz(yaw) o)
# Parámetros: theta = [ax, ay, ox, oy, yaw_1 ... yaw_{n-1}]  (yaw_0 = 0)

def tt_poses(theta, n):
    a, o = np.array(theta[0:2]), np.array(theta[2:4])
    yaws = [0.0] + list(theta[4:4 + n - 1])
    return [[y, *(a + rot_z(y)[:2, :2] @ o)] for y in yaws]


def tt_fit(poses):
    """Ajusta eje y desplazamiento (mínimos cuadrados) a poses libres."""
    A, b = [], []
    for yaw, cx, cy in poses:
        Rz = rot_z(yaw)[:2, :2]
        A.append(np.hstack([np.eye(2), Rz])); b.append([cx, cy])
    sol = np.linalg.lstsq(np.vstack(A), np.concatenate(b), rcond=None)[0]
    yaw0 = poses[0][0]
    return list(sol) + [p[0] - yaw0 for p in poses[1:]]


def refine_tt(hull, theta, n, rounds, log=print):
    theta = list(theta)
    score = lambda th: hull.score(hull.carve(tt_poses(th, n)), tt_poses(th, n))
    best = score(theta)
    log(f"  IoU medio inicial: {best:.3f}")
    steps = [(np.deg2rad(4), 4.0), (np.deg2rad(2), 2.0), (np.deg2rad(1), 1.0)]
    for r in range(rounds):
        dyaw, dxy = steps[min(r, len(steps) - 1)]
        for k in range(len(theta)):
            delta = dxy if k < 4 else dyaw
            for sgn in (+1, -1):
                while True:
                    trial = theta[:]; trial[k] += sgn * delta
                    sc = score(trial)
                    if sc > best + 1e-4:
                        best, theta = sc, trial
                    else:
                        break
        log(f"  ronda {r + 1}: IoU medio {best:.3f}")
    return theta, best


# --- anclaje estéreo ------------------------------------------------------------
# Las siluetas casi no fijan la distancia del objeto a la cámara: un objeto un poco
# más cerca y más chico proyecta casi igual (el IoU apenas cambia). La profundidad
# estéreo sí la fija. Se busca un desplazamiento común d de todos los centros (en la
# mesa) que minimice la distancia de las nubes estéreo a la superficie del hull,
# sin bajar el IoU más de `max_drop`.

def stereo_fit(hull, poses, clouds_table):
    keep = hull.carve(poses)
    occ = keep.reshape(hull.shape)
    sd = distance_transform_edt(~occ) * hull.voxel - distance_transform_edt(occ) * hull.voxel
    xs, ys, zs = hull.axes
    meds = []
    for (yaw, cx, cy), X in zip(poses, clouds_table):
        Xo = (X - [cx, cy, 0]) @ rot_z(yaw)
        idx = [np.clip(((Xo[:, k] - ax[0]) / hull.voxel).astype(int), 0, n - 1)
               for k, (ax, n) in enumerate(zip((xs, ys, zs), hull.shape))]
        meds.append(np.median(np.abs(sd[idx[0], idx[1], idx[2]])))
    return hull.score(keep, poses), float(np.mean(meds))


def stereo_anchor(hull, poses, clouds_table, max_drop=0.01, log=print):
    shift = lambda d: [[p[0], p[1] + d[0], p[2] + d[1]] for p in poses]
    iou0, dist0 = stereo_fit(hull, poses, clouds_table)
    log(f"  sin anclaje: IoU {iou0:.3f}, distancia estéreo-hull {dist0:.1f} mm")
    best_d, best = np.zeros(2), (iou0, dist0)
    for step, span in ((10.0, 50.0), (4.0, 12.0), (1.5, 4.5)):
        center = best_d.copy()
        for dx in np.arange(-span, span + 1e-6, step):
            for dy in np.arange(-span, span + 1e-6, step):
                d = center + [dx, dy]
                iou, dist = stereo_fit(hull, shift(d), clouds_table)
                if iou >= iou0 - max_drop and dist < best[1]:
                    best_d, best = d, (iou, dist)
    log(f"  con anclaje: centros desplazados ({best_d[0]:+.1f}, {best_d[1]:+.1f}) mm -> "
        f"IoU {best[0]:.3f}, distancia estéreo-hull {best[1]:.1f} mm")
    return shift(best_d)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("captures", type=Path)
    ap.add_argument("stereo", type=Path)
    ap.add_argument("--ids", type=int, nargs="+", required=True)
    ap.add_argument("--angles", type=float, nargs="+", required=True,
                    help="giro aproximado de cada vista (grados, la primera 0)")
    ap.add_argument("--clouds", type=Path, required=True,
                    help="carpeta con <id>.ply del objeto (reconstruct.py --object-only)")
    ap.add_argument("--scene", type=Path, required=True, help="nube con la mesa visible")
    ap.add_argument("-o", "--output", type=Path, required=True)
    ap.add_argument("--sat", type=int, default=60, help="saturación mínima del objeto")
    ap.add_argument("--val", type=int, default=0,
                    help="brillo mínimo del objeto (sirve para quitar reflejos en bases brillantes)")
    ap.add_argument("--extent", type=float, nargs=3, default=[100, 100, 170],
                    help="semiancho x, semiancho y, altura de la caja de vóxeles (mm)")
    ap.add_argument("--voxel", type=float, default=3.0, help="mm para afinar poses")
    ap.add_argument("--final-voxel", type=float, default=1.5, help="mm para la malla final")
    ap.add_argument("--scale", type=float, default=0.25, help="escala de siluetas al afinar")
    ap.add_argument("--rounds", type=int, default=3)
    ap.add_argument("--turntable", action="store_true",
                    help="restringe las poses a un giro alrededor de un eje fijo (base giratoria)")
    ap.add_argument("--stereo-anchor", action="store_true",
                    help="fija la profundidad del objeto con las nubes estéreo (recomendado si "
                         "el objeto tiene textura)")
    ap.add_argument("--hull-margin", type=float, default=5.0,
                    help="mm: al unir las nubes estéreo, descarta puntos más lejos que esto del hull")
    ap.add_argument("--show", action="store_true")
    args = ap.parse_args()
    if len(args.angles) != len(args.ids):
        raise SystemExit("--angles debe tener un valor por cada --ids")

    st = read_stereo(args.stereo)
    m1 = cv2.initUndistortRectifyMap(st["K1"], st["D1"], st["R1"], st["P1"], st["size"], cv2.CV_32FC1)
    imgs, sils_full, clouds, cloud_cols = [], [], [], []
    for cid in args.ids:
        L = cv2.imread(str(args.captures / "left" / f"{cid:06d}.png"))
        Lr = cv2.remap(L, *m1, cv2.INTER_LINEAR)
        imgs.append(Lr); sils_full.append(silhouette(Lr, args.sat, args.val))
        pc = o3d.io.read_point_cloud(str(args.clouds / f"{cid:06d}.ply"))
        clouds.append(np.asarray(pc.points)); cloud_cols.append(np.asarray(pc.colors))

    out = args.output; (out / "debug").mkdir(parents=True, exist_ok=True)
    for cid, im, s in zip(args.ids, imgs, sils_full):
        vis = im.copy(); vis[s == 0] //= 4
        cv2.imwrite(str(out / "debug" / f"{cid:06d}_silueta.jpg"), cv2.resize(vis, None, fx=0.4, fy=0.4))

    R, t = table_frame(args.scene, clouds[0])
    # posición inicial: centroide de la nube estéreo de cada vista (en la mesa)
    centers = [(c @ R.T + t)[:, :2].mean(0) for c in clouds]

    def run(sign, scale, voxel, poses=None, rounds=args.rounds):
        sils = [cv2.resize(s, None, fx=scale, fy=scale, interpolation=cv2.INTER_NEAREST) for s in sils_full]
        hull = Hull(sils, st["P1"], R, t, args.extent, voxel, scale)
        if poses is None:
            poses = [[sign * np.deg2rad(a), cx, cy] for a, (cx, cy) in zip(args.angles, centers)]
        return hull, *refine(hull, poses, rounds)

    print("Afinando poses (sentido de giro +)")
    _, poses_p, s_p = run(+1, args.scale, args.voxel)
    print("Afinando poses (sentido de giro -)")
    _, poses_m, s_m = run(-1, args.scale, args.voxel)
    poses = poses_p if s_p >= s_m else poses_m
    print(f"Sentido elegido: {'+' if s_p >= s_m else '-'}  (IoU {s_p:.3f} vs {s_m:.3f})")

    if args.turntable:
        n = len(poses)
        theta = tt_fit(poses)
        print(f"Modelo de base giratoria: eje ({theta[0]:+.1f}, {theta[1]:+.1f}) mm, "
              f"objeto a {np.hypot(theta[2], theta[3]):.1f} mm del eje")
        for scale, voxel, rounds in ((args.scale, args.voxel, args.rounds), (0.5, 2.0, 1)):
            sils = [cv2.resize(x, None, fx=scale, fy=scale, interpolation=cv2.INTER_NEAREST)
                    for x in sils_full]
            theta, s = refine_tt(Hull(sils, st["P1"], R, t, args.extent, voxel, scale), theta, n, rounds)
        poses = tt_poses(theta, n)
        print(f"  eje final ({theta[0]:+.1f}, {theta[1]:+.1f}) mm, "
              f"objeto a {np.hypot(theta[2], theta[3]):.1f} mm del eje")
    else:
        print("Ajuste fino a mayor resolución")
        hull, poses, s = run(None, 0.5, 2.0, poses, rounds=1)
    for cid, (yaw, cx, cy) in zip(args.ids, poses):
        print(f"  {cid:06d}: giro {np.rad2deg(yaw) % 360:6.1f}°  centro ({cx:+.1f}, {cy:+.1f}) mm")

    if args.stereo_anchor:
        print("Anclaje de profundidad con las nubes estéreo")
        ct = [np.asarray(o3d.geometry.PointCloud(o3d.utility.Vector3dVector(c))
                         .voxel_down_sample(3.0).points) @ R.T + t for c in clouds]
        sils = [cv2.resize(x, None, fx=0.25, fy=0.25, interpolation=cv2.INTER_NEAREST) for x in sils_full]
        poses = stereo_anchor(Hull(sils, st["P1"], R, t, args.extent, 2.5, 0.25), poses, ct)
        sils = [cv2.resize(x, None, fx=0.5, fy=0.5, interpolation=cv2.INTER_NEAREST) for x in sils_full]
        h2 = Hull(sils, st["P1"], R, t, args.extent, 2.0, 0.5)
        s = h2.score(h2.carve(poses), poses)

    # tallado final a resolución completa
    final = Hull(sils_full, st["P1"], R, t, args.extent, args.final_voxel, 1.0)
    keep = final.carve(poses).reshape(final.shape)
    vol = gaussian_filter(np.pad(keep.astype(np.float32), 1), 0.8)
    verts, faces, normals, _ = measure.marching_cubes(vol, 0.5)
    xs, ys, zs = final.axes
    verts = (verts - 1) * args.final_voxel + np.array([xs[0], ys[0], zs[0]])

    # color: vista con la cámara más de frente a la normal del vértice
    if np.mean(np.sum(normals * (verts - verts.mean(0)), axis=1)) < 0:
        normals = -normals  # que apunten hacia afuera
    cols = np.zeros((len(verts), 3)); best = np.full(len(verts), -np.inf)
    for (pose, im) in zip(poses, imgs):
        yaw, cx, cy = pose
        Xt = verts @ rot_z(yaw).T + np.array([cx, cy, 0.0])
        view = t - Xt  # centro de cámara en coordenadas de mesa = R*0 + t
        view /= np.linalg.norm(view, axis=1, keepdims=True)
        nt = normals @ rot_z(yaw).T
        facing = np.sum(nt * view, axis=1)
        u, v, z = final.project(verts, pose)
        h, w = im.shape[:2]
        ui = np.clip(np.round(u).astype(int), 0, w - 1); vi = np.clip(np.round(v).astype(int), 0, h - 1)
        upd = facing > best
        cols[upd] = im[vi[upd], ui[upd], ::-1] / 255.0
        best[upd] = facing[upd]

    mesh = o3d.geometry.TriangleMesh(o3d.utility.Vector3dVector(verts),
                                     o3d.utility.Vector3iVector(faces[:, ::-1].copy()))
    mesh.vertex_colors = o3d.utility.Vector3dVector(cols)
    mesh = mesh.filter_smooth_taubin(10)
    mesh.compute_vertex_normals()
    o3d.io.write_triangle_mesh(str(out / "mesh.ply"), mesh)
    pc = o3d.geometry.PointCloud(mesh.vertices); pc.colors = mesh.vertex_colors
    o3d.io.write_point_cloud(str(out / "hull_points.ply"), pc)
    ext = verts.max(0) - verts.min(0)
    print(f"IoU medio final: {s:.3f}   tamaño {ext.round(0)} mm   {len(verts)} vértices")

    # --- unión de las nubes estéreo con las poses del hull ---
    # cámara -> mesa: Xt = R Xc + t ; mesa -> objeto: Xo = Rz(yaw)^T (Xt - [cx, cy, 0])
    surf = o3d.geometry.PointCloud(mesh.vertices)
    (out / "stereo_views").mkdir(exist_ok=True)
    all_p, all_c = [], []
    print("Unión de nubes estéreo (alineadas con las poses del hull):")
    for cid, pose, P, C in zip(args.ids, poses, clouds, cloud_cols):
        yaw, cx, cy = pose
        Xo = ((P @ R.T + t) - np.array([cx, cy, 0.0])) @ rot_z(yaw)
        pc = o3d.geometry.PointCloud(o3d.utility.Vector3dVector(Xo))
        pc.colors = o3d.utility.Vector3dVector(C)
        dist = np.asarray(pc.compute_point_cloud_distance(surf))
        ok = dist < args.hull_margin
        pc = pc.select_by_index(np.where(ok)[0])
        o3d.io.write_point_cloud(str(out / "stereo_views" / f"{cid:06d}.ply"), pc)
        all_p.append(np.asarray(pc.points)); all_c.append(np.asarray(pc.colors))
        print(f"  {cid:06d}: {ok.sum():6d}/{len(ok)} puntos a < {args.hull_margin:.0f} mm del hull, "
              f"distancia mediana {np.median(dist[ok]):.2f} mm")
    merged = o3d.geometry.PointCloud(o3d.utility.Vector3dVector(np.vstack(all_p)))
    merged.colors = o3d.utility.Vector3dVector(np.vstack(all_c))
    merged = merged.voxel_down_sample(1.0)
    merged, _ = merged.remove_statistical_outlier(20, 2.0)
    o3d.io.write_point_cloud(str(out / "stereo_merged.ply"), merged)
    d_all = np.asarray(merged.compute_point_cloud_distance(surf))
    print(f"  nube unida: {len(merged.points)} puntos, distancia al hull mediana "
          f"{np.median(d_all):.2f} mm, p90 {np.percentile(d_all, 90):.2f} mm")

    json.dump({"ids": args.ids,
               "poses": [{"id": c, "yaw_deg": float(np.rad2deg(p[0]) % 360), "cx_mm": float(p[1]),
                          "cy_mm": float(p[2])} for c, p in zip(args.ids, poses)],
               "R_cam_to_table": R.tolist(), "t_cam_to_table": t.tolist(), "iou": s},
              open(out / "poses.json", "w"), indent=2)
    print(f"Guardado en {out}/ (mesh.ply, hull_points.ply, stereo_merged.ply, stereo_views/, "
          f"poses.json, debug/*_silueta.jpg)")
    if args.show:
        o3d.visualization.draw_geometries([merged], window_name="nube estéreo unida")
        o3d.visualization.draw_geometries([mesh], window_name="oso", mesh_show_back_face=True)


if __name__ == "__main__":
    main()
