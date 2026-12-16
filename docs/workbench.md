# Renderer workbench

The default application is a portfolio-facing rendering workbench. It organizes the renderer around curated showcases rather than a list of command-line switches. It is a rendering presentation and inspection tool, not a general-purpose scene authoring engine.

## Start

From the repository root, after a Release build:

```powershell
.\build\Release\VulkanRenderingLab.exe
```

On Windows, double-click `Launch Workbench.cmd` to start with the correct asset/shader working directory. `--workbench` explicitly requests this interface. Launches with existing experiment arguments keep their original interface unless `--workbench` is explicitly supplied. `--no-workbench` requests the legacy raster entry point.

## Explore

- **Animated mirrors** is the opening scene: the GPU-skinned `final.glb` character playing `walking`, PBR objects, two stylized mirrors and HDR lighting. Toggle mirror styles or reflections to see their contribution. Pause or scrub animation to inspect a pose. See [character asset notes](character-asset.md) for import checks and animation limitations.
- **Rough reflections** demonstrates BRDF-weighted ray sampling and guided filtering. Change reflection sample count to inspect the noise/cost tradeoff.
- **GPU visibility** demonstrates multiple geometry groups, compute frustum/Hi-Z visibility and indexed indirect draws. Compare frustum testing and Hi-Z occlusion settings, inspect completed GPU counts, and open the embedded Hi-Z inspector.
- **Reflection sampling lab** integrates fixed, spatial-score and temporal-score sampling, three motion presets, sample/variation/rejection views and configuration-labeled GPU timings. Open directly with `--workbench-lab`; see the [lab guide](reflection-lab-workbench.md). Its live controls demonstrate an experiment with mixed image-quality results, not a proven optimization.

The left panel explains the selected showcase and offers a three-step guided comparison. Each step states what to inspect and a limitation. Use the arrows to move between steps, then Show baseline / Show technique to compare. Moving to another step restores the previous step to its technique-enabled state. Comparisons leave diagnostic views and enable required prerequisites, such as reflections for mirror styles and GPU culling for Hi-Z. Other manual settings remain available in the inspector.

The inspector on the right exposes shadow mode, AO parameters, resolution, temporal accumulation, diagnostic views and applicable animation/reflection/visibility controls. The central scene is framed into the visible workbench region. Drag the scene to orbit and scroll to zoom. Reset camera restores the preset view and distance. Space pauses/plays animation when the scene owns keyboard input. R resets the camera; Escape closes the application. The Guide button explains the exploration flow.

**Reset showcase** rebuilds the current preset and restores rendering defaults, camera, animation, the first guide step and profiler history. It is separate from Reset camera, which only restores framing. Selecting another showcase uses the same deferred resource-rebuild path and resets its presentation settings. Switching AO resolution rebuilds renderer resources while preserving current runtime settings. Panels can scroll on smaller windows. Minimum workbench window size is 1000 x 640. The default is 1600 x 900.

## Manual light and shadow inspection

The **Mirror style tool** appears above these controls in Animated mirrors and
Character locomotion. It edits each receiver independently and saves/loads both
profiles. See the [tool guide and portable configuration schema](mirror-style-tool.md).

Expand **Lighting & shadows** in the right inspector. Disable **Auto orbit** to
move the point light with the X/Y/Z sliders. **Brightness** controls its intensity;
**Point light** switches direct illumination on/off. Disable **Environment fill**
to make the direct-light shadow easier to distinguish from HDR ambient lighting.

Choose **PCSS shadows** to adjust **PCSS softness (main view)**, in texels. This changes the
shadow-map filter extent, not a physical area emitter or its visible size. Hard
and PCF modes retain their existing fixed filters. The light is omnidirectional,
so there is no independent orientation: changing its position changes incoming
light and shadow directions. The existing single perspective shadow map aims at
the scene center; it is not a full omnidirectional shadow cubemap.

