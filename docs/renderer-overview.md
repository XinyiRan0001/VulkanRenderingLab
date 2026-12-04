# Renderer systems and performance analysis

This document consolidates the renderer work completed around **BLAS/TLAS updates and Ray Query reflection performance analysis**, including the subsequent AO optimizations and portfolio workbench. It describes the current implementation. The [dated experiment report](benchmarks/ray-reflections.md) preserves individual configurations, measurements and historical decisions.

## System map

The renderer combines C++17/Vulkan resource management with GPU skeletal deformation, raster PBR, HDR image-based lighting, dynamic ray-query reflections, screen-space AO and GPU-driven visibility. The workbench presents six curated scenes: animated stylized mirrors, rough reflections, GPU visibility, the reflection sampling lab, character locomotion and shared-scene stair/platform locomotion. Existing command-line experiments remain available separately.

The animated reflection path follows:

1. Upload current pose matrices and morph weights, then compute deformed vertices and previous positions.
2. Gather dynamic triangle attributes into the ray-hit metadata buffer.
3. Update BLAS and TLAS, with dependencies between skinning, gather, acceleration-structure operations and shader reads.
4. Record geometry prepass and applicable AO/reflection passes.
5. Rasterize the main scene, including inline mirror Ray Query or the separate rough-reflection result.
6. In workbench mode, submit the interactive UI separately, outside the measured render-frame interval.

The diagram shows data dependencies, rather than separate asynchronous GPU queues:

```mermaid
flowchart LR
    Skin[GPU deformation] --> Gather[Dynamic triangle gather]
    Gather --> AS[BLAS / TLAS update]
    Skin --> Prepass[Normal / depth / motion prepass]
    Prepass --> AO[SSAO and AO filtering]
    Prepass --> Rough[Rough reflection trace and filtering]
    AS --> Rough
    AS --> Main[Main raster and inline mirror Ray Query]
    AO --> Main
    Rough --> Main
    Main --> UI[Separate workbench UI submission]
```

The foundation retains glTF loading, linear/dual-quaternion skinning, transformed or deformed-surface normals, GGX PBR, HDR environment preprocessing/IBL, hard/PCF/PCSS shadows, and material/light diagnostic modes. Existing IK, locomotion and posture tools are covered in the [detailed rendering notes](rendering-notes.md).

## Acceleration structures and animated ray queries

### Dynamic-only triangle gathering

The reference scene has 20119 triangles: 10895 animated character triangles and 9224 static scene triangles. The dynamic gather list updates only triangles referencing the animated vertex range; static triangle records retain their initialized attributes. An all-triangle path remains available for controlled comparisons.

Raster and ray-query paths consume the same GPU-deformed geometry. Previous-position storage supports motion checks. Candidate ray intersections apply alpha acceptance for cutout materials, and committed hits resolve triangle/material metadata. CPU/GPU checks validate deformation, triangle positions/normals and ray intersections.

### Combined versus split BLAS

The default uses a combined scene BLAS and one TLAS instance. An optional split path builds a static BLAS without update support and an updatable character BLAS, referenced by two TLAS instances. Only the character BLAS is refitted in split mode. Static build scratch is released after initialization; dynamic update scratch remains available.

Split mode resolves BLAS-local primitive IDs through partition metadata and the TLAS instance custom-index offset. Combined mode retains direct primitive indexing. This mapping is shared by fragment reflection, rough-reflection compute, alpha acceptance and verification paths.

The split experiment reduced BLAS update time but increased main-pass time and did not establish a whole-frame improvement. **Combined BLAS remains the default.** Split mode is an experimental comparison rather than an unconditional optimization.

### Fixed-pose update reuse

An explicit comparison mode freezes a pose, performs the first update, then reuses the acceleration structures. The reference continues updating the same stationary pose. This isolates the repeated update-chain cost. It does not demonstrate that AS updates can be skipped during animation, nor implement general automatic deformation-change detection.

