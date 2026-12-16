# Conservative temporal reconstruction of rough reflections

A separate [rigid reflected-hit experiment](reflection-hit-motion.md) now tests
translation-aware lookup on one moving checkerboard object. The regular
workbench path below continues to use receiver reprojection and hit rejection.

An additional opt-in [skinned hit-history experiment](reflection-skinned-history.md)
uses barycentric correspondence through previous submitted triangle positions.
The receiver-only path described below remains the default.

The rough-reflection path has two opt-in temporal modes. `static` retains the
finite-sample running-mean experiment and resets the whole image when the camera
or pose changes. `motion` reprojects the demo's static floor receivers while the
camera and character move. Both feed the existing three-scale spatial filter;
the Raw output still shows the original ray samples. Temporal history remains
off by default and the fixed-pose comparison presets explicitly disable it.

## Reconstruction and rejection

The compute stage reconstructs each rough receiver's world position from depth
and the current inverse camera matrices, then projects it through the previous
submitted view-projection matrix. Nearest-texel history lookup avoids mixing
unvalidated receivers. History is rejected when the projected point is outside
the previous frustum, its roughness tag differs, or the stored world position
differs by more than `0.02 + 0.002 * cameraDistance` scene units. These thresholds
are tuned to this demonstration scene, not a general renderer scale policy.

A deterministic ideal reflection ray supplies a hit normal and distance. A
geometry/environment transition rejects history. Geometry history additionally
requires a normal dot product above 0.95 and a distance difference below
`0.03 * max(1, currentHitDistance)`. This catches some reflected animation and
occlusion changes even though the floor itself has zero motion.

Accepted RGB history is clipped to the current 3×3 RGB minimum/maximum among
neighbors with matching roughness. Each pixel owns an age, capped at eight;
the current sample has weight `1 / age`. Rejected pixels restart at age one.
Sharp and invalid pixels and all diagnostic alpha tags remain exact copies.
This clipping is deliberately biased and can remove detail as well as outliers.

Camera and animation time are excluded from the motion-mode whole-frame key.
Projection, lighting, material/render settings, animation clip and sampling
changes still reset it. Explicit seeks, skinning discontinuities and camera
resets invalidate it through `ResetMotionHistory`. State and previous matrices
advance only after a submitted frame. Renderer rebuilds preserve controls and
start with fresh history resources.

Three extra full-resolution RGBA32F images store current receiver position/age,
previous receiver position/age and previous hit guide: 48 bytes per pixel, plus
three history copies in the temporal interval (including the existing color
copy). The current implementation allocates these resources and records copies
even when temporal history is off. Measure the complete interval and frame cost;
this is a quality feature rather than a demonstrated speed optimization.

## Try it

In the workbench select **Rough reflections → Filtered / 1 spp → Unlock
animation**, then enable **Motion temporal history**. Orbit the view while the
character animates. A preset comparison disables history again. The Q shortcut
toggles motion history in the workbench; CLI Q uses the selected temporal mode.

```powershell
.\build\Release\VulkanRenderingLab.exe --rough-reflection-scene `
  --animated-scene assets/models/character/character.glb --animation Hello `
  --paused --reflection-samples 1 --reflection-temporal on `
  --reflection-temporal-mode motion
