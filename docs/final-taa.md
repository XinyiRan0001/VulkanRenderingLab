# Basic final-frame TAA

The renderer now has an optional final-frame temporal anti-aliasing pass,
separate from temporal AO and reflection-history reconstruction. It is disabled
by default. This first version operates on the tone-mapped scene image before
the independent Dear ImGui submission; it is not an HDR temporal upscaler.

```powershell
# Animated opaque geometry, without ray-reflection history ambiguity
.\build\Release\VulkanRenderingLab.exe --animated-scene assets/models/character/character.glb --animation Hello --taa on
# Same setup without TAA
.\build\Release\VulkanRenderingLab.exe --animated-scene assets/models/character/character.glb --animation Hello --taa off
# Existing workbench with the optional pass
.\build\Release\VulkanRenderingLab.exe --workbench --taa on
```

## Data flow

1. An eight-phase Halton projection offset changes the raster sampling position
   by less than half a pixel per axis. The finite cycle has zero mean. The same
   jittered projection feeds forward rendering, depth and motion generation.
2. The motion prepass runs when needed even if AO is disabled. Its vectors
   already include current/previous projection jitter and skinned vertex motion.
3. The scene image is copied into an sRGB sampled image. Current-frame bilinear
   reconstruction samples at `pixel + currentJitter`, resolving the observation
   back onto the unjittered output grid.
4. History coordinates use motion plus
   `(currentJitter - previousJitter) / imageSize`, because color history is stored
   on that unjittered grid. Jitter compensation is applied once.
5. Each history bilinear tap checks bounds, age, instance identity and expected
   previous device depth from the motion buffer. The depth tolerance is
   `max(2e-5, .005 * (1 - expectedDepth))`. Half-precision normal-buffer distance
   is diagnostic only and does not decide history depth validity.
6. At least 1% of the kernel must have valid support. Accepted RGB is normalized
   over valid taps and clipped to the current reconstructed 3×3 RGB range. Age
   retains only valid weighted support, capped at eight. Motion reduces the
   history coefficient, whose maximum is 7/8. Rejected history copies the
   reconstructed current RGB exactly.
7. Current color/geometry history is copied after compute reads complete, and
   the result is blitted to the swapchain. ImGui is rendered afterwards.

Explicit motion-history resets, large camera-position jumps (over one world
unit), changed projection scale and changed exposure/shadow/lighting settings
reset accumulation. Resize/scene rebuilds create fresh history. State and
jitter phase advance on submitted frames. Rendering diagnostics suspend jitter
and accumulation for the supported diagnostic modes.

## Reflection protection and scope

Primary-surface motion cannot track a character reflected in a stationary
mirror. The motion prepass tags draws whose material has `rayMirror` set.
A quarter-unit fraction in signed motion W carries this reactive flag;
`floor(abs(W))` retains the original instance identity. The tag is enabled only
when TAA requests motion data. Mirror receivers reject color history, while
primary skinned geometry and ordinary PBR objects remain eligible even when
they share an instance with the mirrors. Sky has no supplied motion and copies
the reconstructed current sample.

The standalone rigid-hit experiment is not combined with this pass. Visiting
the rigid lab from a TAA-enabled workbench suspends TAA accumulation there.
Material/lighting inspection and prepass/reflection diagnostic modes also
bypass accumulation. Other legacy geometry overlays are not TAA quality tests.

This version uses display-referred color after the scene's tone mapping and
swapchain texture decoding. RGB clipping, bilinear reconstruction and rejection
can soften detail or lose useful history. It does not implement sky rotational
motion, reflected-lobe motion, generalized reactive classification for all
changing materials, sharpening, HDR history or a general camera-cut detector.
The current material flag protects the renderer's explicitly marked Ray Query
mirror receivers.

## Validation

```powershell
.\tools\verify-taa.ps1
```

The script checks a held pose, simultaneous camera/character motion, large
camera cuts, off/on cycling, explicit history reset, ray-scene protection, a
motion-only prepass with AO off, motion-vector CPU verification, and workbench
resizing. Vulkan synchronization validation is enabled. All captured values
must be finite, confidence/age stay bounded, and rejected history must copy
the reconstructed current value exactly.

