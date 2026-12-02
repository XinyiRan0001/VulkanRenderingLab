# Reflection-history ablation and stationary feedback study

This study separates the two changes in
[validity-weighted bilinear history](reflection-history-sampling.md): history
interpolation and support-aware confidence. All variants use the same rigid-hit
motion mapping, validation thresholds, current 3×3 color clipping and age cap of
eight. The normal renderer defaults remain unchanged.

## Four controlled variants

| Variant | History RGB | Previous-age contribution |
| --- | --- | --- |
| nearest | Valid nearest tap | Nearest age |
| interpolation | Normalized valid four-tap sum | Normalized valid weighted age |
| support | Valid nearest tap | Nearest age × valid four-tap support |
| combined | Normalized valid four-tap sum | Unnormalized valid weighted age |

The current sample adds one to that age contribution, capped at eight. A nearest
variant rejects an invalid nearest tap even if another tap would be available;
interpolation can reconstruct RGB from any nonzero valid support. Thus the
interpolation factor includes reconstruction availability and interpolation of
age as well as RGB. Support control changes confidence independently. Invalid
tap colors never enter an interpolated sum.

The switches are independent:

```powershell
# Nearest baseline
.\tools\run-reflection-motion.ps1 -History nearest -Support off
# Interpolation only
.\tools\run-reflection-motion.ps1 -History bilinear -Support off
# Confidence only
.\tools\run-reflection-motion.ps1 -History nearest -Support on
# Both changes
.\tools\run-reflection-motion.ps1 -History bilinear -Support on
```

`--reflection-history-support auto|on|off` also accepts `auto`, the default.
Auto preserves the preceding implementation: confidence control follows the
bilinear switch. F5 toggles interpolation; with explicit support on/off, that
support setting stays fixed. Runtime rebuilds preserve the policy, including
auto behavior. Setting an effective factor differently resets history.

## Moving-scene measurements

```powershell
.\tools\verify-reflection-ablation.ps1
```

At 641×361, four independent 1-spp sequences are compared with matching 256-spp
current-frame estimates at frames 8, 16, 24 and 32. Raw inputs, camera and pose
must agree across variants. Results are separated into all rough receivers,
moving ideal-hit receivers and newly revealed pixels, for both temporal-only
and final filtered output. The reference is finite-sample, and these snapshots
are not complete temporal flicker or ghosting scores.

The report includes each factor's MSE ratio with the other factor off and on,
plus the interaction ratio `combined * nearest / (interpolation * support)`.
Nonlinear clipping, validation and feedback mean the two effects need not add.
Small newly revealed masks retain the uncertainty documented in the preceding
experiment.

Eight timing runs use a balanced order of the four variants and then the reverse
order. Each run submits 160 frames without verification readback. The first 32
completed frames are discarded, retaining per-run medians and pooled median/p95
GPU intervals. The shared guide, geometry-update and spatial-filter costs remain
the same for all variants. CPU upload costs are outside the GPU intervals.

## Static long-run control

Each variant also submits 512 verified frames at 321×181 with held object offset
zero, fixed camera/light, 256 spp and `--reflection-fixed-phase`. The raw input
must remain byte-identical at frames 1, 64, 256 and 512. This isolates changes
caused by history feedback from fresh Monte Carlo noise.

Sparse exports use `--reflection-dump-frames 1,64,256,512`. Dump destinations are
captured with the submitted frame, so a next-frame selection cannot relabel the
previous frame's pending readback. All frames still run GPU/CPU history checks;
sparse exports reduce file I/O rather than reducing validation coverage.
Metadata distinguishes actual sample `phase` (zero in this control) from
`history_phase` (the submitted-frame sequence).

A separate stationary reference averages 32 distinct 256-spp phases using
the existing exact static accumulator, giving a finite 8,192-sample estimate.
The rigid lab permits static accumulation only with a held object offset and
hit-motion tracking off. Its first raw input must equal the frozen experiment's
first raw input.

The stationary report records:

- MSE against that finite high-sample estimate.
- Feedback MSE against the unchanged raw input.
- Luminance-centroid displacement from the raw input, in pixels.
- Response to the strongest reference-image gradients as a detail proxy.
- Mean absolute change from the preceding checkpoint, especially 256→512.

Nearest-color controls must preserve the fixed input within a very small float
error. Interpolated history can smooth both residual sampling noise and real
detail. Reference-gradient response and centroid displacement are finite-image
proxies, not modulation-transfer measurements or proof of perceptual blur.
Settled feedback bias and continuing drift are reported separately.

Correctness runs retain Vulkan synchronization validation and raster/ray checks.
The existing narrowly bounded numerical-cutoff exclusions are counted and
coverage-limited; all pixels remain eligible for image quality measurements.
Step tests exercise rejection, and a support-policy cycle crosses a renderer
rebuild while the selected policy differs from startup arguments. Artifacts and
`report.json` are written below `build/reflection-ablation-validation`.

## Measured results

The moving ideal-hit ROI gives the following MSE ratios relative to nearest
history. Lower is better; these are matching snapshots rather than a flicker score.

| Frame | Interpolation temporal | Support temporal | Combined temporal | Interpolation filtered | Support filtered | Combined filtered |
| --- | --- | --- | --- | --- | --- | --- |
| 8 | 0.370 | 1.022 | 0.455 | 0.809 | 0.993 | 0.805 |
| 16 | 0.306 | 1.026 | 0.337 | 0.849 | 0.992 | 0.842 |
| 24 | 0.305 | 1.003 | 0.401 | 0.839 | 0.998 | 0.849 |
| 32 | 0.433 | 1.020 | 0.487 | 0.883 | 0.997 | 0.879 |

Interpolation accounts for the main measured improvement. Support reduction
alone slightly increases temporal error, while its final filtered benefit is
small. Combining the factors sometimes improves the final result over
interpolation alone, but frame 24 is worse. These results do not justify treating
the combined setting as universally preferable or changing renderer defaults.

At stationary frame 512, nearest and support preserve the fixed raw input
exactly. Interpolation and combined both have feedback MSE about `3.5263e-9`
in the moving-hit ROI and a luminance-centroid displacement of approximately
`(-0.0000422, 0.000791)` pixels. Reference MSE changes from `5.0841e-5` for
nearest to `5.0472e-5` for interpolation; the reference-gradient response changes
from 1.03361 to 1.03218. The interpolated outputs are byte-stable between
checkpoints 256 and 512. This scene therefore shows a small settled resampling
bias, with no further measured drift across that interval. The lower finite
reference error does not prove that interpolation preserves all material detail.

Pooled temporal GPU medians are 0.075360 ms (nearest), 0.080704 ms
(interpolation), 0.071872 ms (support) and 0.072400 ms (combined), with 254
samples per variant. Per-run nearest medians range from 0.071968 to 0.090656 ms;
interpolation ranges from 0.072672 to 0.092160 ms. That variation exceeds the
pooled differences, so these runs do not establish a stable incremental GPU cost.
