# Variance-guided reflection reconstruction

Open **Launch Workbench.cmd**, choose **Rough reflections**, and expand
**Ray-query reflections**. **Preview variance filter** enables live animation,
fixed 1-spp tracing, skinned-hit motion history and variance-guided reconstruction.
The preview also stops automatic light orbit, because changing lighting resets
the current history policy. Character animation remains live.
No command-line arguments are needed. The preview disables the separate boundary
guard so its effect is not confused with variance reconstruction.

Use **Variance-guided filter** to compare against the fixed filter, **Smoothing
strength** to widen luminance support, and **Variance floor** to avoid treating
nearly constant/young estimates as noiseless. Buttons select the reconstructed
result, reconstruction variance, and variance-source views. Blue source pixels
use young/spatial-bootstrap statistics; green uses temporal statistics; gray has
no eligible statistics. Sliders preserve history; enabling/disabling collection
resets history through the render-state key. Resize preserves configured values
and starts with fresh resources/history. Showcase reset restores defaults.
**Noise-aware edge weights** selects the revised reconstruction; uncheck it to
compare the retained legacy algorithm without resetting color/moment history.

## Estimator and filter

The trace shader separately enables moment collection from adaptive ray
allocation. The existing RGBA32F moments and history images store luminance mean,
squared-luminance mean, age (up to 32), and the validated history texel index used
by readback checks. History uses the conservative nearest receiver/reflected-hit
validation, independently of optional bilinear color history. Invalid history
restarts statistics at one sample. Disabled color history still permits
current-frame spatial variance estimation, without moment-history reuse.

The variance proxy is `max(E[L^2] - E[L]^2, 0)`. Mature statistics divide it by
`min(age, 8)` to approximate residual noise in the color accumulator. This is
heuristic: samples can be correlated, color history is clipped, and 32-sample
statistics do not make the eight-frame color accumulator unbiased.

Before age four, a current 3x3 neighborhood supplies a bootstrap variance, using
matching roughness, hit identity and compatible hit normals. It gradually blends
to the temporal proxy. A configured floor keeps the denominator positive. The
spatial-only comparison and boundary fallback bootstrap from current colors only.

In the retained legacy mode, each a-trous tap additionally receives a luminance weight:

```
exp(-abs(Lcenter - Ltap) /
    max(strength * sqrt(max(varianceCenter + varianceTap, floor)), 0.0001))
```

High uncertainty admits more smoothing; stable luminance differences receive
less cross-edge support. Young taps conservatively use the center's bootstrap
estimate. Receiver and reflected-hit guides remain active. Tap counts, radii and
ray count are fixed; reconstruction adapts weights rather than allocating rays.
The variance proxy is not propagated between a-trous scales. This is an
experimental reconstruction pass, not a complete SVGF implementation.

No new images are allocated. Moment collection, history copies and additional
neighborhood/weight calculations add work; no speedup is claimed. The feature
remains opt-in pending evaluation across more scenes and motion sequences.

## Verification

`ReflectionVarianceTests` covers bootstrap startup, mature-statistic selection,
nonnegative floors, effective age bounds, constant-signal preservation and
monotonic uncertainty/strength behavior. GPU readback checks moment recurrence,
history validity and diagnostic colors against CPU estimates. Verification cases
include motion, bilinear color history, history disabled and renderer rebuilds.

The existing deterministic quality suite accepts `-QualityModes variance` and
writes `variance-quality.json`, using matched fixed-spp tracked and 256-spp finite
reference captures. It requires identical raw and temporal RGB data so the
comparison isolates reconstruction. Regional sampled-frame MSE does not prove
absence of flicker, trailing, detail loss or disocclusion regressions.

## Runtime controls and cached commands

Uniform updates alone cannot add an image copy to an already recorded command
buffer. Runtime changes to variance collection or adaptive-moment policy wait
for the renderer fence and re-record the copy policy from live controls.
Reconstruction-strength/floor changes update uniforms without re-recording.
This prevents a UI-only failure where color history accumulates but moments
remain at age one because their history copy was never recorded.

The UI exposes whole-frame history count and reset category. These describe
global history validity, not per-pixel moment age. The variance-source view
independently shows whether each eligible pixel reached mature statistics.
The runtime off/on regression requires mature moment counts after reenabling,
rather than accepting a finite but permanently young image.

## Legacy mode measurements

