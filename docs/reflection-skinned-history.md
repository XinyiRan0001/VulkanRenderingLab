# Skinned planar reflection history experiment

This opt-in extension tracks the ideal reflection guide through GPU-skinned
triangle deformation on the static `y=0` rough floor. It is separate from the
rigid translation experiment and remains disabled by default.

```powershell
.\build\Release\VulkanRenderingLab.exe --rough-reflection-scene --animated-scene assets/models/character/character.glb --animation Hello --paused --reflection-samples 1 --reflection-temporal on --reflection-temporal-mode motion --reflection-hit-reprojection on
.\tools\verify-reflection-skinned-history.ps1 -Quality
```

`--paused` freezes lighting, independently of character playback. Y switches hit
tracking; Q switches temporal history. In the Rough reflections workbench,
unlock animation, enable **Motion temporal history**, then switch **Track
reflected character motion**. Existing history-age and rejection views remain
available. Rebuilding preserves the configured tracking switch with fresh history.

## Data and reconstruction

GPU skinning already produces current and previous submitted vertex positions.
Triangle gathering retains both poses with identical topology. For each current
ideal ray hit, its barycentric coordinates interpolate the previous triangle,
producing an expected previous world hit. A new RGBA32F guide stores that point
and the dynamic material identity. It is generated now, rather than copied from
the previous image.

Reflect this expected point across `y=0` and project its virtual image through
the previous view-projection. Intersect the previous camera-to-virtual-hit ray
with the floor to obtain the expected old receiver. Validate old receiver,
roughness, material identity, world hit position and normal before reusing color.
The existing scene-scaled thresholds, 3x3 color clipping and eight-frame age cap
are retained. Fast normal rotation can reject otherwise valid correspondence.
Static/environment hits retain receiver reprojection; the rigid experiment
retains its translation-based mapping. Validity-weighted bilinear lookup is an
optional alternative using `--reflection-history-sampling bilinear`.

The guide write precedes temporal compute sampling through the existing compute
dependency. The new guide has no history copy. Submitted-pose bookkeeping and
history resets remain shared with the deformation/motion path. Triangle records
grow from 160 to 208 bytes; the additional image costs 16 bytes/pixel, including
when tracking is disabled in a rough scene. No performance improvement is claimed.

## Verification and boundaries

GPU checks cover animated and linear skinning, moving camera, split BLAS,
full gather, resize, seeking and tracking toggles. Readback checks projection,
rejection, age, clipping and blends against the CPU reconstruction. Diagnostic
readbacks are not suitable for timing comparisons.

Optional quality runs compare baseline/tracked sequences with identical raw
samples and matched 256-spp finite references at frames 8, 16 and 24. Reports in
`build/reflection-skinned-history-validation/quality.json` separate all rough
pixels, ideal character hits and a same-pixel newly revealed region proxy.
Empty regions are reported without a fabricated score. Sampled-frame MSE does
not prove absence of temporal trails or quantify perceptual flicker.

This is a single ideal-guide approximation to a rough reflection lobe. It does
not track every stochastic ray, support arbitrary/moving mirror planes, or add
variance-guided denoising. Deformation correspondence assumes stable topology.
Color history remains biased by clipping and may lose detail; evaluate the
recorded comparisons before choosing a tracking mode for a particular workload.

## Recorded quality check

At 641x361, 1 spp, `character.glb` / Hello, fixed lighting and 1/60-second
bounded animation steps, the matched 256-spp reference comparison produced these
tracked/baseline MSE ratios in the **ideal character-hit region** (below one is
lower error). Both paths use the same raw samples; temporal history is nearest
with an eight-frame cap, followed by the existing spatial filter.

| Sequence | Frame | Temporal ratio | Final filtered ratio |
| --- | ---: | ---: | ---: |
| Character motion | 8 | 0.9407 | 1.0048 |
| Character motion | 16 | 0.9643 | 1.0041 |
| Character motion | 24 | 1.0043 | 1.0024 |
| Character + camera orbit | 8 | 0.2083 | 0.8756 |
| Character + camera orbit | 16 | 0.4482 | 0.9960 |
| Character + camera orbit | 24 | 0.2161 | 0.9676 |

