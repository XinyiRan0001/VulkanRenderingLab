# Fixed-budget adaptive reflection sampling

The rigid reflection lab supports `--reflection-adaptive on|off` with mean
budgets of 1–4 samples per rough receiver pixel. The default remains off.
This page records the spatial-score baseline committed as `f17af97`. The
[temporal-moment follow-up](reflection-temporal-variance.md) adds current-hit
validation and is now selected when adaptive sampling is enabled without an
explicit score. Use `-Score spatial` to reproduce this page's baseline.

```powershell
.\tools\run-reflection-motion.ps1 -Adaptive -Samples 2 -Score spatial -View samples
.\tools\run-reflection-motion.ps1 -Adaptive -Samples 2 -Score spatial -View result
```

The heatmap maps one sample to blue and eight or more to red; nonparticipating
pixels are dark. Sharp receivers keep their original fixed sample count.

Each 8×8 workgroup allocates exactly `N * budget` samples among its `N` current
rough receiver pixels. Every eligible pixel receives one sample. Remaining
samples are distributed by quantized importance using differences of integer
cumulative quotas. Rotating the rounding order each frame avoids a fixed tie
preference. Partial edge groups participate in barriers with zero-weight lanes.
A budget of one is an exact sampling control and cannot redistribute samples.

Importance uses completed history at the same screen coordinate: local 3×3
luminance variance normalized by mean luminance, receiver validity, history age
and roughness. This spatial variance is a noise/detail proxy, not an unbiased
temporal variance estimate. No current stochastic sample influences its own
sample count. A reset or disabled temporal history uses uniform importance.
Current motion and reflected-hit disocclusion are not predicted by this score;
feedback can respond one frame late. The existing temporal rejection remains
responsible for rejecting stale reflected-hit colors.

The budget counts GGX sample attempts, including below-surface samples whose
contribution is zero. Actual Ray Query calls can differ because those attempts
are rejected and terminal shading may trace shadows. Deterministic guide queries
and sharp receivers are outside the redistributed budget. GPU trace intervals
include importance calculation and allocation overhead.

Verification exports `.sampling.f32` RGBA values: allocated count, quantized
importance, eligibility and configured mean budget. CPU verification checks
integer counts, receiver eligibility and exact conservation for every tile on
every verified frame. The sampling policy survives renderer rebuilds and changes
invalidate temporal history. Comparisons must use matching poses, history mode
and sample budgets; lower MSE or faster execution is an experimental result,
not guaranteed by allocation alone.

Run the controlled study with:

```powershell
.\tools\verify-reflection-adaptive.ps1
```

At 641×361, this compares fixed/adaptive budgets 1, 2 and 4 at frames 8, 16
and 32 against matching 256-spp current-frame estimates. The 1-spp outputs must
be byte-identical. Reports separate raw, temporal and final filtered MSE over
all rough receivers, moving ideal-hit receivers and newly revealed pixels.
These finite-reference snapshots do not measure complete temporal flicker or
prove absence of ghosting. Step-motion tests check history rejection, while an
801×451 resize checks edge groups and preservation of the policy and heatmap.

Ten live timing runs compare fixed 1/2/4 and adaptive 2/4 in forward/reverse
order. Each submits 160 frames without verification readback; the first 32
completed measurements are discarded. The report retains per-run trace medians
and pooled median/p95 intervals. GPU measurements include allocation overhead
and may be affected by laptop clock variation and divergent sample loops.
Artifacts and `report.json` are written under
`build/reflection-adaptive-validation`. The analyzer requires NumPy.

## Initial measurements

On the RTX 4050 Laptop GPU, all 420 correctness frames passed Vulkan
synchronization validation and the existing CPU history/receiver checks. Offline
validation additionally reconstructs integer quotas from the exported weights.
Fixed and adaptive 1-spp outputs are byte-identical at all three checkpoints;
the fixed 1-spp frame-8 outputs also match the preceding committed ablation.

Final filtered MSE ratios (adaptive / fixed, lower is better):

| Frame | Budget | All rough | Moving ideal-hit | Newly revealed |
| --- | --- | --- | --- | --- |
| 8 | 2 | 0.99455 | 1.01222 | 1.20849 |
| 16 | 2 | 0.98742 | 1.00568 | 0.96109 |
| 32 | 2 | 0.95081 | 1.01235 | 0.94913 |
| 8 | 4 | 0.98602 | 1.01521 | 0.99878 |
| 16 | 4 | 0.96784 | 0.99274 | 0.94025 |
| 32 | 4 | 0.97199 | 0.98523 | 0.86619 |

Whole-image rough-region error improves in these snapshots, but this hides
regressions in the moving reflected object and an early newly revealed region.
The small disocclusion masks and finite references limit generalization. A
variance proxy that also responds to real detail, delayed motion information
and changing per-pixel sequence lengths all warrant further investigation.

| Mean budget | Fixed trace median ms | Adaptive trace median ms |
| --- | --- | --- |
| 1 | 0.094208 | Exact sampling control; not separately timed |
| 2 | 0.132720 | 0.135440 |
| 4 | 0.211968 | 0.231312 |

There are 254 retained samples per timed variant. Adaptive 2-spp per-run medians
are 0.135264 and 0.135552 ms, versus fixed 0.135168 and 0.131072 ms. Adaptive
4-spp per-run medians are 0.243200 and 0.222208 ms, versus fixed 0.216288 and
0.209920 ms. The trace interval includes allocation and variable-loop execution;
it shows no demonstrated tracing speedup. Changes in the other passes and
laptop clocks make a lower pooled total in one configuration insufficient
evidence of an overall optimization. These results do not establish a useful
equal-quality speedup, so the policy stays experimental and disabled by default.