After the runtime-copy fix, fixed 1-spp / strength 4 / floor 0.0001 produced the
following final reconstruction MSE ratios against the fixed filter, using the
same raw/color-history data and matched 256-spp finite references:

| Sequence | Frame | All rough | Character ideal hits | Newly revealed proxy |
| --- | ---: | ---: | ---: | ---: |
| Character motion | 8 | 0.9856 | 0.8414 | 1.5807 |
| Character motion | 16 | 1.0094 | 0.8621 | 1.1947 |
| Character motion | 24 | 1.0200 | 0.8775 | 1.5866 |
| Character + camera orbit | 8 | 1.1178 | 0.9867 | 1.4171 |
| Character + camera orbit | 16 | 1.0751 | 1.0885 | 1.2777 |
| Character + camera orbit | 24 | 1.1519 | 1.2160 | 1.4036 |

Below one is lower error. The fixed-camera character region improves, but most
whole-rough and all sampled newly revealed regions regress. These snapshots
do not establish a general improvement, and the feature stays off by default.
The spatial bootstrap includes signal variation; the residual-variance proxy,
ideal-hit motion approximation and lack of per-scale variance propagation need
further evaluation. No FPS/speedup claim follows from instrumented validation.

## Noise-aware revision

The revised weight does not treat all observed luminance differences as signal:

```
deviation = sqrt(max(varianceCenter + varianceTap, floor))
signalDifference = max(0, abs(Lcenter - Ltap) - 2 * deviation)
edge = exp(-signalDifference / max(strength * deviation, 0.0001))
confidence = clamp((min(momentAgeCenter, colorAgeCenter,
                        momentAgeTap, colorAgeTap) - 1) / 7, 0, 1)
weightLuminance = mix(1, edge, confidence)
```

The two-deviation tolerance is a heuristic, not a Gaussian significance test or
coverage guarantee for heavy-tailed GGX samples. Young or rejected color history
does not earn confidence merely because the moment accumulator is older.
Spatial-only/raw fallback passes use zero confidence, retaining the fixed
geometry-guided filter rather than manufacturing edges from a single frame.

For mature centers, a compatible 3x3 moment neighborhood supplies a conservative
variance lower bound: the estimate is at least both the center variance and the
local mean. Tap variance is bounded below by the center estimate. This fills
spuriously low-variance holes without suppressing high estimates. Roughness,
ideal-hit identity and hit-normal compatibility restrict the neighborhood.

No additional images or rays are added. Local-statistic reads add GPU work;
this is a quality experiment, not a demonstrated speed optimization. Per-scale
variance propagation is still not implemented. Quality comparisons preserve
identical raw samples, temporal colors and moment inputs between the two variance
variants before comparing regional final-image errors.

At fixed 1 spp, strength 4 and floor 0.0001, the revised comparison produced
these final MSE ratios to the fixed-filter baseline (below one is lower error):

| Sequence | Frame | Legacy / fixed, all rough | Noise-aware / fixed, all rough | Noise-aware / fixed, character | Noise-aware / fixed, revealed proxy |
| --- | ---: | ---: | ---: | ---: | ---: |
| Character motion | 8 | 0.985599 | 0.999688 | 0.987187 | 1.004620 (87 px) |
| Character motion | 16 | 1.009416 | 0.999572 | 0.994367 | 1.005611 (2 px) |
| Character motion | 24 | 1.019955 | 0.999394 | 0.993787 | 1.003667 (2 px) |
| Character + camera orbit | 8 | 1.117761 | 1.003315 | 1.000204 | 1.002485 (119 px) |
| Character + camera orbit | 16 | 1.075058 | 1.001767 | 1.000796 | 1.004147 (45 px) |
| Character + camera orbit | 24 | 1.151889 | 1.001707 | 1.002081 | 1.004524 (44 px) |

The revision substantially reduces the legacy regressions in the camera-motion
cases, largely by behaving more like the fixed filter in uncertain regions.
It also gives up much of the legacy fixed-camera character-region improvement.
Results are close to the fixed baseline, not evidence of a large general
quality gain. Revealed-proxy ratios still exceed one in these frames, and
two-pixel regions are not stable statistics. The master filter remains off by
default; the revised weight is selected when the user enables the experiment.

Native workbench testing verified that switching **Noise-aware edge weights**
leaves mature statistics intact. The workbench is left in the revised shaded
preview; the existing source/variance views remain usable for inspection.
