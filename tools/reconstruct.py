"""Reconstrucción 3D por estéreo: rectificación -> SGBM -> nube de puntos (.ply).

Para cada par de la carpeta de capturas:
  1. rectifica L y R con stereo.yml
  2. calcula la disparidad con StereoSGBM (+ filtro WLS si hay opencv-contrib)
  3. reproyecta a 3D con Q (reprojectImageTo3D)
  4. recorta por profundidad y, opcionalmente, por una caja (ROI) en la imagen
  5. guarda <id>.ply (con color) y imágenes de control en <salida>/debug

Uso:
  python tools/reconstruct.py <carpeta_capturas> output/stereo.yml -o output/clouds \
      [--ids 4 5 6] [--zmin 300 --zmax 1500] [--roi x y w h] [--scale 0.5]
"""
import argparse
import csv
from pathlib import Path

import cv2
import numpy as np


def read_stereo(path: Path):
    fs = cv2.FileStorage(str(path), cv2.FILE_STORAGE_READ)
    g = lambda k: fs.getNode(k).mat()
    d = {k: g(k) for k in ["K1", "D1", "K2", "D2", "R1", "R2", "P1", "P2", "Q"]}
    d["size"] = (int(fs.getNode("image_width").real()), int(fs.getNode("image_height").real()))
    fs.release()
    return d


