# Renderer workbench

The default application is a portfolio-facing rendering workbench. It organizes the renderer around three curated showcases rather than a list of command-line switches. It is a rendering presentation and inspection tool, not a general-purpose scene authoring engine.

## Start

From the repository root, after a Release build:

```powershell
.\build\Release\VulkanRenderingLab.exe
```

On Windows, double-click `Launch Workbench.cmd` to start with the correct asset/shader working directory. `--workbench` explicitly requests this interface. Launches with existing experiment arguments keep their original interface unless `--workbench` is explicitly supplied. `--no-workbench` requests the legacy raster entry point.

## Explore

- **Animated mirrors** is the opening scene: a GPU-skinned glTF character, PBR objects, two stylized mirrors and HDR lighting. Toggle mirror styles or reflections to see their contribution. Pause or scrub animation to inspect a pose.
- **Rough reflections** demonstrates BRDF-weighted ray sampling and guided filtering. Change reflection sample count to inspect the noise/cost tradeoff.
- **GPU visibility** demonstrates multiple geometry groups, compute frustum/Hi-Z visibility and indexed indirect draws. Compare GPU culling and occlusion settings.

The left panel explains the selected showcase and offers a three-step guided comparison. Each step states what to inspect and a limitation. Use the arrows to move between steps, then Show baseline / Show technique to compare. Moving to another step restores the previous step to its technique-enabled state. Comparisons leave diagnostic views and enable required prerequisites, such as reflections for mirror styles and GPU culling for Hi-Z. Other manual settings remain available in the inspector.

The inspector on the right exposes shadow mode, AO parameters, resolution, temporal accumulation, diagnostic views and applicable animation/reflection/visibility controls. The central scene is framed into the visible workbench region. Drag the scene to orbit and scroll to zoom. Reset camera restores the preset view and distance. Space pauses/plays animation when the scene owns keyboard input. R resets the camera; Escape closes the application. The Guide button explains the exploration flow.

**Reset showcase** rebuilds the current preset and restores rendering defaults, camera, animation, the first guide step and profiler history. It is separate from Reset camera, which only restores framing. Selecting another showcase uses the same deferred resource-rebuild path and resets its presentation settings. Switching AO resolution rebuilds renderer resources while preserving current runtime settings. Panels can scroll on smaller windows. Minimum workbench window size is 1000 x 640. The default is 1600 x 900.

## Suggested interview walkthrough

1. **Animated mirrors:** pause the character, compare mirror styles, then toggle ray-query reflections and AO. Explain how one GPU deformation output feeds raster and acceleration structures, and distinguish stylized shading from physical transport.
2. **Rough reflections:** compare guided filtering, then one versus eight reflection samples. Explain the noise/detail/cost tradeoff rather than presenting lower quality as a free optimization.
3. **GPU visibility:** compare Hi-Z and GPU culling at a fixed view. Visible output should remain stable. Orbit to vary coverage, and finish with the shadow comparison. Use the profiler to discuss workload dependence, not to claim a benchmark from a live toggle.

Reset showcase before another presentation for a reproducible starting point. The built-in Guide and per-step limitations make the same route accessible without documentation.

## Performance panel

GPU frame time is an exponential moving average of completed timestamp results. The graph displays recent GPU intervals, while phase values show the latest completed result. FPS is application frame rate, not an estimate derived from GPU milliseconds. Phase durations include dependencies/waits. The measured GPU interval excludes the independent UI submission, CPU work, acquire and presentation. Use command-line benchmark tools for controlled comparisons; the workbench changes framing and adds interactive UI work.

## Structure

- `src/Workbench/Showcase.h/.cpp`: renderer-independent preset catalog, nine observation steps/limitations, session state, validated selection and deferred reset requests.
- `src/Workbench/ShowcaseController.cpp`: maps guided comparison actions to renderer operations and handles prerequisites.
- `src/Workbench/ShowcaseSmoke.h/.cpp`: automated comparison/rebuild/reset scenarios, isolated from normal UI flow.
- `src/Workbench/Workbench.h/.cpp`: UI layout, guide navigation, GLFW input integration, and the independent Vulkan UI pass.
- `src/main.cpp`: chooses the workbench or experiment entry point, maps catalog presets to startup configuration, and performs scene switching/rebuilding at frame boundaries. Scene-specific content and preset values live in the catalog.
- `src/Core/VulkanContext.cpp`: exposes renderer operations to the workbench and uses the workbench viewport framing consistently for raster, motion, depth reconstruction and ray queries.
- `src/Core/Renderer.cpp`: retains the existing rendering submission and timestamps, then optionally submits UI commands against the acquired swapchain image.
- `third_party/imgui`: pinned Dear ImGui 1.92.8 with GLFW/Vulkan backends and its MIT license. No new package download is required to build the UI. Segoe UI is used when installed on Windows; the bundled ImGui font is the fallback.

The UI follows the existing one-frame-in-flight fence. Resource changes wait for the prior submission. Its render pass loads the scene color and presents the composited image. Backend callbacks chain the renderer callbacks, which suppress camera/legacy control input when the UI owns it. Legacy experimental controls remain available outside the workbench.

## Checks

```powershell
cmake --build build --config Release -j 6
ctest --test-dir build -C Release --output-on-failure
.\tools\verify-workbench.ps1
```

The verification script enables synchronization validation and captures all nine baseline/technique pairs at a fixed pose. It exercises three actual half-resolution rebuilds and three same-scene resets, then returns to the opening scene. It checks exit status, validation logs, rebuild counts and capture completeness. The application smoke mode also checks comparison and reset state. Captures/logs go under `build/workbench-validation/`. For a standalone final capture use `--workbench-smoke-test --frames 34 --capture-frame 33 --capture build/workbench.png`.

The 2026-12-02 validation run passed all 18 CTest targets, including transactional preset selection/reset tests. The seven shading/quality comparisons changed the scene viewport as expected. Both GPU visibility comparisons were exactly RGB-identical in the fixed view (viewport only, excluding UI). These are correctness observations, not performance claims. All nine pairs and the three resolution rebuilds/resets completed without Vulkan validation errors.

Automated GPU timings and readback diagnostics should use the experiment entry points without the workbench.