Camera-motion cases benefit more in this limited study; fixed-camera filtered
results regress slightly. Tracking therefore remains opt-in. These are sampled
frame errors, not a claim of universal quality improvement or measured speedup.

The newly revealed proxy also shows a limitation: at frame 8 its final-filtered
MSE ratio is 1.311 for the fixed camera (87 pixels), and 1.185 during orbit
(119 pixels). Other sampled frames vary, with some regions containing just two
pixels. Correct temporal rejection does not prevent spatial filtering from
spreading nearby reconstruction errors. Disocclusion/filter-guide behavior
needs further work before recommending this as a default quality improvement.

## Boundary protection experiment

`--reflection-boundary-filter on` (or **Protect reflection boundaries** in the
rough-reflection panel) enables a separate spatial reconstruction experiment.
It remains off by default. When either sample has a dynamic ideal hit, positive
spatial passes softly downweight different ideal-hit identities, separated world
hit positions and neighbors on opposite sides of a receiver/hit-history discontinuity. The existing hit-normal,
distance, receiver-normal and roughness guides remain in place. Soft support is
retained because a rough lobe spans ideal-hit boundaries.

Pixels near current dynamic hits with temporal rejection code 5 (receiver
mismatch) or 7 (hit mismatch) finally use a separately spatial-filtered **current-frame-only** estimate.
This prevents neighboring temporal colors from reentering these pixels after
their own history was rejected. These codes are discontinuity candidates,
including normal changes, rather than an exact disocclusion mask.

The locality test uses a 3x3 current hit-image neighborhood at four-pixel
spacing. It is not a visibility oracle and can miss fast or thin moving
reflections. Distant static/environment pairs retain their previous weights;
not every pixel in the discontinuity diagnostic triggers current-only fallback.
An earlier global guard improved the character region but regressed whole-rough
orbit errors, motivating this restriction.

Three additional raw spatial dispatches run when protection is active with
valid history; the existing spatial-only image is reused. No additional image
or ray query is required. Raw sampling and temporal history are unchanged.
Switching protection therefore does not reset temporal history. There is no
speedup claim; protection adds spatial work and can increase noise or bias.

Additional views:

- `--reflection-view hits`: dynamic material / static / environment classes.
- `--reflection-view confidence`: pre-clipping history blend weight `1-1/age`,
  zero for rejected history; a heuristic weight rather than an error estimate.
- `--reflection-view disocclusion`: receiver/hit discontinuity candidates.

The verifier checks diagnostic colors and exact current-only fallback equality.
Quality runs include a guarded configuration, assert byte-identical raw,
temporal and status images against tracking without protection, and write
`boundary-quality.json` with all-rough, character, newly-revealed proxy and
history-discontinuity region errors. Static history, disabled history and first
frames bypass active protection. Resource reconstruction preserves its switch.

Launch the final walking character with tracking/protection and hidden playback
overlay using `.\tools\run-reflection-boundaries.ps1`. Add `--reflection-view
hits`, `confidence` or `disocclusion` for the diagnostics, or use the workbench
checkboxes for live protection comparisons.

The restricted guard's recorded guarded/tracked final MSE ratios are:

| Sequence | Frame | All rough | Character ideal hits | Newly revealed proxy (pixels) |
| --- | ---: | ---: | ---: | ---: |
| Character motion | 8 | 0.9856 | 0.7140 | 0.6905 (87) |
| Character motion | 16 | 0.9811 | 0.7159 | 1.6529 (2) |
| Character motion | 24 | 0.9817 | 0.7260 | 15.6851 (2) |
| Character + camera orbit | 8 | 0.9915 | 0.7937 | 1.1402 (119) |
| Character + camera orbit | 16 | 0.9917 | 0.8255 | 1.1186 (45) |
| Character + camera orbit | 24 | 0.9972 | 0.8857 | 1.2701 (44) |

All-rough and character errors improve in these six sampled frames, but the
revealed proxy still regresses in five. The two-pixel regions are particularly
unstable. Protection is not a complete solution to disocclusion or temporal
flicker, and remains opt-in. No uninstrumented timing study was added here.
