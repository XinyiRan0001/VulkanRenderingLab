# Rigid reflected-hit reprojection experiment

This opt-in experiment asks whether a moving reflected surface can reuse history
at its previous reflected position instead of only reprojecting the floor and
rejecting changed hits. It uses a translating checkerboard box above the static
`y=0` floor, with a fixed camera and light. It does not extend the character's
reflection path or enable reflected motion in the normal workbench.

## Run and compare

```powershell
.\tools\run-reflection-motion.ps1
.\tools\run-reflection-motion.ps1 -Baseline
.\tools\run-reflection-motion.ps1 -View rejection
```

Y toggles rigid hit reprojection; the window title and console identify its state.
F5 selects nearest or [validity-weighted bilinear history](reflection-history-sampling.md).
The default remains nearest; `run-reflection-motion.ps1 -History bilinear` starts
the alternative sampler explicitly.
Changing it starts fresh history. Q toggles reflection temporal history and B
switches the displayed Raw/Filtered result. Keep the default camera and light for
a controlled comparison. The default box translation is
`x = 0.7 * sin(2*pi*time/3)`. Bounded runs advance at 1/60 second per frame,
starting at time zero. `--reflection-object-offset x` holds a fixed position.

Equivalent CLI:

```powershell
.\build\Release\VulkanRenderingLab.exe --reflection-motion-scene `
  --reflection-hit-reprojection on --reflection-samples 1