def write_ply(path: Path, pts: np.ndarray, cols: np.ndarray):
    with open(path, "wb") as f:
        f.write((f"ply\nformat binary_little_endian 1.0\nelement vertex {len(pts)}\n"
                 "property float x\nproperty float y\nproperty float z\n"
                 "property uchar red\nproperty uchar green\nproperty uchar blue\nend_header\n").encode())
        rec = np.empty(len(pts), dtype=[("p", "<f4", 3), ("c", "u1", 3)])
        rec["p"] = pts
        rec["c"] = cols[:, ::-1]  # BGR -> RGB
        f.write(rec.tobytes())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("captures", type=Path, help="carpeta con left/, right/ y metadata.csv")
    ap.add_argument("stereo", type=Path)
    ap.add_argument("-o", "--output", type=Path, default=Path("output/clouds"))
    ap.add_argument("--ids", type=int, nargs="*", help="solo estos capture_id")
    ap.add_argument("--scale", type=float, default=0.5, help="escala para SGBM (0.5 = mitad)")
    ap.add_argument("--num-disp", type=int, default=0, help="0 = automático según zmin")
    ap.add_argument("--block", type=int, default=5)
    ap.add_argument("--uniqueness", type=int, default=10)
    ap.add_argument("--min-conf", type=float, default=100.0, help="confianza WLS mínima (0-255)")
    ap.add_argument("--zmin", type=float, default=200.0, help="mm")
    ap.add_argument("--zmax", type=float, default=1500.0, help="mm")
    ap.add_argument("--roi", type=int, nargs=4, metavar=("X", "Y", "W", "H"),
                    help="caja en la imagen IZQUIERDA RECTIFICADA a tamaño completo")
    ap.add_argument("--fill", action="store_true",
                    help="interpola la disparidad en huecos sin textura dentro del objeto "
                         "(píxeles con color saturado); la superficie rellenada NO es medida")
    ap.add_argument("--wls-lambda", type=float, default=8000.0,
                    help="suavizado del filtro WLS; 0 = sin WLS (SGBM directo). Un valor alto "
                         "aplana la profundidad de objetos de color uniforme")
    ap.add_argument("--object-only", action="store_true",
                    help="guarda solo los píxeles del objeto (color saturado, ver --fill-sat)")
    ap.add_argument("--fill-sat", type=int, default=60,
                    help="saturación HSV mínima (0-255) para considerar un píxel parte del objeto")
    args = ap.parse_args()

    st = read_stereo(args.stereo)
    size = st["size"]
    m1 = cv2.initUndistortRectifyMap(st["K1"], st["D1"], st["R1"], st["P1"], size, cv2.CV_32FC1)
    m2 = cv2.initUndistortRectifyMap(st["K2"], st["D2"], st["R2"], st["P2"], size, cv2.CV_32FC1)
    Q = st["Q"].copy()
    f_px = st["P1"][0, 0]
    baseline = 1.0 / abs(Q[3, 2])

    s = args.scale
    num_disp = args.num_disp
    if num_disp <= 0:  # disparidad máxima esperada para zmin: d = f*B/Z
        num_disp = int(np.ceil(f_px * baseline / args.zmin * s / 16.0)) * 16
    num_disp = max(16, num_disp)
    print(f"f={f_px:.1f}px B={baseline:.1f}mm escala={s} numDisparities={num_disp}")

    bs = args.block
    sgbm = cv2.StereoSGBM_create(
        minDisparity=0, numDisparities=num_disp, blockSize=bs,
        P1=8 * 3 * bs * bs, P2=32 * 3 * bs * bs, disp12MaxDiff=1,
        uniquenessRatio=args.uniqueness, speckleWindowSize=100, speckleRange=2,
        mode=cv2.STEREO_SGBM_MODE_SGBM_3WAY)
    wls = None
    if hasattr(cv2, "ximgproc") and args.wls_lambda > 0:
        right_matcher = cv2.ximgproc.createRightMatcher(sgbm)
        wls = cv2.ximgproc.createDisparityWLSFilter(sgbm)
        wls.setLambda(args.wls_lambda); wls.setSigmaColor(1.5)

    # Q para imágenes escaladas: escalar cx, cy, f
    Qs = Q.copy()
    Qs[0, 3] *= s; Qs[1, 3] *= s; Qs[2, 3] *= s

    out = args.output; dbg = out / "debug"
    out.mkdir(parents=True, exist_ok=True); dbg.mkdir(exist_ok=True)

    with open(args.captures / "metadata.csv", newline="") as f:
        rows = list(csv.DictReader(f))
    for row in rows:
        cid = int(Path(row["left_path"]).stem)
        if args.ids and cid not in args.ids:
            continue
        L = cv2.imread(str(args.captures / row["left_path"]))
        R = cv2.imread(str(args.captures / row["right_path"]))
        Lr = cv2.remap(L, *m1, cv2.INTER_LINEAR)
        Rr = cv2.remap(R, *m2, cv2.INTER_LINEAR)
        Ls = cv2.resize(Lr, None, fx=s, fy=s, interpolation=cv2.INTER_AREA)
        Rs = cv2.resize(Rr, None, fx=s, fy=s, interpolation=cv2.INTER_AREA)

        dl = sgbm.compute(Ls, Rs)
        if wls is not None:
            dr = right_matcher.compute(Rs, Ls)
            disp = wls.filter(dl, Ls, disparity_map_right=dr).astype(np.float32) / 16.0
            conf = wls.getConfidenceMap()
            valid = (disp > 0) & (conf > args.min_conf) & (dl > 0)
        else:
            disp = dl.astype(np.float32) / 16.0
            valid = disp > 0

        sat = cv2.cvtColor(Ls, cv2.COLOR_BGR2HSV)[:, :, 1]
        obj = cv2.morphologyEx((sat > args.fill_sat).astype(np.uint8), cv2.MORPH_OPEN,
                               np.ones((5, 5), np.uint8))
        if args.fill:
            inside = (obj > 0) & valid
            if inside.any():  # quita mediciones falsas dentro del objeto (lejos de la mediana)
                med = np.median(disp[inside])
                valid &= ~((obj > 0) & ((disp < 0.85 * med) | (disp > 1.15 * med)))
            holes = (obj > 0) & ~valid
            # convolución normalizada: promedio suave de los vecinos válidos del objeto
            w = (valid & (obj > 0)).astype(np.float32)
            d = np.where(w > 0, disp, 0).astype(np.float32)
            filled = np.zeros_like(d); done = np.zeros(d.shape, bool)
            for sigma in (5, 15, 40):
                num = cv2.GaussianBlur(d * w, (0, 0), sigma)
                den = cv2.GaussianBlur(w, (0, 0), sigma)
                ok = holes & ~done & (den > 1e-3)
                filled[ok] = num[ok] / den[ok]; done |= ok
            disp = np.where(holes & done, filled, disp)
            valid = (valid | holes) & (disp > 0)

        pts = cv2.reprojectImageTo3D(disp, Qs)
        Z = pts[:, :, 2]
        mask = valid & np.isfinite(Z) & (Z > args.zmin) & (Z < args.zmax)
        if args.object_only:
            mask &= cv2.erode(obj, np.ones((5, 5), np.uint8)) > 0
        if args.roi:
            x, y, w, h = (np.array(args.roi) * s).astype(int)
            roi = np.zeros_like(mask); roi[y:y + h, x:x + w] = True
            mask &= roi

        write_ply(out / f"{cid:06d}.ply", pts[mask].astype(np.float32), Ls[mask])

        # imágenes de control
        sbs = np.hstack([Lr, Rr])
        for yline in range(0, sbs.shape[0], 60):
            cv2.line(sbs, (0, yline), (sbs.shape[1], yline), (0, 255, 0), 1)
        cv2.imwrite(str(dbg / f"{cid:06d}_rectified.jpg"), cv2.resize(sbs, None, fx=0.4, fy=0.4))
        vis = np.where(valid, disp, 0)
        vis = cv2.applyColorMap(cv2.normalize(vis, None, 0, 255, cv2.NORM_MINMAX).astype(np.uint8),
                                cv2.COLORMAP_TURBO)
        vis[~mask] //= 3
        cv2.imwrite(str(dbg / f"{cid:06d}_disparity.jpg"), vis)
        print(f"{cid:06d}: {int(mask.sum())} puntos")


if __name__ == "__main__":
    main()
