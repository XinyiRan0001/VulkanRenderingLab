# Renderer workbench

The default application is a portfolio-facing rendering workbench. It organizes the renderer around four curated showcases rather than a list of command-line switches. It is a rendering presentation and inspection tool, not a general-purpose scene authoring engine.

## Start

From the repository root, after a Release build:

```powershell
.\build\Release\VulkanRenderingLab.exe
```

On Windows, double-click `Launch Workbench.cmd` to start with the correct asset/shader working directory. `--workbench` explicitly requests this interface. Launches with existing experiment arguments keep their original interface unless `--workbench` is explicitly supplied. `--no-workbench` requests the legacy raster entry point.

## Explore

- **Animated mirrors** is the opening scene: a GPU-skinned glTF character, PBR objects, two stylized mirrors and HDR lighting. Toggle mirror styles or reflections to see their contribution. Pause or scrub animation to inspect a pose.
- **Rough reflections** demonstrates BRDF-weighted ray sampling and guided filtering. Change reflection sample count to inspect the noise/cost tradeoff.
- **GPU visibility** demonstrates multiple geometry groups, compute frustum/Hi-Z visibility and indexed indirect draws. Compare frustum testing and Hi-Z occlusion settings, inspect completed GPU counts, and open the embedded Hi-Z inspector.
- **Reflection sampling lab** integrates fixed, spatial-score and temporal-score sampling, three motion presets, sample/variation/rejection views and configuration-labeled GPU timings. Open directly with `--workbench-lab`; see the [lab guide](reflection-lab-workbench.md). Its live controls demonstrate an experiment with mixed image-quality results, not a proven optimization.

The left panel explains the selected showcase and offers a three-step guided comparison. Each step states what to inspect and a limitation. Use the arrows to move between steps, then Show baseline / Show technique to compare. Moving to another step restores the previous step to its technique-enabled state. Comparisons leave diagnostic views and enable required prerequisites, such as reflections for mirror styles and GPU culling for Hi-Z. Other manual settings remain available in the inspector.

The inspector on the right exposes shadow mode, AO parameters, resolution, temporal accumulation, diagnostic views and applicable animation/reflection/visibility controls. The central scene is framed into the visible workbench region. Drag the scene to orbit and scroll to zoom. Reset camera restores the preset view and distance. Space pauses/plays animation when the scene owns keyboard input. R resets the camera; Escape closes the application. The Guide button explains the exploration flow.

**Reset showcase** rebuilds the current preset and restores rendering defaults, camera, animation, the first guide step and profiler history. It is separate from Reset camera, which only restores framing. Selecting another showcase uses the same deferred resource-rebuild path and resets its presentation settings. Switching AO resolution rebuilds renderer resources while preserving current runtime settings. Panels can scroll on smaller windows. Minimum workbench window size is 1000 x 640. The default is 1600 x 900.

## Suggested interview walkthrough

1. **Animated mirrors:** pause the character, compare mirror styles, then toggle ray-query reflections and AO. Explain how one GPU deformation output feeds raster and acceleration structures, and distinguish stylized shading from physical transport.
2. **Rough reflections:** compare guided filtering, then one versus eight reflection samples. Explain the noise/detail/cost tradeoff rather than presenting lower quality as a free optimization.
3. **GPU visibility:** compare Hi-Z and frustum testing at a fixed view. Visible output should remain stable. Orbit to vary coverage, and finish with the shadow comparison. Use the profiler to discuss workload dependence, not to claim a benchmark from a live toggle.

Reset showcase before another presentation for a reproducible starting point. The built-in Guide and per-step limitations make the same route accessible without documentation.

## Rough reflection comparisons

The rough-reflection inspector has four presets: **Raw / 1 spp**, **Filtered / 1 spp**, **Raw / 8 spp**, and **Filtered / 8 spp**. Selecting a preset enables reflections, returns to final shading and pins the same Hello pose at 0.50 seconds. The first pin also resets the camera to the showcase view and disables reflection temporal accumulation. Subsequent preset changes keep the view and pose. Camera orbit/zoom and other render settings remain interactive.

