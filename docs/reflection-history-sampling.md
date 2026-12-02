# Validity-weighted bilinear reflection history

The rigid reflected-hit experiment now provides two history samplers:
`nearest` (the existing default) and `bilinear`. Bilinear reconstruction applies
only to the translating-object hit path. Static accumulation and the ordinary
receiver reprojection path retain their existing lookup behavior, including when
the experiment's hit-motion switch is off.

```powershell
.\tools\run-reflection-motion.ps1 -History bilinear
.\tools\run-reflection-motion.ps1 -History nearest
```

Y toggles hit motion; F5 toggles the history sampler. The sampler setting is
inactive while hit motion is off. Changing it resets history, and window/AO
rebuilds preserve its current setting. CLI selection is
`--reflection-history-sampling nearest|bilinear` alongside
`--reflection-motion-scene --reflection-hit-reprojection on`.

## Per-tap validation, then interpolation

The previous virtual-hit projection supplies `uv`. The four texels surround
`uv * resolution - 0.5`, using ordinary bilinear weights. Zero-weight and
out-of-bounds taps are skipped. Border taps are discarded rather than clamped
and counted more than once.

Each tap must independently pass the existing rigid-hit checks:

- A valid previous rough receiver, close to the expected previous floor point.
- A matching receiver roughness/material tag.
- Matching moving-object material identity and reflected normal.
- A previous world hit position close to the translated-back current hit.

Only validated RGB and age enter the sums. Normals, identities and positions are
never hardware-filtered before validation. The implementation uses explicit
`texelFetch` calls, so it does not require linear filtering support for RGBA32F.
If `S` is the sum of valid bilinear weights, the history RGB is
`sum(weight * previousRGB) / S`. With no valid support (`S <= 1e-6`), RGB is copied
from the current sample and age restarts at one.

History confidence also accounts for lost support. Effective age is
`min(1 + sum(validWeight * previousAge), 8)`, without normalizing that age sum.
For example, four age-four taps give age five with full support; retaining only
three equal-weight taps gives age four, while retaining half the kernel gives
age three. A small valid fraction therefore cannot claim an entire old history.
The resulting normalized RGB is clipped to the existing current 3×3 color range
and mixed with the current sample at weight `1 / effectiveAge`. This is a biased
reconstruction; lower noise may come with loss of detail.

The history diagnostic can now show fractional effective ages in this mode.
Rejection codes keep their previous meaning: if every tap fails, the reason of
the nearest tap is shown. Any usable support reports accepted history. Exact
roughness/diagnostic alpha tags remain unchanged.

## Verification

```powershell
ctest --test-dir build -C Release --output-on-failure
.\tools\verify-reflection-bilinear.ps1
```

Synthetic tests exercise four distinct colors, rejected bright/invalid neighbors,
material/normal/world-position rejection, normalization, border support,
zero-weight taps, age caps and all-invalid reset. GPU readback checks the actual
trajectory against an independent CPU gather for each frame. It verifies
interpolation, effective age, unchanged tags and exact current RGB on
non-ambiguous all-invalid pixels. The object-step case translates the box from
`x=-2` to `x=0.5` after four frames, mapping some current rough receivers into
previous sharp receivers and forcing history rejection.

CPU/GPU fused arithmetic can put a candidate on opposite sides of a hard
geometric validity cutoff. Samples within 2e-6 of a world-distance or normal-dot
cutoff are counted in `threshold_boundary`; that pixel is excluded from exact
aggregate color/age/reason comparison. The existing 0.002-pixel projection
boundary exclusion is retained. Other bilinear pixels use RGB tolerance
`1e-4 * max(1, abs(expected))` and effective-age tolerance 0.002. Nearest retains
its existing tighter checks. Finite values, age bounds and tag/path consistency
are checked even at excluded boundaries. These exclusions affect numerical
verification only: **every image pixel remains eligible for quality metrics**.
`valid_taps` and `partial` are CPU-reference support statistics, while hit reuse
is counted from the returned GPU status.