**Reset light** restores a fixed light, default brightness, softness and environment fill.
Manual settings survive window resizing and AO resource reconstruction. Reset
showcase or select another showcase to restore defaults. Animation pause and
light orbit are independent, allowing a frozen character with a moving light.
`--workbench-light-test` checks manual settings, overhead light placement,
resource reconstruction, light/reset behavior and scene changes.

Toon and cool/warm mirrors use the same point-light position, RGB intensity and
inverse-square falloff as the PBR hit shader. Their artistic bands/palettes remain,
but direct lighting is multiplied by ray-query visibility; HDR irradiance supplies
a separate environment fill. Disabling both contributions no longer leaves a
fixed style brightness floor. Outer mirror filters retain the incoming lighting
amplitude instead of restoring a constant nested-reflection brightness.
Enable **Mirror soft shadows** to average visibility from a sampled disk around
the point light. **Mirror source radius** is in world units; it is independent of
PCSS's texel-space filter. Choose 4/8/16/32 shadow rays for the cost/quality tradeoff;
the explicit **1 shadow ray (hard)** option or a zero radius recovers the center
point-light result. The default remains hard shadows, with a stored soft radius
of 0.25 and an eight-ray budget ready to enable.

**Mirror shadow visibility** previews the terminal reflected surface's visibility
in Animated mirrors and Character locomotion: black is blocked, white visible,
and intermediate gray represents partial visibility. Misses or exhausted mirror
bounce budgets also use 0.5 gray. Turn this preview off to return to the normal
Toon/cool-warm/PBR shading. Alpha-tested geometry uses the same acceptance rules
for every shadow ray, including split BLAS and nested mirror paths.

This is a deterministic Vogel-disk visibility approximation, with a disk facing
each receiver. BRDF, lighting direction and inverse-square falloff still use the
center light; it is not a full physical area-emitter integral. Low sample counts
can show discrete bands. No frame-varying shadow noise or new denoising pass is
introduced. Only reflected direct-light visibility is softened; environment fill
is independent and primary shadows retain their selected shadow-map technique.
Changing radius, sample count or preview invalidates rough-reflection and final
TAA history. Controls survive resource reconstruction and reset with the light
or showcase. The profiler's main/trace intervals include the extra traversal work.
In rough reflections, reflection samples and shadow samples multiply traversal
work; compare budgets with the profiler rather than assuming a fixed frame cost.

The light smoke test also records a fixed-pose lighting series: brightness 7/1,
point light off, environment-only fill, zero intensity, moved light, moved while
disabled, both contributions enabled, and a PBR-style reference. Run:

```powershell
./build/Release/VulkanRenderingLab.exe --workbench-light-test --width 1600 --height 1000 --capture build/mirror-light-response/panel
python tools/analyze-mirror-lighting.py build/mirror-light-response/panel
python tools/analyze-mirror-shadows.py build/mirror-light-response/panel
```

The Pillow-based analyzer selects style-affected pixels in fixed floor/wall mirror
regions using the common-pose styles/PBR pair. It checks dimming, light-off versus
zero-intensity equivalence, independent environment fill, enabled-position response
and disabled-position invariance, excluding the UI and profiler. These sampled
image checks cover this showcase/camera, not all geometry or lighting situations.

The soft-shadow extension checks hard/zero-radius/one-ray pixel equivalence,
fractional visibility levels at 8 versus 32 samples, increased penumbra area at
radius 0.6 versus 0.2, actual shaded-image changes, zero-intensity equivalence,
and visibility preservation after an AO resource reconstruction. In the tested
1600 x 1000 capture, the floor/wall regions contained 1195/662 partial-visibility
pixels at radius 0.6 and 32 samples, versus 436/278 at radius 0.2. Both regions
resolved 7 intermediate levels with 8 samples and 31 with 32. Hard fallback and
reconstruction comparisons had zero channel difference. These are image
regression results, not a controlled performance benchmark.
Combined/split BLAS captures matched exactly for hard visibility, 32-sample soft
visibility and the final shaded result. Rough-reflection, reflection-lab and AS
panel smoke runs and alpha-aware ray validation passed synchronization checks.