**Pin reference pose** provides the same stable starting point without changing sample count or output selection. While pinned, animation editing and the Space playback shortcut are disabled. **Unlock animation** resumes playback from the reference pose. AO resolution changes and window resizing preserve the pin and comparison configuration. Reset showcase clears the pin, restores eight samples with filtering selected and temporal reflections off, and restarts normal animation. Guided filtering/sample-budget steps also pin this reference pose.

![Four fixed-pose reflection comparisons](images/rough-workbench-comparison.png)

Use the raw/filtered pair at the same sample count to inspect noise versus spatial detail. Use 1/8 samples with the same output selection to inspect the sampling budget. The reference pose alone does not freeze all manually edited settings; keep the camera, AO and lighting consistent while comparing. Changes in quality are deliberate tradeoffs, not equivalent-image optimizations.

**Raw is an output-selection control.** It samples the original reflection image in final shading. Spatial filtering and temporal/history passes remain scheduled, even with temporal accumulation disabled. Their GPU intervals should not be interpreted as zero when the raw result is selected.

The rough showcase profiler displays reflection trace, spatial filtering, temporal/history processing, AS update, main rendering and latest completed whole-frame time. The header explicitly labels its exponential moving average as **EMA**. Individual phase values and Frame (latest) come from the same completed timing result. Other stages such as prepass, AO and shadows remain included in total. Live controls can change before the next completed timing result arrives; allow the display to settle. These readings include dependency waits and exclude the independent UI submission/presentation. They are not a controlled sample-count benchmark.

![Rough reflection workbench](images/rough-reflection-workbench.png)

The renderer exposes current rough-reflection controls separately from the latest completed timing values through `ReflectionStatistics.h`. Presentation/controller code reuses existing renderer controls and timestamp intervals, with no new GPU queries or image readbacks.

## Visibility telemetry and inspection

The GPU visibility showcase now displays the real counters from the last completed culling submission:

- **Tracked instances:** disjoint instanced groups only. Static floor/wall/other scene geometry is excluded.
- **Submitted:** instances surviving the GPU tests and placed into indirect draws. This does not mean that each instance contributes visible pixels.
- **Frustum rejected / Hi-Z rejected:** the two rejection stages, with their sum shown as total rejected. Submitted plus both rejection counts equals tracked instances.
- **Per-group counts:** submitted/capacity and rejection counts for each prototype group. Indirect command count describes the instanced material command array, not all rendering passes.

The completed-frame settings label records which tests actually produced those counters. It can briefly lag controls while a new result completes. Counters reuse the existing small indirect-command/statistics readback. They do not add a full visible-ID or depth-pyramid readback.

The **Frustum testing** switch controls plane rejection. **Hi-Z occlusion** is independent. Both tests can be bypassed while GPU compaction, indirect command generation and Hi-Z depth setup still run. The old generic GPU-culling label has been replaced to make this distinction explicit. The profiler shows Hi-Z setup and cull/query intervals in this showcase.

Enable **Hi-Z inspector** to place the existing query preview inside the scene viewport. Choose a prototype group, an instance within that group, and a preview mip; -1 displays raw occluder depth. Cyan outlines show the projected bound, the result color identifies query coverage/state, and purple marks padded far-depth regions. The panel's query mip can differ from the preview mip. Last-completed-query text identifies the selected group/object and result. Opening the inspector enables its existing small query readback and adds diagnostic GPU work. It is not a performance benchmark.

![Visibility counts and viewport Hi-Z inspection](images/gpu-visibility-workbench.png)

