# Vulkan Rendering Lab

A C++17 / Vulkan rendering workbench combining **GPU-skinned Ray Query reflections, physically based rendering, GPU-driven visibility, and reproducible GPU performance analysis**.

The showcase combines a PBR character with Toon and cool/warm mirrors. Both mirrors reflect the same GPU-skinned animation, including reflections of each other. Each mirror retains its own style along the reflection path, while the character in the main view keeps its original materials.

The [dynamic-character AS experiment](docs/dynamic-character-rays.md) compares BLAS refit and rebuild using the current `final.glb` walking animation, with matching per-frame geometry inputs, raster/ray validation and separate GPU timing runs for combined and split BLAS layouts.

In **Animated mirrors** or **Character locomotion**, the right-hand **Acceleration structures** panel switches BLAS refit/rebuild and shows matching completed BLAS, TLAS and GPU frame timings. Strategy changes clear the profiler history; renderer reconstruction preserves the selection, while showcase reset restores defaults.

**Lighting & shadows** provides manual point-light XYZ placement, orbit, brightness, environment fill and PCSS shadow softness controls for inspecting shadow direction and penumbra changes. See the [workbench guide](docs/workbench.md#manual-light-and-shadow-inspection).

Optional **Mirror soft shadows** uses 4–32 alpha-aware shadow rays and an independent world-space source radius for reflected direct lighting. A visibility preview exposes the penumbra; hard/zero-radius fallback, reconstruction and fixed-pose image checks are included. This is a sampled visibility approximation with center-light shading, rather than a physical area-light integrator.

![PBR character with Toon floor reflections and cool/warm wall reflections](docs/images/stylized-mirrors.png)

## Open the renderer workbench

Build Release, then launch without arguments or double-click **Launch Workbench.cmd** on Windows:

```powershell
.\build\Release\VulkanRenderingLab.exe
```

The default interface opens **Animated mirrors**, with a scene selector, live render settings, animation controls and GPU profiling. Switch to **Rough reflections**, **GPU visibility**, or **Reflection sampling lab** from the left panel. Each showcase offers a three-step guided comparison with observation goals, baseline/technique toggles and explicit limitations. **Reset showcase** restores its scene, parameters, camera and animation for another presentation. Drag the scene to orbit; use the wheel to zoom.

The **Character locomotion** showcase integrates the existing flat-ground procedural controller, foot-contact IK and dynamic mirrors with `final.glb`. Open it directly with `--workbench-character`. Its default authored mode blends Idle and walking with distance-driven phase; a separate procedural mode provides contact IK. A [pose-matched walking interval](docs/walking-cycle-analysis.zh-CN.md) is selected by default; endpoint velocities still differ. **Original full clip** plays the entire authored animation at native speed with no Idle blend or procedural pose correction and holds its final pose. **Control locomotion** uses the authored walking clip as its base, with input-driven travel, speed, heading and animation phase. `walkingEntry` and `walkingIdle` are ending poses and are excluded from locomotion. Linear glTF skinning is the baseline; dual-quaternion skinning is optional. **Experimental gait adaptation** is off by default and explicitly opts into foot planning, knee IK, stance replacement and generated start/stop behavior. Replay authored/adapted buttons compare the same input route. Control mode now enables [authored-step procedural stopping](docs/phase-stop.md): finish the current step, decelerate, settle the upper body and optionally gather the trailing foot into a neutral stance, with separate diagnostics for bounded landing corrections and planned step targets.

The **Stair ascent** showcase connects [ground walking, a four-tread staircase and an upper platform](docs/stair-ascent.md) in one scene. Open it with `--workbench-stairs`; **Walk + stairs** is the default. Camera-relative arrow keys steer across reachable surfaces without a fixed entrance or heading. Each placement fits the complete rotated shoe onto a supported patch; offset and diagonal approaches, low-tread side access, stops and turns on treads are supported. High walls and unsafe drops block movement. The complete authored `walking` skeleton supplies the base pose, with one shared phase for pelvis, legs, arms and garment. Terrain placement adapts stride and foot contacts with two-bone IK while retaining source cadence and knee direction. Release finishes the placement and gathers onto a supported tread, preserving the authored ready pose. Legacy manual control and scripted IK on/off replay remain diagnostic options. Surface queries currently use this known course, rather than arbitrary imported collision meshes.

The [reflection sampling lab](docs/reflection-lab-workbench.md) brings fixed, spatial-score and temporal-score sampling into the same interface, with stationary/moving/visibility-step presets, sample-count and temporal-variation views, and GPU timings labeled with the completed configuration. Open it directly with `--workbench-lab`. The underlying [adaptive sampling experiment](docs/reflection-adaptive-sampling.md) has mixed quality results and no demonstrated speedup; the lab starts with fixed 2-spp sampling.

![Renderer workbench](docs/images/renderer-workbench.png)

See the [workbench guide](docs/workbench.md) for layout, controls and architecture. Existing command-line demo and benchmark invocations remain available without the workbench. This project is a rendering workbench rather than a general-purpose scene editor.

For an interview or screen recording, follow the [three-minute demonstration and evidence guide (Chinese)](docs/portfolio-demo.zh-CN.md). Run `.\tools\verify-portfolio.ps1` for a Release build, CTest and the showcase acceptance checks.

An optional [final-frame TAA prototype](docs/final-taa.md) adds centered projection jitter, motion reprojection, depth rejection and neighborhood clipping after tone mapping. Enable it with `--workbench --taa on`; it is disabled by default, and marked mirror materials reject color history.

## Rendering highlights

- **Dynamic ray-traced mirrors.** Inline Ray Query traces animated scene geometry, including objects outside the camera view. GPU skinning feeds dynamic triangle gathering and BLAS/TLAS updates. Combined and static/dynamic split-BLAS paths support controlled update/traversal comparisons. Alpha-aware intersections preserve the character's cutout details.
- **Stylized reflections within reflections.** A bounded mirror path supports Toon and cool/warm shading. Styles compose from the innermost mirror outwards; environment filtering preserves sky detail. A runtime toggle compares the result with PBR.
- **AO rendering and optimization.** Normal/depth prepass, full/half-resolution SSAO, motion reprojection and history rejection provide contact shading. A temporal-off copy path, shared-tile bilateral blur and earlier zero-contribution rejection reduce unnecessary work, with CPU references and image comparisons.
- **GPU-driven visibility with inspection.** Compute frustum and current-frame Hi-Z tests compact instance IDs into indexed indirect commands. The workbench exposes completed GPU counts, per-group statistics, selected-object queries and raw-depth/mip previews.
- **Explicit GPU resource policies.** Staging-backed device-local triangle, deformed-output, original-input and morph/adjacency buffers retain host-visible reference paths. Synchronization and CPU/GPU checks cover deformation, motion, AS updates and ray hits.
- **Full-frame profiling.** Fourteen top-level timestamp regions, nested gather/BLAS/TLAS timings, CSV capture and interval-coverage plots connect bottleneck diagnosis to measured changes. Archived evidence contains 84 complete captures and 84000 measured frames.
- **PBR and rendering infrastructure.** glTF asset loading, GPU skeletal deformation, GGX shading, HDR image-based lighting, hard/PCF/PCSS shadows, and per-pass GPU timestamps provide the underlying renderer.

<details>
<summary>More rendering examples</summary>

**Rough ray-traced reflections**

The workbench includes four fixed-pose raw/filtered and 1/8-sample comparisons with per-stage GPU timings. See the [comparison guide](docs/workbench.md#rough-reflection-comparisons).

![Three floor panels with increasing reflection roughness](docs/images/rough-reflections.png)

**Temporal AO comparison**

![Temporal SSAO comparison](docs/images/ssao-temporal-comparison.gif)

**GPU visibility inspection**

![Multiple geometry groups with a Hi-Z inspector](docs/images/mixed-gpu-culling.png)

</details>

## BLAS/TLAS updates and Ray Query performance analysis

The profiling work follows the full deformation-to-rendering path: reflection on/off, stationary-pose AS reuse, dynamic-only gather, combined/split BLAS, and four independently controlled GPU buffer placements. Whole-frame profiling then motivated AO-chain isolation and targeted temporal/blur/SSAO changes.

Selected results on an RTX 4050 Laptop GPU, Release, 1280 x 720:

| Separate experiment | Phase mean before → after | Whole-frame mean before → after |
| --- | --- | --- |
| Dynamic-only gather | Gather 1.351 → 0.645 ms | 5.630 → 4.840 ms |
| Device-local morph/adjacency input | Skinning 0.745 → 0.0614 ms | 3.152 → 2.494 ms |
| Temporal AO disabled-path copy | Temporal region 0.4145 → 0.0169 ms | 2.5153 → 2.1302 ms |
| Shared-tile AO blur | Blur 0.4020 → 0.3037 ms | 2.1337 → 2.0545 ms |

Each row has its own reference configuration and repeated captures. Percentages are not cumulative. Clocks/power were unlocked; intervals include dependencies and exclude CPU/presentation. Lower phase cost does not always improve the full frame: split BLAS reduced update time but had no stable whole-frame benefit, so combined BLAS remains the default. SSAO early rejection likewise produced only a small phase improvement. Tail-latency limitations and image differences are recorded in the reports.

- [Complete systems overview: implementation, all experiment groups and current defaults](docs/renderer-overview.md)
- [Detailed BLAS/TLAS, Ray Query, memory and AO experiment report](docs/benchmarks/ray-reflections.md)
- [Original eight-study raw measurement archive](docs/benchmarks/data/ray-reflections/README.md), with later phase/AO archives linked from the overview
- [Workbench demonstrations, fixed-pose reflection comparisons and validation tools](docs/workbench.md)

## Build and run

Developed on Windows with Visual Studio 2022 and an NVIDIA RTX 4050 Laptop GPU. Requires **CMake 3.25+**, a **Vulkan SDK with `glslc`**, and GLFW, GLM, tinyobjloader and stb. The default workbench and ray-tracing scenes require acceleration structures, buffer device address and Ray Query support. Use `--no-workbench` for the ordinary raster entry point, which does not enable ray-tracing features. Dear ImGui and its GLFW/Vulkan backends are vendored with their license; no separate UI package installation is needed.

With an existing vcpkg installation and `VCPKG_ROOT` set, run in PowerShell:

```powershell
git clone https://github.com/XinyiRan0001/VulkanRenderingLab.git
cd VulkanRenderingLab

& "$env:VCPKG_ROOT/vcpkg.exe" install glfw3:x64-windows glm:x64-windows tinyobjloader:x64-windows stb:x64-windows
cmake -S . -B build -A x64 -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x64-windows
cmake --build build --config Release
```

Run from the repository root so asset and shader paths resolve:

```powershell
# Animated character with stylized ray-traced mirrors
.\build\Release\VulkanRenderingLab.exe --ray-query-scene --animated-scene assets/models/character/final.glb --animation walking --paused

# Raster material and shadow lab
.\build\Release\VulkanRenderingLab.exe --no-workbench
```

In the command-line mirror showcase (outside the workbench): **F9** toggles stylized/PBR reflections, **F10** cycles ray diagnostics, **F11** toggles ray reflections, **Enter** pauses the character, and **F12** hides its playback panel. `--paused` freezes the light, independently of character playback.

## Validation and measurement

Nineteen CTest targets cover asset loading, animation, inverse kinematics, character control, posture editing, visibility/rendering math, reflection history, showcase state and visibility counter partitions. GPU verification tools compare deformed vertices and ray intersections against CPU references, check prepass consistency, and exercise playback and resource rebuilds with Vulkan synchronization validation.

```powershell
ctest --test-dir build -C Release --output-on-failure
.\tools\verify-mirror-styles.ps1
.\tools\verify-ray-character.ps1
.\tools\verify-workbench.ps1
.\tools\verify-visibility-workbench.ps1
.\tools\verify-rough-workbench.ps1
```

GPU timestamps separate skinning, gather, BLAS/TLAS, AO, reflection and main rendering work. Repeated captures use warmup frames, fixed-step animation, frozen lighting and recorded arguments; manifests preserve raw-data checksums. Diagnostic readbacks are for correctness, not performance measurement. [Recorded culling measurements](docs/benchmarks/README.md) describe a specific older workload; they are not performance results for the animated mirror showcase.

## Current limits

Mirror paths trace at most three segments after the primary reflection; paths still hitting a mirror at the limit terminate. The stylized mirror path uses ideal directions. The separate rough-reflection demo defaults to eight BRDF/PDF-weighted GGX samples per pixel for one bounce, with guided spatial filtering and optional static accumulation or short motion-aware temporal history. The motion path reprojects static planar receivers, rejects changing reflected hits and clips history to a local color range; it does not track reflected-object motion. See [reflection reprojection](docs/reflection-reprojection.md). A separate [rigid-hit motion experiment](docs/reflection-hit-motion.md) tests translation-aware history lookup with recorded quality tradeoffs. The character path supports one shared base-color atlas and approximates translucent ray hits with alpha cutouts. The default combined BLAS is refitted, including static geometry; optional split mode updates only the dynamic BLAS, and fixed-pose AS reuse is an explicit experiment. Stylized shading is an artistic model rather than physically based light transport.

Start with the [renderer systems overview](docs/renderer-overview.md) for the consolidated implementation and evidence. See [rendering notes and demo commands](docs/rendering-notes.md) for shader details, animation/control experiments and implementation boundaries.