## Suggested interview walkthrough

The [portfolio demonstration route](demo-guide.md) gives timed actions, a spoken outline, supported claims and recording preparation. For a longer conversation, use all four pages:

1. **Animated mirrors:** pause the character, compare mirror styles, then toggle ray-query reflections and AO. Explain how one GPU deformation output feeds raster and acceleration structures, and distinguish stylized shading from physical transport.
2. **Rough reflections:** compare guided filtering, then one versus eight reflection samples. Explain the noise/detail/cost tradeoff rather than presenting lower quality as a free optimization.
3. **Reflection sampling lab:** hold a common pose and 2-spp budget while switching Fixed, Spatial score and Temporal score. Inspect sample counts, temporal variation and color rejection, then replay the visibility step. Explain the single-rigid-object scope and mixed results.
4. **GPU visibility:** compare Hi-Z and frustum testing at a fixed view. Visible output should remain stable. Orbit to vary coverage, and finish with the shadow comparison. Use the profiler to discuss workload dependence, not to claim a benchmark from a live toggle.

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

In the original three showcases, GPU frame time is an exponential moving average of completed timestamp results. The graph displays recent GPU intervals, while phase values show the latest completed result. The reflection sampling lab instead shows the latest reported frame with its strategy, budget and preset, hiding intervals until its configuration matches the controls. It does not combine different strategies in an EMA. FPS is application frame rate, not an estimate derived from GPU milliseconds. Phase durations include dependencies/waits. The measured GPU interval excludes the independent UI submission, CPU work, acquire and presentation. Use command-line benchmark tools for controlled comparisons; the workbench changes framing and adds interactive UI work.

## Structure

- `src/Workbench/Showcase.h/.cpp`: renderer-independent preset catalog, twelve observation steps/limitations, session state, validated selection and deferred reset requests.
- `src/Workbench/ReflectionLabPanel.cpp`: sampling strategy, motion preset and reflection diagnostic controls for the rigid lab.
- `src/Workbench/ShowcaseController.cpp`: maps guided comparison actions to renderer operations and handles prerequisites.
- `src/Workbench/ShowcaseSmoke.h/.cpp`: automated comparison/rebuild/reset scenarios, isolated from normal UI flow.
- `src/Workbench/Workbench.h/.cpp`: UI layout, guide navigation, GLFW input integration, and the independent Vulkan UI pass.
- `src/main.cpp`: chooses the workbench or experiment entry point, maps catalog presets to startup configuration, and performs scene switching/rebuilding at frame boundaries. Scene-specific content and preset values live in the catalog.
- `src/Core/VulkanContext.cpp`: exposes renderer operations to the workbench and uses the workbench viewport framing consistently for raster, motion, depth reconstruction and ray queries.
- `src/Core/Renderer.cpp`: retains the existing rendering submission and timestamps, then optionally submits UI commands against the acquired swapchain image.
- `third_party/imgui`: pinned Dear ImGui 1.92.8 with GLFW/Vulkan backends and its MIT license. No new package download is required to build the UI. Segoe UI is used when installed on Windows; the bundled ImGui font is the fallback.

The UI follows the existing one-frame-in-flight fence. Resource changes wait for the prior submission. Its render pass loads the scene color and presents the composited image. Backend callbacks chain the renderer callbacks, which suppress camera/legacy control input when the UI owns it. Legacy experimental controls remain available outside the workbench.

## Checks

The unified [portfolio acceptance entry](../tools/verify-portfolio.ps1) builds Release, runs CTest and the default-entry/showcase checks, and writes a versioned execution report, logs and screenshots below `build/portfolio-acceptance`. The dated records below describe earlier validation runs and retain their original test counts.