An independent NumPy implementation checks per-tap rejection, clipping,
age, weight and RGB against exported GPU data on every captured frame.
Discontinuous float cutoffs are counted separately: 0.0002-pixel projection
edges, 2e-8 device-depth cutoffs, and support-cutoff margins scaled by float
epsilon and image size. Exclusions are limited to at most 1% of frame pixels
(or 16 for very small images). They are still included in finite/copy checks
and image-quality metrics. Exceeding the limit fails the test.

At 321×181, a stationary 32-frame sequence is compared with a matched
1284×724 no-jitter current-frame rendering averaged down in linear color.
That is a finite 16-sample-per-output-pixel reference, not ground truth. The
report separately measures reference MSE and frame-to-frame differences after
the first eight frames. Lower temporal difference alone could indicate blur;
both error and detail should be inspected. A zoom comparison is generated too.

Analysis requires NumPy, Pillow and Matplotlib. Captures and `report.json` go
under `build/taa-validation` by default. The test's off/on cycle retains the
allocated postprocess/copy path, so it is a visual/reset check rather than a
performance baseline. Use a separate `--taa off` process to omit the pass.

For individual bounded captures, use `--taa-dump prefix`. Files are named
`prefix.generationN.frameM.{raw,result,status,geometry,motion}.f32` with four
little-endian float channels. A new generation is used after context rebuilds,
so resize/reload captures do not overwrite earlier frames. Raw is the current
unjittered bilinear reconstruction before history blending, not the native
jittered swapchain pixel. Status contains reason, coefficient, age and instance
identity; geometry contains device depth, identity, diagnostic view distance
and valid age. Reasons are background=0, reset/off=1, invalid projection=2,
geometry rejection=3, reused=4 and protected mirror material=5.

## GPU/resource boundaries

The optional pass currently uses six RGBA32F images plus one sRGB input image
(about 100 bytes per pixel), and an additional 80 bytes per pixel of host
readback when dumping. Conservative all-command barriers favor a clear first
implementation over minimal synchronization overhead. The existing main-pass
GPU interval includes the TAA copy, compute, history transfer and presentation
blit. No separate TAA timing region or speedup claim is introduced. Benchmark
capture modes reject TAA combinations to preserve existing experiment schemas.
The ordinary TAA-off path has no TAA allocation or dispatch.

## Initial measured results

The held-pose test uses the existing Hello character scene at 321×181, frozen
at 0.52 seconds, with a fixed camera/light. Across frames 9–32:

| Measurement | Value |
| --- | --- |
| TAA-off MSE against finite high-resolution reference | 0.000124792 |
| Current unjittered reconstruction MSE against reference | 0.000106149 |
| TAA result MSE against reference | 0.000094735 |
| TAA / off reference-MSE ratio | 0.75914 |
| TAA / reconstructed-current reference-MSE ratio | 0.89247 |
| TAA / reconstructed-current frame-difference-MSE ratio | 0.81718 |

This test shows roughly 24% lower reference MSE than the unjittered TAA-off
rendering. Current-frame reconstruction accounts for some of that difference;
history blending reduces the remaining reference MSE by about 11% and temporal
frame-difference MSE by about 18%. These are scene-specific finite-reference
measurements, not a general perceptual quality or performance guarantee.

The combined renderer/locomotion checkout passes all 23 CTest targets. The TAA
suite independently reconstructs its original 113 dumped frames and adds a
12-frame disable/resize scenario: the first three post-resize disabled frames
must retain zero jitter, invalid history and exact current-color copies. Runtime
enabled state is restored across renderer rebuilds. Large-camera-cut frames reused no history; ordinary motion and primary
geometry in the ray scene did reuse history, while tagged mirror receivers did
not. Existing workbench and reflection-lab regressions passed, and TAA-off
default raw/temporal/filtered reflection captures remained byte-identical.