```

`--reflection-hit-reprojection off` selects the existing receiver reprojection
and conservative hit rejection. The experiment stays separate from the character
and workbench scene catalog. It supplies reflected motion only: primary-surface
vertex motion vectors and temporal AO are unavailable here. Raster depth, spatial
AO, raster shading and ray traversal still use the current geometry.

## Mapping a current hit into previous reflection history

The deterministic ideal reflection guide stores a barycentrically interpolated
world hit position. For the one translating object, with submitted translations
`Tcur` and `Tprev`:

```
Pprev = Pcur - (Tcur - Tprev)
Vprev = (Pprev.x, -Pprev.y, Pprev.z)
uvprev = project(previousViewProjection, Vprev)
t = -Cprev.y / (Vprev.y - Cprev.y)
Rprev = Cprev + t * (Vprev - Cprev)
```

`Vprev` is the previous virtual hit behind the mirror plane. Its projection gives
the old floor pixel; `Rprev` is the corresponding receiver point. Receiver
validation must compare stored geometry with `Rprev`, rather than the current
floor point, because correct reflected motion can move between floor pixels.

The lookup rejects points outside the previous frustum or valid plane geometry,
missing receivers, roughness changes, material changes, inconsistent normals,
and inconsistent previous world hit positions. Normal agreement must exceed
0.95, and the previous hit-position error must stay below
`0.03 + 0.005 * currentReceiverCameraDistance` scene units. The existing receiver
tolerance, 3×3 color clipping and eight-frame age cap remain in place. Static
hits and environment use the original receiver-history path.

The moving mesh occupies a contiguous vertex prefix. The CPU translates it only
after the preceding fence, then compute gathers these same vertices into ray
triangles and refits BLAS/TLAS. CPU raster/ray checks compare against the submitted
vertex snapshot, not the next frame's uploaded positions. Triangle metadata
preserves moving-object membership and material ID through gathering. Translation,
previous camera and history state advance only on submission; rebuilding starts
fresh history at the current pose.

Two additional RGBA32F images store current/previous hit positions (32 bytes per
pixel). These guides and their history copy are shared by the on/off paths and
currently remain allocated and written in all rough-reflection scenes. The A/B
timings therefore compare the lookup algorithms with shared guide-generation
cost; they do not measure the total renderer overhead versus the previous commit.

## Verification and measurements

```powershell
ctest --test-dir build -C Release --output-on-failure
.\tools\verify-reflection-hit-motion.ps1 -SequenceQuality
```

Analytic tests check mirror projection, the reflection law, translation,
out-of-frustum rejection and the dynamic/static scene partition. GPU readback
independently checks history coordinates, receiver/hit consistency, age, tags,
clipping and blends. Projection-boundary exclusions retain the existing 0.002
pixel rule. Synchronization validation and raster/ray geometry checks run for
all correctness sequences, including stationary invariance, toggling, window
resize, split BLAS and AO-resolution rebuilds.

The quality runs use 641×361, 1 spp and matching 256 spp current-frame estimates.
The reference is finite-sample single-bounce transport, not ground truth. The
optional sequence study compares frames 8, 16, 24 and 32 using the same pose,
camera and raw samples for both algorithms. It measures temporal-only and final
temporal-plus-spatial RGB errors separately for all rough pixels, moving ideal
hits and newly revealed pixels. The latter is a small disocclusion error proxy,
not a complete measure of temporal trails or flicker.

Four separate 160-frame timing runs omit verification/readback and use balanced
off/on/on/off order. Analysis discards the first 32 completed frames and reports
median/p95 GPU trace, temporal, spatial and total intervals. The CSV frame index
identifies the previously completed submission; the last submission is not
included because its timing has not been observed inside the loop. CPU geometry
uploads and CPU frame time are outside these GPU intervals.

Artifacts and `report.json` are written below
`build/reflection-hit-motion-validation`. `.hit.f32` stores `(worldX, worldY,
worldZ, identity)`: identity 0 is invalid, -1 is environment, 1 is static, and
`2 + materialId` denotes this one moving object. `.previous-hit.f32` contains the
preceding submitted guide;
on a first frame it is zero-filled and `previous_hit_valid` is false, so reusing
a dump prefix cannot silently preserve an older guide. Status channel Z marks an attempted hit-motion lookup;
it remains zero for the ordinary receiver path. Other rejection codes retain
their existing meaning.

## Recorded result, 2026-12-02

On an NVIDIA GeForce RTX 4050 Laptop GPU, the measured hit/baseline MSE ratios
were as follows. Values below one favor hit reprojection. Frame counts are
one-based; the last pose is sampled at `(frameCount-1)/60` seconds.

| Frame count | Moving-hit temporal only | Moving-hit final filtered | All-rough final filtered | Newly revealed final filtered | Newly revealed pixels |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 8 | 1.160 | 0.669 | 0.987 | 0.780 | 149 |
| 16 | 0.911 | 0.570 | 0.976 | 0.808 | 116 |
| 24 | 1.738 | 0.657 | 0.982 | 0.839 | 99 |
| 32 | 1.205 | 0.661 | 0.982 | 1.216 | 27 |

The final filtered moving-hit region improved by about 33–43% at these four
samples. The temporal-only intermediate often regressed, and newly revealed
pixels regressed at frame 32 after spatial filtering. That last mask contains
only 27 pixels, so its ratio is particularly sensitive to finite-reference noise.
The disocclusion temporal-only result matched baseline at all four samples.
Stationary on/off raw, temporal and filtered outputs matched byte-for-byte.
These observations support retaining the prototype for investigation rather
than replacing the normal receiver-history path.

The balanced timing runs retained 254 post-warmup samples per variant:

| Variant | Temporal median / p95 (ms) | Total median / p95 (ms) |
| --- | ---: | ---: |
| Receiver baseline | 0.082144 / 0.094048 | 0.889456 / 0.912128 |
| Rigid hit lookup | 0.077232 / 0.081312 | 0.852288 / 0.863872 |

Individual temporal run medians were 0.091712 and 0.074752 ms for baseline,
and 0.079872 and 0.074464 ms for hit lookup. Run-to-run variation exceeds the
apparent pooled temporal difference. These samples do not establish a speedup
or a precise incremental GPU cost. All intervals include the shared hit-guide
resources described above. The AS update strategy stays the same in both
variants so the study isolates history lookup.

## Limits and interpretation

This is a research prototype for one rigid translation and one planar bounce.
It does not handle arbitrary object rotation, skinned deformation, curved/moving
receivers, multiple independently moving objects or multi-bounce transport. The
ideal hit does not represent an entire rough GGX footprint. Nearest history
sampling, material boundaries and color clipping can increase noise or bias,
while the spatial stage can spread changed history into neighboring pixels.
Position-dependent lighting and secondary-surface view changes can alter radiance
even when a previous surface point is identified correctly.
Consequently, lower final-image error can coexist with worse temporal-only or
disocclusion error. Do not promote it as a universal denoising improvement or
extend it to skeletal motion solely because the geometric mapping passes tests.