The 2026-12-03 portfolio acceptance passed the Release build, all 21 CTest targets, the ordinary workbench entry and all four showcase verification groups on integration baseline `fa58d1d`. It includes the lab's timing attribution and variance view checks. The [portfolio demonstration guide](demo-guide.md) records the presentation route and the scope of this acceptance.

```powershell
cmake --build build --config Release -j 6
ctest --test-dir build -C Release --output-on-failure
.\tools\verify-workbench.ps1
.\tools\verify-visibility-workbench.ps1
.\tools\verify-rough-workbench.ps1
.\tools\verify-reflection-lab.ps1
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

## Character locomotion

Select **Character locomotion** in the left panel, or launch with `--workbench-character`. This scene uses `final.glb`. Authored walking is enabled by default: local TRS and morph weights blend between a fixed Idle pose and the walking clip, and playback phase advances from actual travel distance divided by the reference speed. Disable Authored walking to compare the existing procedural controller and two-bone leg IK. Changing mode resets the character.

Click the scene to return focus from UI controls, then use arrow keys to move and turn. Space pauses movement. The Character control panel provides reset, simulation time scale, reference walking speed and current blend/time readouts. Leg-IK comparison and skeleton/contact debug lines are available in procedural mode. Reset showcase rebuilds the scene and restores its initial character and control settings. The animation clip selector and timeline are omitted because this mode depends on input history.

The final pose feeds GPU skinning, shadows, prepass and dynamic ray-query mirrors. Ground is a fixed plane; terrain queries, obstacle collision and cloth collision are not implemented.

For a deterministic movement, pause/resume, IK comparison, reset and scene-switch smoke run:

```powershell
.\build\Release\VulkanRenderingLab.exe --workbench-character-test --frames 145 --capture-frame 144 --capture build/character-lab.png
```

### Inspect a walking cycle

The character showcase now starts with the pose-matched source interval **0.416666667–1.875 seconds**, rather than the whole clip. It closes the full-body pose but still has endpoint velocity differences; see the [cycle analysis](animation/walking-cycle.md). Launch `--workbench-character --walk-loop-preview` to inspect the default in place, or add paired `--walk-loop-start` / `--walk-loop-end` values to compare a custom interval.

In **Character locomotion**, leave **Authored walking** enabled and expand **Loop inspection**. **Loop in/out** select source-clip times in seconds, with a minimum 0.02-second interval. The selection also limits distance-driven walking after leaving preview. **Full clip** restores the original range.

**In-place preview** resets character movement and plays the selected interval at full authored pose weight, independently of arrow-key input. **Show start/end** pause at the exact source endpoints; **Clip time** scrubs and pauses, **Play loop** resumes, and **0.25x** selects slow playback. Turning preview off resets movement while retaining the selected interval. Loop range and preview cursor survive window/render-resource rebuilds; restarting the application or resetting the showcase restores defaults. No GLB or keyframe data is rewritten.

The cyan left-foot and orange right-foot curves show calibrated sole proxies in rig X/height coordinates. Squares mark starts, rings mark ends and white dots mark the current source-clip cursor. The horizontal line is the Idle reference ground. Endpoint gaps and the lowest proxy height help identify a seam or ground penetration; they do not establish a support phase or verify a seamless full-body cycle. Curves are cached until the range changes.

Run `--workbench-loop-test --frames 80 --capture-frame 79 --capture build/walk-loop.png` to exercise trimming, exact-end seeking, slow preview, wrapping, reset and renderer rebuild restoration with the inspector open. CPU authored-walk tests check endpoint poses against non-looping source samples, invalid ranges and preview-state restoration.

### Draft contact calibration

Expand **Character locomotion → Contact calibration**. With authored foot locking disabled, these diagnostic controls do not alter keyframes or geometry. Explicitly enabling authored foot locking uses the draft windows and ground reference for IK targets; the rendered floor itself is unchanged.

- **Show draft labels** enables green support / orange swing timing labels and screen-space foot markers. They express the editable schedule, not detected collision. Labels are inactive during Idle and partial Idle/walk blends; in-place full-pose preview is the clearest inspection mode.
- **L/R in/out** use normalized phase of the selected loop. Start is inclusive, end exclusive; start greater than end crosses the seam. Initial drafts are L `[0.62, 1) ∪ [0, 0.22)` and R `[0.12, 0.66)`, based on backward foot travel and alternation. They are not accepted contact annotations.
- **Ground delta** shifts an analysis reference relative to the Idle shoe calibration. **Idle reference** restores zero; **Sampled minimum** places the reference at the lowest sampled shoe vertex in the loop. This lower-envelope choice is not a validated stance plane and can leave other frames above it.
- The viewport panel shows the two schedules, current phase, sampled shoe clearance and source-cycle shoe-height curves. Cyan denotes left and orange right on the height graph; green/orange on the schedule denote support/swing. The white height line is the chosen reference. Screen-space rings mark current sampled lowest vertices and do not perform depth/occlusion or collision tests.

Shoe-height samples use vertices with at least 99.9% weight under each Foot subtree, with morph weights and animated toe joints evaluated. CPU evaluation follows the current DQ or linear skinning mode, including rigid-matrix fallback. This is more informative than transporting a fixed Idle sole proxy with Foot alone, but it is still a selected vertex sample rather than a full collider. Source curves are cached by loop range and skinning mode.

Contact windows, label state and reference offset survive character reset and renderer-resource rebuilds. Editing the loop range disables the labels so old timings cannot silently apply to a new interval. Restarting/resetting the showcase restores default drafts with labels disabled.

Run `--workbench-contact-test --frames 80 --capture-frame 79 --capture build/walking-contact.png` for phase transitions, reference changes, stale-label invalidation and resource-rebuild restoration. `AuthoredWalkingTests` also covers cyclic half-open windows, calibration metadata not changing poses/history revisions, skinning-mode cache invalidation and shoe markers matching sampled minimum vertices.

![Draft contact schedules, shoe heights and foot markers](images/walking-contact.png)


### Authored foot locking (experimental)

In Character locomotion, **Experimental gait adaptation** is off by default. Enable it to compare generated foot/knee/start-stop behavior using editable contact windows; its timing labels are hypotheses rather than measured contacts. In-place loop preview bypasses locking so source-animation inspection remains available. Enabling/re-enabling while paused requires resuming playback to acquire fresh anchors.

At a support transition, the controller records a sampled shoe vertex's world anchor on the selected ground-reference plane. The selected vertex remains the same throughout that support interval; its changing toe/morph deformation is evaluated each frame. The authored Foot orientation and roll remain intact; this first version locks position, not orientation. Contact influence fades near the window boundaries, is rate-limited over simulation time, and blends to the authored trajectory instead of replacing it abruptly.

Two-bone IK moves the ankle toward the weighted anchor while preserving bone lengths. Pelvis lowering is limited to 12% of leg length and bounded in speed. When the pelvis moves, the swing leg is also solved toward its original authored world-space ankle trajectory and orientation; source upper-body animation and toe-local motion remain intact. This is point anchoring, not a full sole collider: other shoe vertices may still cross the plane, and cloth has no collision.

Readouts show influence, source/corrected anchor errors, ankle reach as a fraction of leg length, pelvis offset and target clamping. Markers show stored anchors while their influence is active. `clamp` means the requested ankle target was outside the two-bone annulus; the solver preserves bone lengths and reports residual error rather than stretching the skeleton. Error values refer to the selected shoe vertex, not every sole vertex.

Character reset clears anchors while preserving the enabled option. Loop edits disable the option and labels. Ground/window/skinning edits invalidate anchors; switching gait modes disables authored locking. Snapshot restoration preserves the anchor, selected vertex, influence and pelvis state across renderer rebuilds. Toggle changes reset motion history. Disabling the option restores the authored pose at the same movement position and phase.

The initial straight-line acceptance has been extended with the bounded replay route below, including stopping, turning and a half-speed segment. Terrain, collisions, arbitrary timing windows and unrestricted motion remain outside the acceptance scope. Poor windows or unreachable targets remain visible through the diagnostics.

CPU checks run 600 straight/stop frames, verify fixed anchors, selected-vertex error, bone lengths, swing-target preservation, snapshots and settled history. The GPU run checks skinning against CPU vertices, motion reprojection, matching prepass/main depth and Ray Query hit/material references. Reproduce with:

```powershell
.\build\Release\VulkanRenderingLab.exe --workbench-foot-lock-test --frames 480 --capture-frame 240 --capture build/authored-foot-lock.png
.\build\Release\VulkanRenderingLab.exe --workbench-foot-lock-gpu-test --width 1000 --height 640 --frames 150
```


In the default 600-frame straight/stop CPU fixture (ground offset zero, L support `[0.62,0.22)`, R `[0.12,0.66)`, reference speed 1.25), 168 left-foot and 138 right-foot frame samples reached full influence without clamping. Maximum source anchor distance was about 0.3092 model units; the maximum corrected distance among fully weighted, reachable samples was about 0.000064. These maxima are separate summaries, not a paired percentage improvement. The maximum pelvis lowering was about 0.0209 model units, below the configured cap. The fixture recorded no clamped targets; other windows, references or motion can still clamp.

The contact inspector's cached height curves remain the uncorrected source cycle. Live clearances use the final corrected pose. The draft windows have not become validated contact detection merely because a selected vertex can be held. Foot orientation, full-sole contact, terrain and cloth remain outside this first version's lock constraints.

![Authored point locking with source foot roll preserved](images/authored-foot-lock.png)


### Starting, stopping and turning replay

Use **Replay / IK on** and **Replay / IK off** in Character control to reset the actor, phase and camera and run the same **12.5 simulation-second** input sequence with the current loop/contact settings. The sequence is ready → forward → stop → left turn → reverse → short stop → half-speed turn → settle. Requested walking travel and heading match before release; grounded natural-pace replay uses its own phase-aware braking distance. The legacy slow diagnostic route retains the paired actor path. Time scale and pause affect simulation time; the route owns input until **Return to manual**. Finishing holds a settled pose rather than teleporting or restarting. The route clock and release state survive renderer rebuilds.

Releasing movement input starts anchor release before the walk-to-Idle transition. Influence fades out at a bounded rate over 0.2 simulation seconds; walk-to-Idle blending is slower than walk entry. An anchor also fades between 10° and 25° of body-heading change from capture. At 25° it is blocked until that foot leaves its current support window, preventing repeated mid-stance re-anchoring. An unreachable target similarly blocks its anchor and releases it. Foot roll remains authored; this does not add a rigid foot-orientation constraint. Release reasons are per-anchor history and can remain visible after influence reaches zero. A blocked anchor has an orange release marker rather than a green draft-support marker.

CPU acceptance compares the IK-on and IK-off paths, checks that blocked anchors only lose influence, restores a snapshot during release, and runs the route at 30/60/120 Hz. In the 60-Hz fixture, 123 fully weighted reachable foot samples had maximum anchor error about 0.000015 model units, with one turn-triggered and two stop-triggered releases and no clamped targets. Maximum knee-world rotation change was about 5.37° per frame. The maximum ankle-position step was about 0.108 model units in both the source baseline and corrected route; this is a coarse continuity guard, not a claim that the source animation or blends need no artistic refinement.

```powershell
.\build\Release\VulkanRenderingLab.exe --workbench-route-test --frames 800 --capture-frame 367 --capture build/locomotion-route.png
.\build\Release\VulkanRenderingLab.exe --workbench-route-gpu-test --width 1000 --height 640 --frames 150
```

The first run covers the full route, settled history and a renderer rebuild during turning. The GPU-reference run simulates the prefix on the CPU to 4.25 seconds, then checks 150 rendered frames across the turn/reverse transition, including the heading-triggered release. It does not claim GPU reference coverage for every frame of the whole route. Both bounded runs fail if closed before completion. The ordinary workbench can replay the same route interactively without reference-readback overhead.

![Repeatable route and turning release diagnostics](images/locomotion-route.png)

## Stair ascent

Select **Stair ascent** or launch with `--workbench-stairs`. Replay buttons compare foot-placement IK with uncorrected neutral legs along the same scripted body path. Four treads share their height definition with CPU shoe-clearance checks. See [course design and limitations](stair-ascent.md). **Walk + stairs** is the default: arrow keys move relative to the camera on the ground and upper platform. Approach the green bottom corridor to climb; the last placement transfers actual feet into free platform walking. Platform edges block walking. Face the upper opening and move toward it to descend, then resume ground walking. Entrance checks retain lateral foot positions and validate complete shoe bounds. No mid-stair turning is supported. Manual up / down selects the original isolated controls, including planted-foot top turns; Replay selects scripted ascent and timeline inspection.

Authored locomotion now fits source backward foot travel to cruise speed and cycle distance. Movement pace scales body movement and animation together. The open one-unit-grid stage provides room to judge travel. Stair cadence derives from the source half-cycle and its body path is continuous; use move/phase inspection markers rather than historical absolute timestamps.

For normal-speed continuous review, run `tools/record-motion-review.ps1`. Fixed-world-side-view videos and CSVs are written to `build/motion-review`. The walk includes approximately five footfalls and a stop; the paired source/grounded comparison uses identical body inputs. Grounded stopping now completes a landing, gathers the trailing foot and then enters Idle. Use `tools/record-stop-review.ps1` for two release-phase videos and traces; Character control displays the current stop stage.


### First-step review

With authored walking and Experimental gait adaptation enabled, starting from rest now keeps one shoe planted while the first step reaches a cycle-aligned landing. The Character control panel shows the first foot and the handoff stage. Releasing early follows through into the stop planner; a completed stop can begin another first step from the current feet. Source-only preview retains raw Idle/walking blending.

Run `tools/record-start-review.ps1` for a fixed-side, normal-speed short-tap / full start / turned restart sequence, with stage CSV and validation-layer checks. Captures and the 60 fps video are written to `build/start-review`. CPU startup checks include both feet, 30/60/120 Hz, support drift, ankle/knee continuity and restoration during the first step and handoff.


For stop/turn review, use `tools/record-start-review.ps1 -Mode Turn -OutputDirectory build/stop-turn-review`. This records walking into a turn, a mid-turn release, and a restart toward the original direction. Grounded standing uses a walking-compatible leg stance; steering has angular acceleration/deceleration, and the root retains a small forward drift until the gathering foot lands. `turn-stop.mp4` and the stage/yaw CSV are written alongside a validation report.


### Authored animation reference (current default)

Character locomotion now opens in Control locomotion with adaptation disabled and linear glTF skinning. Original full clip plays the complete walking clip once at native speed, without Idle blending or procedural bone corrections, and holds its final pose. Use its original-time slider to inspect keys or the button to restart. Control locomotion returns to the trimmed interval and fitted-stride control, retaining original Idle/walk joint-local blending. Dual-quaternion skinning is an explicit optional skin-deformation comparison.

Experimental gait adaptation opts into all previous foot planning, standing-pose replacement, knee IK and generated start/stop/turn behavior; it is disabled during clip preview. Replay authored / Replay adapted reset the same movement interval and input route. Use `tools/record-authored-baseline.ps1` for native-speed original-clip and moving-authored references in `build/authored-baseline`.



### Interactive scope

Control locomotion is the interactive workflow; Original full clip is its source reference. The authored walking base remains under input-driven travel, speed and heading, with procedural adaptation available for comparison. walkingEntry / walkingIdle are ending poses and are not used as locomotion transitions. There is no automatic ending chain or fixed ending-phase wait in the controller. The original animations remain in the asset.
