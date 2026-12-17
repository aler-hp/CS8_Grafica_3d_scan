"""Aísla el objeto en cada nube, alinea las vistas y genera una malla.

Pasos por vista:
  - recorte por profundidad alrededor del objeto (lo más cercano a la cámara)
  - elimina el plano de la mesa (RANSAC)
  - limpia ruido (statistical outlier removal) y se queda con el cluster
    principal (DBSCAN)
Luego:
  - registro global (FPFH + RANSAC) + ICP de cada vista contra la acumulada
  - malla por Poisson, recortada por densidad
Salida: <out>/views/*.ply, <out>/merged.ply, <out>/mesh.ply

Uso:
  python tools/fuse.py output/clouds/000004.ply output/clouds/000005.ply ... -o output/dove
  python tools/fuse.py output/clouds/000004.ply -o output/dove_1vista   # una sola vista
"""
import argparse
import copy
from pathlib import Path

import numpy as np
import open3d as o3d


def isolate(pcd, depth_window, plane_dist, voxel):
    pts = np.asarray(pcd.points)
    if len(pts) == 0:
        return pcd
    # objeto = lo más cercano con densidad suficiente: percentil bajo de Z
    z0 = np.percentile(pts[:, 2], 2)
    pcd = pcd.select_by_index(np.where(pts[:, 2] < z0 + depth_window)[0])
    pcd = pcd.voxel_down_sample(voxel)
    pcd, _ = pcd.remove_statistical_outlier(nb_neighbors=20, std_ratio=1.5)
    # quitar la mesa: solo planos HORIZONTALES (normal ~ eje Y de la cámara);
    # las caras verticales del objeto también son planos y no deben borrarse
    for _ in range(3):
        if len(pcd.points) < 200:
            break
        (a, b, c, _d), inl = pcd.segment_plane(plane_dist, 3, 2000)
        if abs(b) < 0.8 or len(inl) < 0.1 * len(pcd.points):
            break
        pcd = pcd.select_by_index(inl, invert=True)
    labels = np.array(pcd.cluster_dbscan(eps=voxel * 4, min_points=10))
    if labels.size and labels.max() >= 0:
        best = np.bincount(labels[labels >= 0]).argmax()
        pcd = pcd.select_by_index(np.where(labels == best)[0])
    return pcd


def features(pcd, voxel):
    pcd.estimate_normals(o3d.geometry.KDTreeSearchParamHybrid(radius=voxel * 3, max_nn=30))
    pcd.orient_normals_towards_camera_location(np.zeros(3))
    return o3d.pipelines.registration.compute_fpfh_feature(
        pcd, o3d.geometry.KDTreeSearchParamHybrid(radius=voxel * 6, max_nn=100))


def register(src, dst, voxel):
    reg = o3d.pipelines.registration
    fs, fd = features(src, voxel), features(dst, voxel)
    best = None
    for _ in range(3):
        g = reg.registration_ransac_based_on_feature_matching(
            src, dst, fs, fd, True, voxel * 2,
            reg.TransformationEstimationPointToPoint(False), 3,
            [reg.CorrespondenceCheckerBasedOnEdgeLength(0.9),
             reg.CorrespondenceCheckerBasedOnDistance(voxel * 2)],
            reg.RANSACConvergenceCriteria(200000, 0.999))
        icp = reg.registration_icp(src, dst, voxel * 1.5, g.transformation,
                                   reg.TransformationEstimationPointToPlane())
        if best is None or icp.fitness > best.fitness:
            best = icp
    return best


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("clouds", type=Path, nargs="+")
    ap.add_argument("-o", "--output", type=Path, required=True)
    ap.add_argument("--voxel", type=float, default=1.5, help="mm")
    ap.add_argument("--depth-window", type=float, default=120.0,
                    help="mm detrás del punto más cercano que se consideran objeto")
    ap.add_argument("--plane-dist", type=float, default=3.0, help="mm")
    ap.add_argument("--min-fitness", type=float, default=0.3)
    ap.add_argument("--poisson-depth", type=int, default=8)
    ap.add_argument("--show", action="store_true", help="abrir visor 3D al final")
    args = ap.parse_args()

    out = args.output; (out / "views").mkdir(parents=True, exist_ok=True)
    views = []
    for p in args.clouds:
        v = isolate(o3d.io.read_point_cloud(str(p)), args.depth_window, args.plane_dist, args.voxel)
        o3d.io.write_point_cloud(str(out / "views" / p.name), v)
        print(f"{p.name}: {len(v.points)} puntos de objeto")
        if len(v.points) >= 100:
            views.append((p.name, v))
    if not views:
        raise SystemExit("Ninguna vista tiene suficientes puntos del objeto.")

    merged = copy.deepcopy(views[0][1])
    for name, v in views[1:]:
        r = register(v, merged.voxel_down_sample(args.voxel), args.voxel)
        if r.fitness < args.min_fitness:
            print(f"  {name}: registro descartado (fitness={r.fitness:.2f}, rmse={r.inlier_rmse:.2f}mm)")
            continue
        print(f"  {name}: alineada (fitness={r.fitness:.2f}, rmse={r.inlier_rmse:.2f}mm)")
        merged += copy.deepcopy(v).transform(r.transformation)
    merged = merged.voxel_down_sample(args.voxel)
    merged, _ = merged.remove_statistical_outlier(20, 2.0)
    o3d.io.write_point_cloud(str(out / "merged.ply"), merged)

    merged.estimate_normals(o3d.geometry.KDTreeSearchParamHybrid(radius=args.voxel * 4, max_nn=30))
    merged.orient_normals_consistent_tangent_plane(15)
    mesh, dens = o3d.geometry.TriangleMesh.create_from_point_cloud_poisson(
        merged, depth=args.poisson_depth, n_threads=1)
    dens = np.asarray(dens)
    mesh.remove_vertices_by_mask(dens < np.quantile(dens, 0.1))
    mesh = mesh.crop(merged.get_axis_aligned_bounding_box())
    o3d.io.write_triangle_mesh(str(out / "mesh.ply"), mesh)

    ext = merged.get_axis_aligned_bounding_box().get_extent()
    print(f"merged: {len(merged.points)} puntos, tamaño aprox {ext.round(0)} mm")
    print(f"Guardado en {out}/ (merged.ply, mesh.ply)")
    if args.show:
        o3d.visualization.draw_geometries([merged], window_name="merged")
        o3d.visualization.draw_geometries([mesh], window_name="mesh", mesh_show_back_face=True)


if __name__ == "__main__":
    main()
