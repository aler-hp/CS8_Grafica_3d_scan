# Development roadmap

- [x] v0.1 — Stereo image capture
- [x] v0.2 — Calibration pattern detection and dataset acquisition
- [x] v0.3 — Individual camera calibration, validation and reusable camera profiles
- [ ] v0.4 — Stereo calibration
- [ ] v0.5 — Stereo rectification
- [ ] v0.6 — Stereo correspondence and disparity map
- [ ] v0.7 — Triangulation and point cloud generation
- [ ] v0.8 — OpenGL 3D visualization
- [ ] v0.9 — Surface reconstruction
- [ ] v1.0 — Basic scanner validation

## v0.3 scope note

v0.3 implements offline individual camera calibration with `cv::calibrateCamera()`,
fixed-intrinsic validation with `cv::solvePnP()`/`cv::projectPoints()`, persistent YAML
camera profiles and the Quick Recalibration preparation workflow. Quick Recalibration
datasets are marked `pending_extrinsic_calibration`; stereo extrinsics are **not**
estimated in v0.3 and the application does not claim that quick stereo recalibration has
been completed.

## v0.4 requirement

v0.4 **must complete Quick Recalibration by estimating stereo extrinsics while
preserving the selected intrinsic profiles**. It should solve `cv::stereoCalibrate()`
with `cv::CALIB_FIX_INTRINSIC` using the camera matrices and distortion coefficients of
the two profiles referenced by the prepared reduced dataset, write the extrinsic result,
and add stereo geometry / epipolar validation. v0.3 Validation Only is limited to
individual camera intrinsic validation.

## Future extensions

- Multi-view reconstruction.
- Manual turntable.
- Motorized turntable.
- Active stereo with structured illumination.
- Laser-assisted reconstruction.
- Experimental comparison against commercial scanners.