The script compares frames 8, 16, 24 and 32 at 641×361 against matching 256 spp
current-frame estimates. A/B runs share identical raw samples, camera and object
pose. It measures temporal-only and final filtered RGB errors separately for all
rough receivers, moving ideal hits and newly revealed receivers. These are
finite-reference error snapshots, not complete ghosting or flicker scores.

Additional cases cover inactive-sampler invariance, stationary motion, disabled
history, split BLAS, state preservation through rebuilds, fractional-age display
and split presentation. Vulkan synchronization validation is enabled for all
correctness runs. Four uninstrumented 160-frame performance runs use balanced
nearest/bilinear/bilinear/nearest order and discard the first 32 completed frames.
The script retains individual timing runs as well as pooled median/p95 values.
Artifacts and `report.json` are written below `build/reflection-bilinear-validation`.

## Recorded comparison, 2026-12-02

On the NVIDIA GeForce RTX 4050 Laptop GPU, bilinear/nearest MSE ratios were:

| Frame count | Moving-hit temporal | Moving-hit final filtered | Newly revealed final filtered | All-rough final filtered |
| ---: | ---: | ---: | ---: | ---: |
| 8 | 0.455 | 0.805 | 0.921 | 0.995 |
| 16 | 0.337 | 0.842 | 0.935 | 0.995 |
| 24 | 0.401 | 0.849 | 0.895 | 0.994 |
| 32 | 0.487 | 0.879 | 0.929 | 0.996 |

The moving ideal-hit region lies on the roughness-0.27 panel in this scene.
Its temporal-only error decreased by about 51–66%, and final filtered error by
12–20%, across these four snapshots. Overall rough-surface final error improved
only about 0.4–0.6%, because most receivers are outside that moving footprint.
Newly revealed final error improved by about 6.5–10.5%; its temporal-only result
was unchanged. The detector is unchanged, and that final difference comes from
neighboring history processed by the spatial pass. The revealed masks contain
149, 116, 99 and 27 pixels, so these ratios are sensitive to finite-reference noise.
Against the retained receiver-only baseline from the preceding experiment,
frame 32's 27 newly revealed pixels still have a final MSE ratio of 1.130.
The new sampler reduces that earlier regression but does not eliminate it.

Nearest raw/temporal/filtered captures remained byte-identical to the previous
`b98a4a8` implementation at all four poses. Configuring bilinear while hit motion
was off also preserved those outputs byte-for-byte. The step case attempted
6,824 hit lookups and accepted 1,525 on the jump frame, exercising all-invalid
reset with no numerical-cutoff exclusions on that frame. All 21 GPU correctness
cases passed. Across their 324 completed frames, the validity-cutoff exclusion
count was at most three pixels per frame (138 in total); quality statistics still
include those pixels.

Each performance variant retained 254 post-warmup GPU samples:

| Sampler | Temporal pooled median / p95 (ms) | Total pooled median / p95 (ms) |
| --- | ---: | ---: |
| Nearest | 0.071968 / 0.073600 | 0.817552 / 0.827424 |
| Bilinear | 0.081680 / 0.094208 | 0.854976 / 0.897248 |

The two nearest temporal run medians were 0.072064 and 0.071808 ms; bilinear's
were 0.092160 and 0.072512 ms. One bilinear run was near baseline and the other
was substantially slower. This variation prevents treating the pooled difference
as a stable incremental cost. Bilinear remains an explicit option; it adds
per-tap work in the existing temporal pass and requires no new images or passes.

## Scope

This retains the [rigid-hit experiment's](reflection-hit-motion.md) single
translation, static planar receiver and ideal-guide assumptions. It does not
introduce skeletal history, reflection-lobe motion or a variance estimator.
Receiver/hit tolerances are unchanged, so coarse projected footprints can reject
some otherwise useful neighboring taps. Interpolation itself can blur material
detail, and the spatial pass can spread the effect to newly revealed pixels.
Evaluate intermediate and final outputs separately before changing defaults.
The measured change here combines interpolation with support-aware confidence.
The follow-up [factorial and stationary-feedback study](reflection-ablation.md)
now provides independent switches, measured results and a reproducible protocol
for that comparison.