See the [original experiment archive](benchmarks/data/ray-reflections/README.md) for reflection on/off, fixed-pose reuse, gather and BLAS captures.

## GPU memory placement and synchronization

Four independently selectable buffer policies now default to device-local memory:

| Buffer | GPU consumers and implementation |
| --- | --- |
| Ray triangle metadata | Gather writes and ray-hit shading reads; initialized through staging |
| Deformed skinning output | Raster vertex input, dynamic gather and acceleration-structure updates; includes previous-position data |
| Original skinning input | Immutable vertex, joint/weight and morph/adjacency references; staged once |
| Morph delta / normal adjacency | Shared immutable deformation inputs used by morph and surface-normal work; staged once |

Host-visible policies remain as explicit references. Per-frame pose matrices and morph weights retain their upload path. Diagnostic readbacks use explicit copies and synchronization. Initial allocation/staging and verification copies are outside the archived steady-state performance intervals.

Memory experiments preserve descriptor layouts and record formats. Validation includes exact host/device RGB comparisons, CPU/GPU positions and normals, previous positions, motion, split-BLAS rebuilding and a separate animated joint/morph fixture. The benchmark's Hello clip has no animated morph-weight change; fixture checks establish nonzero morph correctness independently.

## GPU profiling and reproducible experiments

Schema-2 Ray Query CSV export includes existing scalar timings plus start/end offsets and active flags for 14 top-level regions: skinning, AS update, prepass, rough reflection trace/temporal/spatial, SSAO, AO blur/resolve/temporal, Hi-Z, culling/query, shadow and main. It reuses the existing 32 timestamp queries.

Gather, BLAS and TLAS timings are children of AS update. The plotting tool computes interval unions, uncovered time, overlap and signed residual without adding AS children to their parent. Active flags distinguish scheduled work from disabled regions. Shader stages that execute passthrough/copy work can remain active even when an associated visual feature is disabled.

The harness provides warmup frames, fixed animation steps, frozen lighting, repeated comparisons and rotated/interleaved orders. CSV metadata, exact argument records, logs, summaries and SHA-256 manifests preserve provenance. Complete runs are validated for sample count, frame sequence, finite durations and interval bounds. Interrupted captures are excluded from reported results.

The committed timing archives contain **84 complete captures and 84000 measured frames** across 13 experiment groups:

| Archive | Captures / measured frames | Scope |
| --- | --- | --- |
| [Ray Query / AS / memory studies](benchmarks/data/ray-reflections/README.md) | 48 / 48000 | Eight comparisons: reflection on/off, fixed-pose reuse, gather, BLAS partitioning, and four buffer policies |
| [Full-frame profile](benchmarks/data/frame-profile/README.md) | 3 / 3000 | Phase offsets, active flags, coverage accounting and visualization |
| [AO chain isolation](benchmarks/data/ao-chain/README.md) | 9 / 9000 | AO on, geometry prepass only, and both off |
| [Temporal AO disabled path](benchmarks/data/temporal-bypass/README.md) | 6 / 6000 | Compute/history work versus resolved-AO copy |
| [Shared-tile AO blur](benchmarks/data/ao-blur-tile/README.md) | 12 / 12000 | Paired comparison plus separately retained exploratory runs |
| [SSAO zero-contribution rejection](benchmarks/data/ssao-early-reject/README.md) | 6 / 6000 | Earlier rejection of non-occluding samples |

### Selected measured results

These are separate experiments on an RTX 4050 Laptop GPU at 1280 x 720, using the documented Release workloads. Values are GPU milliseconds. **Rows use different reference configurations; percentages must not be added or treated as a cumulative speedup.**