```

`--paused` freezes lighting, not character animation. Use `--animation-time 0.5`
for a fixed pose. Select `--reflection-temporal-mode static` for the previous
running-mean baseline. Enable `--verify-ray-query` for readback verification.

## Repeatable checks

```powershell
.\tools\verify-reflection-reprojection.ps1
.\tools\verify-rough-workbench.ps1
ctest --test-dir build -C Release --output-on-failure
```

The reprojection script runs four deterministic 24-frame 640×360 sequences:
fixed pose, animation, camera orbit, and combined animation/orbit. Each 1 spp
temporal sequence is compared with a matching 256 spp single-frame estimate in
linear HDR, separately for roughness 0.27 and 0.55. The reference has finite-sample
noise and is not ground truth. Final-frame MSE does not measure temporal flicker
or guarantee absence of ghosting throughout a sequence. `quality.json`, HDR
dumps, screenshots and full logs are written below
`build/reflection-reprojection-validation`.

Readback independently reconstructs history lookup, rejection, clipping, blend
and age on CPU, and checks finite outputs and unchanged tags. Points within
0.002 pixel of a lookup boundary are counted separately because CPU/GPU fused
operations can select adjacent texels; they are excluded from exact blend/age
comparison. All remaining pixels use a relative tolerance of 2e-5. Logs report
reuse, rejection, reflected-hit rejection, boundary count and maximum checked
error. Additional sequences exercise enable/disable, sample/guidance changes,
animation controls and window rebuilding under Vulkan synchronization validation.

Validation on 2026-12-02 with an NVIDIA GeForce RTX 4050 Laptop GPU produced the
following final-frame temporal/raw MSE ratios (lower is better):

| Sequence | Roughness 0.27 | Roughness 0.55 |
| --- | ---: | ---: |
| Fixed pose | 0.054 | 0.041 |
| Animated character | 0.055 | 0.041 |
| Camera orbit | 0.471 | 0.196 |
| Character + camera | 0.471 | 0.188 |

The combined-motion final frame reused 64,165 rough pixels and rejected 18,568;
17,642 candidates failed reflected-hit consistency. Its 654 projection-boundary
pixels were separately counted. The ten GPU cases passed CPU checks and Vulkan
synchronization validation. These are scene-specific quality measurements under
instrumentation, not a performance benchmark or a temporal ghosting score.

## Limits

This is receiver reprojection with conservative reflected-hit rejection, not
reflected-object motion-vector reprojection. It assumes the rough receivers are
the demo's static planar panels. The ideal guide does not represent every ray in
a broad GGX lobe; geometry, material or lighting changes outside that guide can
still leave lag or residual trails. Similar-distance surfaces can pass rejection.
Nearest lookup and RGB clipping can shimmer or lose detail. Arbitrary moving
receivers, reflection-space motion, moments/variance filtering and unbiased
temporal reconstruction require further work.

## History diagnostics and same-frame comparison

The rough-reflection inspector provides **Shaded result**, **History length**,
**History rejection**, and **Raw | Spatial | Temporal**. Diagnostic views override
the Raw/Filtered output selector on reflection receivers. Turn on reflections and
return to final shading if a separate scene diagnostic is active. The history
switch stays explicit: selecting a diagnostic does not enable accumulation.

History length maps accepted age from blue to yellow (eight frames in motion
mode, 64 in static mode); gray means no history was reused this frame. Rejection
colors encode the first failing test in the temporal compute stage:

| Code | Meaning | Color |
| ---: | --- | --- |
| 0 | Invalid receiver | Black |
| 1 | Sharp receiver, copied exactly | Dark gray |
| 2 | Temporal history disabled | Gray |
| 3 | First frame or whole-frame reset | Blue |
| 4 | Previous projection outside the frustum | Amber |
| 5 | Missing or mismatched receiver world position | Red |
| 6 | Roughness tag mismatch | Magenta |
| 7 | Reflected hit normal/distance/classification changed | Orange |
| 8 | History accepted | Green |

The split view divides the visible viewport into three equal vertical regions;
it does not repeat or rescale the camera image. Left uses current raw samples,
center runs the spatial filter directly on those samples, and right filters the
temporal result. All three share the same frame, rays, lighting and pose. With
temporal history disabled, center and right use equivalent filtering. Workbench
labels and separators identify each region. Fixed-pose comparison presets return
to Shaded result; window/AO rebuilds preserve the chosen diagnostic and reset
history. Reset showcase clears the diagnostic selection.

The spatial-only branch uses three additional filter dispatches in split mode.
They return immediately in other views. Three more full-resolution RGBA32F
images store status/age/tag, spatial-only output and presentation (48 bytes per
pixel beyond the motion-history images). The presentation write and status write
remain active outside split mode; their cost belongs to the existing spatial and
temporal intervals. Split timings include the extra filtering and are not normal
rendering benchmarks.

```powershell
.\build\Release\VulkanRenderingLab.exe --rough-reflection-scene `
  --animated-scene assets/models/character/character.glb --animation Hello `
  --paused --reflection-samples 1 --reflection-temporal on `
  --reflection-temporal-mode motion --reflection-view rejection
.\tools\verify-reflection-diagnostics.ps1
```

`--reflection-view` accepts `result`, `history`, `rejection` and `split`. Readback
verification independently checks rejection codes, age/tag preservation,
diagnostic colors and each split pixel's selected HDR source. The eight-case
script covers moving views, disabled history, static history, odd dimensions,
window resize and AO-resolution rebuilds. It compares raw, temporal, filtered and
status dumps byte-for-byte across the four views, and checks that spatial-only
equals temporal-disabled filtering while differing from active temporal output.
Vulkan synchronization validation is enabled throughout. Artifacts are written
below `build/reflection-diagnostics-validation`; status dumps contain four
float32 channels `(reason, age, hitMotionAttempt, roughnessTag)`. The third channel
is zero outside the separate rigid-hit experiment. Spatial-only dumps are emitted
only in split mode. The workbench regression additionally captures all three
diagnostics and checks persistence and reset behavior.
