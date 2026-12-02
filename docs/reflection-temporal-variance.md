# Temporal moments for adaptive reflection sampling

This follows the [fixed-budget adaptive sampling experiment](reflection-adaptive-sampling.md).
The initial spatial score remains available as a reproducible control. Adaptive
sampling is still off by default; enabling it now selects the temporal score.

```powershell
# Original spatial score
.\tools\run-reflection-motion.ps1 -Adaptive -Samples 2 -Score spatial
# Temporal moments and current ideal-hit validity
.\tools\run-reflection-motion.ps1 -Adaptive -Samples 2 -Score temporal
# Sample-count heatmap
.\tools\run-reflection-motion.ps1 -Adaptive -Samples 2 -Score temporal -View samples
```

`--reflection-adaptive-score spatial|temporal` selects the policy independently
of `--reflection-adaptive on|off`. The spatial validation script explicitly
selects `spatial`, preserving the earlier protocol. Policy changes invalidate
color history, and renderer rebuilds preserve the selected policy.

## Statistics and current geometry

For each rough receiver, the temporal policy traces its existing deterministic
ideal guide before allocating stochastic samples. This moves the guide query
earlier; it does not add a second guide query. It projects the current receiver
or translated virtual hit into the previous frame and validates receiver
position, roughness, hit class/material, normal and hit distance/position.
The thresholds follow the nearest history path. Moment lookup remains nearest
even when color history uses validity-weighted bilinear reconstruction.

A missing or invalid statistics history receives integer importance 16 in the
current frame. Accepted history uses normalized temporal luminance deviation,
statistics age and roughness. Importance remains within 1–16. The existing 8×8
integer allocator preserves the exact tile attempt budget, including the
one-attempt floor. Priority does not guarantee extra samples when every pixel
in a tile is invalid, when budget is one, or when integer rounding wins elsewhere.

After tracing, moments update from the raw current-frame sample mean:

```
L = dot(max(rawRGB, 0), (0.2126, 0.7152, 0.0722))
age = validHistory ? min(oldAge + 1, 32) : 1
M1 = validHistory ? mix(oldM1, L,   1 / age) : L
M2 = validHistory ? mix(oldM2, L*L, 1 / age) : L*L
variance = max(M2 - M1*M1, 0)
```

The first 32 valid observations use a running mean; after that, updates have
fixed weight 1/32. Statistics reset independently on failed moment validation.
Current stochastic samples cannot influence their own sample count. Current
geometry can therefore change validity immediately, while new radiance/noise
information still becomes available to allocation on the following frame.

These moments estimate temporal variation of per-frame estimates, not unbiased
per-ray transport variance. Lighting changes, imperfect motion correspondence,
variable sample counts and correlated phases affect the estimate. Exponential
weighting is not Bessel-corrected, and moment subtraction has float cancellation
error. The ideal hit still only approximates the full rough reflection lobe.

## Validation and comparison

```powershell
.\tools\verify-reflection-variance.ps1
```

The study compares fixed, spatial and temporal allocation at equal 2/4-spp
budgets and matching frames 8/16/32 against 256-spp finite references. It reports
raw, temporal and final filtered error separately for all rough receivers,
moving ideal-hit pixels and newly revealed pixels. A 1-spp control must remain
byte-identical across the three methods.

CPU readback validates every moment recurrence and selected history index,
including geometry/material/hit validity, age bounds and reset behavior.
Projection comparisons retain a 0.002-pixel numerical edge allowance, limited
to adjacent texels; geometry checks allow 2e-6 around float cutoffs. Existing
color-history validation and per-tile budget conservation remain enabled.
RGBA `.moments.f32` exports contain M1, M2, statistics age and the selected
previous pixel's linear index plus one (zero means reset/no selected history).
Moments are zero outside the enabled temporal sampling experiment.

The object-step test exports frames 4/5/8 and checks that newly revealed pixels
reset statistics and receive importance 16 on the first changed frame. A
64-frame stationary fixed-phase test uses budget one to freeze both the random
sequence and the per-pixel sample count: temporal variance must stay near float
rounding error despite spatial texture detail, and the statistics cap must be
reached. Further cases cover bilinear color history, disabled temporal history
and window resizing.

Twelve timing runs use forward/reverse order, 160 submitted frames each, without
verification readback, discarding the first 32 completed measurements. GPU trace
intervals include scoring and allocation; temporal intervals also include the
additional statistics-history copy. Two RGBA32F images hold current/previous
moments. Reports retain per-run medians and pooled median/p95 intervals. No
equal-quality speedup is assumed. Artifacts go under
`build/reflection-variance-validation`; analysis requires NumPy.

## Quality and control results

The correctness study verified 536 submitted frames. The object-step test found
2,404 newly revealed rough pixels: all reset their moments and received
importance 16 on frame 5, the first changed frame. The fixed-input control
reached statistics age 32; maximum relative variance at frames 1/32/64 stayed
at approximately `5.853e-8`, consistent with float moment subtraction. All
1-spp controls were byte-identical. The 36 fixed/spatial raw, temporal and
filtered captures at the moving checkpoints matched the preceding baseline
byte-for-byte.

Final filtered MSE ratios, temporal score / fixed sampling (lower is better):

| Frame | Budget | All rough | Moving ideal-hit | Newly revealed |
| --- | --- | --- | --- | --- |
| 8 | 2 | 0.97559 | 1.00162 | 0.87675 |
| 16 | 2 | 0.98037 | 1.03817 | 1.04921 |
| 32 | 2 | 0.97699 | 0.98434 | 0.87890 |
| 8 | 4 | 0.94613 | 1.00970 | 0.91309 |
| 16 | 4 | 0.92196 | 1.00936 | 1.03689 |
| 32 | 4 | 0.92982 | 0.98568 | 1.04257 |

The whole rough region improves against fixed sampling in these snapshots,
while motion and disocclusion regions still regress at some checkpoints.
Compared with the spatial score, temporal allocation is also mixed: at 2 spp,
moving-hit error ratios are 0.98953, 1.03231 and 0.97234; at 4 spp they are
0.99457, 1.01674 and 1.00046. Immediate geometric invalidation is verified,
but does not guarantee lower reconstruction error after clipping and spatial
filtering. The finite references and small newly revealed regions further
limit these conclusions. This remains a controlled research option.

## GPU cost

Final-build measurements on the RTX 4050 Laptop GPU retain 254 samples per
variant. Trace medians in milliseconds:

| Budget | Fixed | Spatial score | Temporal score |
| --- | --- | --- | --- |
| 2 | 0.138064 | 0.146160 | 0.151552 |
| 4 | 0.216064 | 0.233136 | 0.236160 |

The two temporal-score trace medians are 0.151104/0.151968 ms at 2 spp and
0.236288/0.235808 ms at 4 spp. Corresponding fixed medians are
0.137216/0.138528 and 0.215840/0.216448 ms. This run shows additional trace
cost, not tracing acceleration. Only the temporal score copies moment history;
fixed and spatial controls skip that copy. All modes retain the diagnostic
moment image and its zero writes/readback checks when statistics are inactive.

Pooled total GPU medians are 0.911920/0.934816/0.949904 ms at 2 spp and
0.948240/1.033296/0.967168 ms at 4 spp (fixed/spatial/temporal). Variation in
other passes makes these totals insufficient to isolate the scoring cost. No
equal-quality speedup has been established. Final fixed/spatial/temporal
regression outputs matched the study, and the default animated scene remained
byte-identical; the rough workbench regression also passed.