Inspector selection and preview state survive AO resolution changes and window resizing. Reset showcase restores default tests and closes the inspector. The legacy command-line Hi-Z inspector retains its original placement and shortcut labels; workbench users operate the UI controls.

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
.\tools\verify-visibility-workbench.ps1
.\tools\verify-rough-workbench.ps1
```

The verification script enables synchronization validation and captures all nine baseline/technique pairs at a fixed pose. It exercises three actual half-resolution rebuilds and three same-scene resets, then returns to the opening scene. It checks exit status, validation logs, rebuild counts and capture completeness. The application smoke mode also checks comparison and reset state. Captures/logs go under `build/workbench-validation/`. For a standalone final capture use `--workbench-smoke-test --frames 34 --capture-frame 33 --capture build/workbench.png`.

The 2026-12-02 validation run passed all 18 CTest targets, including transactional preset selection/reset tests. The seven shading/quality comparisons changed the scene viewport as expected. Both GPU visibility comparisons were exactly RGB-identical in the fixed view (viewport only, excluding UI). These are correctness observations, not performance claims. All nine pairs and the three resolution rebuilds/resets completed without Vulkan validation errors.

Automated GPU timings and readback diagnostics should use the experiment entry points without the workbench.

The visibility-specific script checks counter partitions and group totals, zero occlusion rejection with Hi-Z disabled, and submission of all tracked instances when both tests are bypassed. It also opens/closes the inspector, changes group and preview mip, exercises AO-resolution and window rebuilds, and resets the showcase. It enables synchronization validation and saves snapshots/logs under `build/visibility-workbench-validation/`. The 2026-12-02 run passed, alongside all 19 CTest targets and the legacy Hi-Z/CPU-visible-ID verification. `VisibilityStatisticsTests` covers empty/full visibility, stage partitioning and invalid/overflowing counters.

The rough-specific verification script requires Python and Pillow for viewport comparisons. At 1600 x 900 it captures all four presets and repeats Raw / 1 spp before resizing. Raw/filtered pairs and 1/8-sample pairs must differ; the repeated raw reference must be exactly RGB-identical in the scene region, excluding UI. Application checks verify actual renderer controls, locked pose, nonzero trace/spatial/temporal/total intervals, preservation through AO-resolution and window rebuilds, unlock and reset behavior. Synchronization validation remains enabled. Output is saved under `build/rough-workbench-validation/`.

The 2026-12-02 run passed all of these checks, all 19 CTest targets and the legacy rough-reflection Ray Query validation at 641 x 361. The preset catalog test covers all four unique raw/filtered and sample-budget combinations and invalid indices. Captured timings are live validation observations, not a statistical performance experiment.

## Motion reflection history

In **Rough reflections**, select **Filtered / 1 spp**, then **Unlock animation** and enable **Motion temporal history**. Orbit the camera to inspect stability while both the view and the character change. This feeds the filtered output; Raw continues to display the original samples. The mode reprojects static floor receivers, rejects reflected-hit changes, clips history to the current neighborhood, and caps each pixel at eight frames. Reflected objects are not motion-tracked, so rapid movement can still leave residual lag.

Fixed-pose comparison buttons and guided sampling/filtering steps disable temporal history to retain their spatial-only comparison. AO/window rebuilds preserve the selected mode and start fresh history. Reset showcase restores temporal history off. See [technical details and repeatable validation](reflection-reprojection.md).

The reflection display selector adds **History length**, **History rejection**,
and **Raw | Spatial | Temporal**. The first two show actual temporal-stage age
and rejection state; the inspector explains their colors. The split view marks
three equal regions of the current viewport: raw samples, spatial-only filtering,
and temporal plus spatial filtering. It adds filter work, so its timing includes
comparison overhead. These views override Raw/Filtered selection on reflection
receivers; keep Reflections on and use the final shaded scene. Selecting a view
does not enable temporal history. Fixed-pose presets restore Shaded result, while
AO/window rebuilds preserve the selected view. See the [diagnostic reference](reflection-reprojection.md#history-diagnostics-and-same-frame-comparison).
