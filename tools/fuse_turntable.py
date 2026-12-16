"""Fusión de vistas de un objeto que se gira sobre una mesa con las cámaras fijas.

Como la cámara y la mesa no se mueven, entre dos vistas el objeto solo cambia
por un giro alrededor de la vertical y un desplazamiento sobre la mesa
(3 grados de libertad). Eso hace el registro mucho más robusto que un ICP
genérico de 6 grados de libertad, sobre todo con nubes pobres o suavizadas.

Pasos:
  1. plano de la mesa (RANSAC) a partir de una nube de escena (con mesa)
  2. cada vista se pasa a coordenadas de la mesa (z = altura sobre la mesa)
  3. registro secuencial: búsqueda de giro en 360° + ICP 2D (giro, tx, ty)
     contra el modelo acumulado
  4. limpieza, normales hacia afuera del eje vertical y malla de Poisson

Uso:
  python tools/fuse_turntable.py output/oso_full/clouds/*.ply \
      --scene output/oso_full/scene/000002.ply -o output/oso_full --show
"""
import argparse
from pathlib import Path

import numpy as np
import open3d as o3d
from scipy.spatial import cKDTree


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


def table_frame(scene_path, first_obj, plane_dist=4.0):
    """Devuelve (R, t) que llevan puntos de cámara a coordenadas de la mesa."""
    n, d = find_support_plane(scene_path, first_obj, plane_dist)
    z = n  # "arriba": desde el plano hacia el objeto
    x = np.array([1.0, 0, 0]) - z[0] * z; x /= np.linalg.norm(x)
    y = np.cross(z, x)
    R = np.stack([x, y, z])
    c0 = first_obj.mean(0); c0 = c0 - (c0 @ n + d) * n
    return R, -R @ c0          # X_mesa = R X_cam + t


def clean(pts, cols, voxel):
    pc = o3d.geometry.PointCloud(o3d.utility.Vector3dVector(pts))
    pc.colors = o3d.utility.Vector3dVector(cols)
    pc = pc.voxel_down_sample(voxel)
    pc, _ = pc.remove_statistical_outlier(20, 2.0)
    lab = np.array(pc.cluster_dbscan(eps=voxel * 4, min_points=10))
    if lab.max() >= 0:
        pc = pc.select_by_index(np.where(lab == np.bincount(lab[lab >= 0]).argmax())[0])
    return np.asarray(pc.points), np.asarray(pc.colors)


def rot_z(a):
    c, s = np.cos(a), np.sin(a)
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1.0]])


def icp_2d(src, tree, dst, yaw, txy, iters=30, max_d=8.0):
    """ICP restringido a giro en z + traslación en xy."""
    for _ in range(iters):
        p = src @ rot_z(yaw).T; p[:, :2] += txy
        dist, idx = tree.query(p, distance_upper_bound=max_d)
        ok = np.isfinite(dist)
        if ok.sum() < 30:
            break
        A, B = p[ok, :2], dst[idx[ok], :2]
        ma, mb = A.mean(0), B.mean(0)
        H = (A - ma).T @ (B - mb)
        da = np.arctan2(H[0, 1] - H[1, 0], H[0, 0] + H[1, 1])
        yaw += da
        Rd = rot_z(da)[:2, :2]
        txy = Rd @ txy + (mb - Rd @ ma)
        if abs(da) < 1e-4:
            break
    p = src @ rot_z(yaw).T; p[:, :2] += txy
    dist, _ = tree.query(p)
    fit = float((dist < 3.0).mean())
    rmse = float(np.sqrt(np.mean(dist[dist < 3.0] ** 2))) if fit > 0 else np.inf
    return yaw, txy, fit, rmse


