# Vulkan Rendering Lab

A C++17 / Vulkan workbench for **animated ray-traced reflections, stylized mirrors and GPU performance analysis**. The character, rig and original animation are my own work.

![Animated character with independently styled mirrors](docs/images/stylized-mirrors.png)

## Explore the renderer

Build Release and open **Launch Workbench.cmd**. The default Animated mirrors scene combines PBR materials with independently styled floor and wall reflections, including bounded reflections of mirrors. GPU skinning supplies the same animated geometry to raster rendering and acceleration structures.

| Showcase | What to inspect |
| --- | --- |
| Animated mirrors | Alpha-aware Ray Query, independent mirror styles, BLAS refit/rebuild, reflected soft shadows |
| Rough reflections | GGX sampling, spatial filtering and motion-aware history, fixed-pose comparisons |
| GPU visibility | Compute frustum/Hi-Z culling, indirect draws, completed counters and depth-mip inspection |
| Reflection sampling lab | Fixed/adaptive sample allocation, diagnostics and configuration-matched timings |
| Character locomotion | Authored walking, arrow-key movement, stopping and optional gait adaptation |
| Stair ascent | Shared authored motion, terrain-aware foot placement and two-bone IK |

The renderer also includes glTF loading, GPU skeletal deformation, HDR IBL, hard/PCF/PCSS shadows, temporal SSAO and pass-level GPU timestamps. It is a rendering workbench, with known-scene locomotion support, rather than a general scene editor.

Experimental skinned-hit history, local boundary protection, variance reconstruction, adaptive sampling and final-frame TAA remain opt-in. Variance reconstruction has no established general quality or speed advantage. Defaults preserve the baseline; use the [workbench guide](docs/workbench.md) for controls and limitations.

## Measured optimization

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

## Validation and releases

```powershell
.\tools\verify-portfolio.ps1
python tools/audit-publication.py
.\tools\package-release.ps1
```

The acceptance script builds Release, runs CTest and checks workbench showcases with Vulkan synchronization validation. Additional GPU checks compare deformation and ray intersections against CPU references. New experiments have separate regression tools linked in their technical reports.

The [release policy](docs/release.md) describes package contents, hardware requirements and candidate verification. Archives include a source-state and SHA-256 manifest. **Launch Raster.cmd** provides the ordinary raster entry without Ray Query requirements. Course notes and Chinese documents remain local; Unity tools live in a separate repository.

## Technical reports

- [Renderer architecture and evidence](docs/renderer-overview.md)
- [Dynamic BLAS refit/rebuild](docs/dynamic-character-rays.md)
- [Reflection history and skinned-hit experiment](docs/reflection-skinned-history.md)
- [Variance reconstruction and measured limitations](docs/reflection-variance.md)
- [Mirror style controls](docs/mirror-style-tool.md)
- [Walking interval and remaining seam issues](docs/animation/walking-cycle.md)
- [Demonstration guide](docs/demo-guide.md)

Mirror paths are bounded; rough reflections use a separate single-bounce path. The default motion-history path reprojects static planar receivers and rejects changing reflected hits. The character path uses a shared base-color atlas and alpha-cutout approximations. Stylized shading is artistic. See the linked reports for assumptions, image regressions and reproducible evidence.