| Experiment | Measured phase before → after | Measured whole-frame mean before → after | Decision / interpretation |
| --- | --- | --- | --- |
| Dynamic gather | Gather 1.351 → 0.645 | 5.630 → 4.840 | Dynamic-only gather became the default; whole-frame change includes variation in other phases |
| Split BLAS | BLAS 0.263 → 0.171 | 4.860 → 4.861 | Lower update cost did not produce a stable whole-frame benefit; combined retained |
| Device-local triangle buffer | Gather 0.656 → 0.038 | 4.856 → 4.110 | Device-local default; startup transfer cost excluded |
| Device-local skinning output | Skinning 1.847 → 0.953 | 4.408 → 3.364 | Device-local default; gather/prepass also changed |
| Device-local original input | Skinning 0.946 → 0.766 | 3.354 → 3.172 | Device-local default |
| Device-local delta/adjacency | Skinning 0.745 → 0.0614 | 3.152 → 2.494 | Device-local default; nonzero morph correctness checked separately |
| Temporal AO off path | Temporal region 0.4145 → 0.0169 | 2.5153 → 2.1302 | Whole-frame mean down 15.3%; pooled P95 slightly higher |
| Shared-tile AO blur | Blur 0.4020 → 0.3037 | 2.1337 → 2.0545 | Whole-frame mean down 3.7%; pooled P95 essentially unchanged |
| SSAO early rejection | SSAO 0.5888 → 0.5775 | 1.9882 → 1.9809 | Small phase improvement; no stable whole-frame or tail-latency claim |

The separate fixed-pose reuse study measured whole-frame mean 5.347 → 3.907 ms for a stationary pose. It is an update-cost isolation experiment, not an animated-scene speedup.

Timestamps include dependencies/waits and instrumentation effects. GPU clocks, thermals and power were not locked. GPU total excludes CPU/acquire/presentation and is not an end-to-end FPS measurement. Workbench UI is outside its measured interval; older mirror benchmark main intervals include their documented playback overlay. Results from live UI toggles are demonstrations, not substitutes for controlled captures.

## AO pipeline analysis and optimization

The full-frame profile identified the AO chain as a larger opportunity than further isolated AS changes. AO on / prepass-only / off comparisons separated feature cost from geometry-prepass cost. Disabling AO changes shading and is explicitly treated as a quality tradeoff.

- **Temporal AO disabled path:** ordinary rendering copies resolved R32F AO into the stable output image instead of dispatching temporal compute and copying two RGBA32F history images. History is invalid while disabled and is seeded on re-enable. CPU diagnostics and history previews retain the metadata-producing path.
- **Shared-tile bilateral blur:** each 8×8 output group cooperatively loads a 12×12 halo footprint into 4608 bytes of shared memory. Normal normalization, view reconstruction and source reads are reused. All lanes reach the barrier before edge/background exits, including odd-sized half-resolution grids. Filter taps, weights and accumulation order are preserved.
- **SSAO zero-contribution rejection:** samples failing the existing surface-depth occlusion test exit before tangent-plane and distance-weight calculations, retaining sample positions and contributing-sample order.
- **Raw SSAO CPU reference:** sparse captured-depth/normal checks reconstruct the submitted kernel and sampling phase. Projection-boundary cases are explicitly skipped to avoid selecting different texels due to CPU/GPU rounding. This supplements existing finite/range/background, blur, resolve and motion checks.

The temporal-off optimization's nine image pairs matched exactly. Blur validation matched 23 of 24 pairs exactly; one half-resolution frame differed at one pixel by one 8-bit level. SSAO early-rejection validation matched all 36 animated pairs. Individual reports retain these distinctions rather than claiming universal bit-exact equivalence.

## Reflection rendering and quality inspection

An optional [final-frame TAA prototype](final-taa.md) resolves the tone-mapped
scene before ImGui. It uses centered eight-phase jitter, current-frame
unjittering, motion/depth validation and neighborhood clipping. Mirror materials
carry a TAA-only reactive tag in the motion buffer, protecting reflected content
without excluding ordinary objects sharing their instance. It is disabled by
default, skips sky accumulation, and its cost is included in the main interval
when enabled. It is separate from the AO/reflection temporal estimators below.

