"""Calibración estéreo a partir de una sesión de calibración de StereoScanner.

Lee calibration.yml (esquinas ya detectadas y ordenadas por la app), calibra
los intrínsecos de cada cámara, luego R y T entre cámaras (stereoCalibrate) y
calcula la rectificación (stereoRectify). Guarda todo en stereo.yml.

Uso:
  python tools/stereo_calibrate.py <carpeta_sesion> [-o stereo.yml]
"""
import argparse
from pathlib import Path

import cv2
import numpy as np


def load_session(session_dir: Path):
    fs = cv2.FileStorage(str(session_dir / "calibration.yml"), cv2.FILE_STORAGE_READ)
    if not fs.isOpened():
        raise SystemExit(f"No se pudo abrir {session_dir / 'calibration.yml'}")
    pat = fs.getNode("pattern")
    cols = int(pat.getNode("columns").real())
    rows = int(pat.getNode("rows").real())
    square = pat.getNode("square_size_mm").real()
    lc = fs.getNode("left_capture")
    size = (int(lc.getNode("width").real()), int(lc.getNode("height").real()))

    obj = np.zeros((rows * cols, 3), np.float32)
    obj[:, :2] = np.mgrid[0:cols, 0:rows].T.reshape(-1, 2) * square

    left, right, ids = [], [], []
    samples = fs.getNode("samples")
    for i in range(samples.size()):
        s = samples.at(i)
        if int(s.getNode("excluded").real()):
            continue
        l = s.getNode("left_corners").mat()
        r = s.getNode("right_corners").mat()
        if l is None or r is None or len(l) != rows * cols or len(r) != rows * cols:
            continue
        left.append(l.reshape(-1, 1, 2).astype(np.float32))
        right.append(r.reshape(-1, 1, 2).astype(np.float32))
        ids.append(int(s.getNode("id").real()))
    fs.release()
    return obj, left, right, ids, size, (cols, rows, square)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("session", type=Path)
    ap.add_argument("-o", "--output", type=Path, default=Path("stereo.yml"))
    ap.add_argument("--max-error", type=float, default=1.0,
                    help="descarta pares con error estéreo por vista mayor a esto (px)")
    ap.add_argument("--baseline-mm", type=float, default=0.0,
                    help="separación entre lentes medida con regla, para comprobar")
    args = ap.parse_args()

    obj, left, right, ids, size, (cols, rows, square) = load_session(args.session)
    print(f"Patrón {cols}x{rows}, cuadro {square:.1f} mm, imagen {size}, pares válidos: {len(ids)}")
    if len(ids) < 8:
        raise SystemExit("Se necesitan al menos 8 pares con el tablero visible en AMBAS cámaras.")

    def calibrate(l, r):
        objs = [obj] * len(l)
        rms_l, K1, D1, _, _ = cv2.calibrateCamera(objs, l, size, None, None)
        rms_r, K2, D2, _, _ = cv2.calibrateCamera(objs, r, size, None, None)
        crit = (cv2.TERM_CRITERIA_EPS + cv2.TERM_CRITERIA_MAX_ITER, 200, 1e-7)
        rms, K1, D1, K2, D2, R, T, E, F, _, _, per_view = cv2.stereoCalibrateExtended(
            objs, l, r, K1, D1, K2, D2, size, None, None,
            flags=cv2.CALIB_USE_INTRINSIC_GUESS, criteria=crit)
        return rms_l, rms_r, rms, K1, D1, K2, D2, R, T, E, F, per_view

    res = calibrate(left, right)
    per_view = res[-1].max(axis=1)
    keep = per_view <= args.max_error
    if not keep.all() and keep.sum() >= 8:
        dropped = [ids[i] for i in range(len(ids)) if not keep[i]]
        print(f"Descartando pares con error > {args.max_error}px: {dropped}")
        left = [x for x, k in zip(left, keep) if k]
        right = [x for x, k in zip(right, keep) if k]
        res = calibrate(left, right)

    rms_l, rms_r, rms, K1, D1, K2, D2, R, T, E, F, _ = res
    baseline = float(np.linalg.norm(T))
    print(f"RMS intrínseco izq: {rms_l:.3f}px  der: {rms_r:.3f}px")
    print(f"RMS estéreo: {rms:.3f}px  (bueno < 1.0)")
    print(f"Baseline: {baseline:.1f} mm   T = {T.ravel().round(1)}")
    if args.baseline_mm > 0:
        diff = baseline - args.baseline_mm
        ok = "OK" if abs(diff) <= 3 else "REVISAR (tamaño de cuadro mal medido o cámaras movidas)"
        print(f"Baseline medido con regla: {args.baseline_mm:.1f} mm -> diferencia {diff:+.1f} mm  {ok}")
    print(f"fx izq: {K1[0,0]:.1f}  fx der: {K2[0,0]:.1f}")

    R1, R2, P1, P2, Q, _, _ = cv2.stereoRectify(
        K1, D1, K2, D2, size, R, T, flags=cv2.CALIB_ZERO_DISPARITY, alpha=0)

    fs = cv2.FileStorage(str(args.output), cv2.FILE_STORAGE_WRITE)
    fs.write("image_width", size[0]); fs.write("image_height", size[1])
    for name, m in dict(K1=K1, D1=D1, K2=K2, D2=D2, R=R, T=T, E=E, F=F,
                        R1=R1, R2=R2, P1=P1, P2=P2, Q=Q).items():
        fs.write(name, m)
    fs.write("rms_stereo", rms); fs.write("baseline_mm", baseline)
    fs.release()
    print(f"Guardado {args.output}")


if __name__ == "__main__":
    main()