def register(src, model, step_deg, center_deg=None, window_deg=180.0):
    tree = cKDTree(model)
    best = None
    c = 0.0 if center_deg is None else center_deg
    w = 180.0 if center_deg is None else window_deg
    for a0 in np.deg2rad(c + np.arange(-w, w + 1e-6, step_deg)):
        p = src @ rot_z(a0).T
        txy = model[:, :2].mean(0) - p[:, :2].mean(0)
        r = icp_2d(src, tree, model, a0, txy)
        if best is None or r[2] > best[2] + 1e-3 or (abs(r[2] - best[2]) <= 1e-3 and r[3] < best[3]):
            best = r
    return best


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("clouds", type=Path, nargs="+", help="nubes del objeto, en orden de giro")
    ap.add_argument("--scene", type=Path, required=True, help="nube con la mesa visible")
    ap.add_argument("-o", "--output", type=Path, required=True)
    ap.add_argument("--voxel", type=float, default=1.5, help="mm")
    ap.add_argument("--plane-dist", type=float, default=4.0, help="mm (RANSAC de la mesa)")
    ap.add_argument("--min-height", type=float, default=2.0, help="mm sobre la mesa")
    ap.add_argument("--max-height", type=float, default=250.0, help="mm sobre la mesa")
    ap.add_argument("--min-fitness", type=float, default=0.25)
    ap.add_argument("--step", type=float, default=10.0, help="paso de la búsqueda de giro (°)")
    ap.add_argument("--angles", type=float, nargs="+",
                    help="giro aproximado de cada vista en grados (la primera 0); "
                         "el ICP lo afina dentro de --window. El sentido de giro se elige solo")
    ap.add_argument("--window", type=float, default=30.0, help="± grados alrededor de --angles")
    ap.add_argument("--poisson-depth", type=int, default=8)
    ap.add_argument("--show", action="store_true")
    args = ap.parse_args()

    raw = []
    for p in args.clouds:
        pc = o3d.io.read_point_cloud(str(p))
        raw.append((p.name, np.asarray(pc.points), np.asarray(pc.colors)))
    R, t = table_frame(args.scene, raw[0][1], args.plane_dist)

    views = []
    for name, pts, cols in raw:
        q = pts @ R.T + t
        keep = (q[:, 2] > args.min_height) & (q[:, 2] < args.max_height)
        q, c = clean(q[keep], cols[keep], args.voxel)
        views.append((name, q, c))
        print(f"{name}: {len(q)} puntos, altura {q[:, 2].min():.0f}-{q[:, 2].max():.0f} mm")

    if args.angles and len(args.angles) != len(views):
        raise SystemExit(f"--angles necesita {len(views)} valores")

    def chain(sign):
        model_p, model_c, log, fits = [views[0][1]], [views[0][2]], [], []
        for i, (name, q, c) in enumerate(views[1:], start=1):
            model = np.asarray(o3d.geometry.PointCloud(o3d.utility.Vector3dVector(
                np.vstack(model_p))).voxel_down_sample(args.voxel).points)
            center = sign * args.angles[i] if args.angles else None
            yaw, txy, fit, rmse = register(q, model, min(args.step, 5.0) if args.angles
                                           else args.step, center, args.window)
            if fit < args.min_fitness:
                log.append(f"  {name}: descartada (fitness={fit:.2f})")
                continue
            p = q @ rot_z(yaw).T; p[:, :2] += txy
            model_p.append(p); model_c.append(c); fits.append(fit)
            log.append(f"  {name}: giro {np.rad2deg(yaw) % 360:6.1f}°  fitness={fit:.2f}  rmse={rmse:.2f} mm")
        return model_p, model_c, log, np.mean(fits) if fits else 0.0

    if args.angles:
        runs = [chain(+1), chain(-1)]
        model_p, model_c, log, score = max(runs, key=lambda r: (len(r[0]), r[3]))
        print(f"sentido de giro elegido: {'+' if model_p is runs[0][0] else '-'} "
              f"(fitness media {runs[0][3]:.2f} vs {runs[1][3]:.2f})")
    else:
        model_p, model_c, log, score = chain(+1)
    print("\n".join(log))

    out = args.output; (out / "views").mkdir(parents=True, exist_ok=True)
    for (name, _, _), p, c in zip(views, model_p, model_c):
        v = o3d.geometry.PointCloud(o3d.utility.Vector3dVector(p))
        v.colors = o3d.utility.Vector3dVector(c)
        o3d.io.write_point_cloud(str(out / "views" / name), v)

    merged = o3d.geometry.PointCloud(o3d.utility.Vector3dVector(np.vstack(model_p)))
    merged.colors = o3d.utility.Vector3dVector(np.vstack(model_c))
    merged = merged.voxel_down_sample(args.voxel)
    merged, _ = merged.remove_statistical_outlier(20, 2.0)
    o3d.io.write_point_cloud(str(out / "merged.ply"), merged)

    # normales hacia afuera del eje vertical del objeto
    merged.estimate_normals(o3d.geometry.KDTreeSearchParamHybrid(radius=args.voxel * 5, max_nn=30))
    P = np.asarray(merged.points); N = np.asarray(merged.normals)
    axis = np.array([np.median(P[:, 0]), np.median(P[:, 1]), 0.0])
    radial = P - axis; radial[:, 2] = 0
    top = P[:, 2] > np.percentile(P[:, 2], 97)
    radial[top] = [0, 0, 1]
    flip = np.sum(N * radial, axis=1) < 0
    N[flip] *= -1; merged.normals = o3d.utility.Vector3dVector(N)

    mesh, dens = o3d.geometry.TriangleMesh.create_from_point_cloud_poisson(
        merged, depth=args.poisson_depth, linear_fit=True)
    dens = np.asarray(dens)
    mesh.remove_vertices_by_mask(dens < np.quantile(dens, 0.05))
    mesh = mesh.crop(merged.get_axis_aligned_bounding_box().scale(1.05, merged.get_center()))
    mesh.compute_vertex_normals()
    o3d.io.write_triangle_mesh(str(out / "mesh.ply"), mesh)
    ext = merged.get_max_bound() - merged.get_min_bound()
    print(f"merged: {len(merged.points)} puntos, tamaño {ext.round(0)} mm, "
          f"{len(model_p)}/{len(views)} vistas usadas")
    print(f"Guardado en {out}/ (merged.ply, mesh.ply)")
    if args.show:
        o3d.visualization.draw_geometries([merged], window_name="merged")
        o3d.visualization.draw_geometries([mesh], window_name="mesh", mesh_show_back_face=True)


if __name__ == "__main__":
    main()