The stylized mirror path uses inline fragment Ray Query, bounded reflections within reflections, alpha-aware hit acceptance, PBR hit shading and per-mirror Toon/cool-warm styles. Its cost belongs to the main interval; the separate rough-trace column cannot isolate ideal-mirror traversal.

The rough path uses BRDF/PDF-weighted GGX sampling, reflection-hit/geometry-guided spatial filtering, and optional static accumulation or receiver-reprojected short history with reflected-hit rejection. The latter tolerates camera/character motion on the demo's static floor receivers; it is not reflected-object motion tracking. See [implementation and validation](reflection-reprojection.md). Receiver Fresnel and finite-sample normalization/reference checks are documented in the [rendering notes](rendering-notes.md).

The workbench adds Raw/Filtered × 1/8-sample presets, a pinned Hello reference pose, animation lock/unlock, and actual trace/spatial/temporal/whole-frame intervals. Repeating Raw/1 at the same reference view is RGB-identical in the validated scene region. Raw selects the original image; it does not stop spatial or temporal/history passes from executing.

![Fixed-pose reflection sampling and filtering comparison](images/rough-workbench-comparison.png)

## Portfolio workbench and GPU visibility

The zero-argument entry point now opens a Dear ImGui rendering workbench. Six scene presets and eighteen guided observations explain what to inspect, provide baseline/technique controls, and state limitations. Reset showcase restores scene parameters, camera, animation, guide progress and profiler history. Scene catalog, controller, UI and automated scenarios are separate modules under `src/Workbench/`.

The [reflection sampling lab](reflection-lab-workbench.md) adds fixed/spatial/temporal budget policies, stationary/continuous/visibility-step motion and sample-count/temporal-variation/color-rejection views. Its profiler labels the reported frame's configuration and waits for matching data after changes. Statistics use temporal luminance moments with current ideal-hit validation; the geometric experiment remains limited to one translated rigid object and a planar receiver. [Measured quality and cost](reflection-temporal-variance.md) are mixed, so fixed 2-spp sampling is the lab baseline. This does not provide general skinned reflected-object history tracking.

The GPU visibility scene exposes completed-frame counts and per-group statistics from existing small readbacks. Submitted plus frustum-rejected plus Hi-Z-rejected equals tracked instances. Static scene geometry is excluded, and surviving culling does not imply visible pixels. The switches independently bypass frustum and Hi-Z rejection; GPU compaction and depth setup still run.

The embedded Hi-Z inspector supports group/instance selection, raw depth, mip preview and query coverage. Selection and preview state survive resolution/window rebuilding. Its extra query and diagnostic work are visible in the profiling interpretation. No full visible-ID or pyramid readback is added to ordinary workbench telemetry.

See the [workbench guide](workbench.md) for operation, screenshots, module boundaries and the suggested interview walkthrough.

## Validation and reproduction

The current suite has **19 CTest targets** covering assets, animation/IK/control, rendering/visibility math, reflection history, preset state and visibility counter partitions. GPU checks cover CPU/GPU deformation and ray hits, alpha acceptance, exact visible IDs, guide maps, AO references, history transitions, matched images and resource rebuilding under Vulkan synchronization validation.

```powershell
cmake --build build --config Release -j 6
ctest --test-dir build -C Release --output-on-failure
.\tools\verify-workbench.ps1
.\tools\verify-visibility-workbench.ps1
.\tools\verify-rough-workbench.ps1
.\tools\verify-reflection-lab.ps1

# Controlled rendering captures, separate from the workbench UI
.\tools\benchmark-ray-reflections.ps1 -OutputDirectory build/new-frame-profile -FrameProfile
python tools/plot-gpu-frame.py 'build/new-frame-profile/reflections-*.csv' --output-prefix build/new-frame-profile/profile
```

Run from the repository root. The rough-workbench image check requires Python/Pillow; plots require Matplotlib. Ray Query scenes require acceleration structures, buffer device address and Ray Query support. The default workbench opens a ray-query scene; `--no-workbench` selects the ordinary raster entry point on the existing raster path.
