# Reflection sampling lab in the renderer workbench

Open **Reflection sampling lab** in the left scene selector, or launch it directly:

```powershell
.\build\Release\VulkanRenderingLab.exe --workbench-lab
```

![Reflection sampling lab with motion presets, sampling policies and completed GPU timings](images/reflection-sampling-lab.png)

The existing animated mirrors, rough reflections and GPU visibility showcases
remain available. The lab starts with fixed 2-spp sampling, translated-hit
tracking and temporal color history. Its checkerboard cube, mirror floor and
camera are shared by all three sampling strategies.

## A short demonstration

1. Select **Stationary convergence**. Pause the object, then switch between
   **Fixed**, **Spatial score** and **Temporal score** at the same average budget.
   Strategy changes reset history; allow a few frames to settle.
2. Select **Continuous motion**, then inspect **Sample count**, **Temporal
   variation** and **Color history rejection**. Return to **Shaded result** to
   judge what those diagnostics mean for the final image.
3. Select **Visibility step**. The object jumps once at 1.0 seconds and then
   holds. **Replay preset** resets the clock, camera and history for another run.
   Toggle translated-hit tracking or temporal color history for guided baselines.

Pausing holds the object's pose; stochastic sampling and history still advance.
Changing strategy keeps the camera and object clock. Selecting/replaying a
preset returns to the common starting camera. **Reset showcase** restores fixed
2-spp sampling, continuous motion, shaded output and the default history controls.
Window or AO-resolution rebuilds preserve the active experiment settings.

## Diagnostics and timing

| View | Meaning |
| --- | --- |
| Shaded result | Final scene with reconstructed reflections |
| Color history age | Blue to yellow as reused color history grows |
| Color history rejection | Green reuse; blue reset; amber outside; red receiver; magenta roughness; orange reflected hit |
| Raw / Spatial / Temporal | Three screen regions of the same frame |
| Sample count | One attempt is blue; eight or more are red; nonparticipants are dark |
| Temporal variation | Low variation is blue, high variation yellow; gray has no statistics |

Temporal variation is available with **Temporal score**. Fixed/spatial strategies
do not collect these moments. The display shows the normalized temporal
luminance deviation used by the score, not an unbiased per-ray variance.
Color rejection describes the reconstruction pass; its validation need not
match the nearest statistics lookup exactly.

Average budgets range from 1 to 4 attempts per rough receiver pixel, with exact
8×8 tile conservation and a one-attempt minimum. Budget one cannot redistribute
work. Sharp receivers and deterministic guide/shadow queries are outside this
redistributed budget.

The profiler identifies the strategy, mean budget and motion preset belonging
to its latest reported GPU frame. After a control change it hides intervals
until a matching frame has been collected. Values are latest-frame intervals,
not an average spanning different strategies. Trace, spatial, temporal/history,
AS update and total intervals remain separate. These live readings are not a
controlled equal-quality benchmark.

The underlying experiments show mixed local image-quality results and no
demonstrated speedup. This is one translated rigid object on a flat receiver;
it does not generalize reflected-hit motion to arbitrary skinned meshes.
See the [adaptive baseline](reflection-adaptive-sampling.md) and
[temporal-moment study](reflection-temporal-variance.md) for measured results.

## Verification

```powershell
.\tools\verify-reflection-lab.ps1
```

The automated presentation test exercises all three strategies and motion
presets, timing attribution across changes, variance/rejection/sample views,
scene transitions, reset, AO-resolution rebuilding and a compact 1000×640
window. Separate verified GPU runs check variance presentation against CPU
reference colors for fixed, spatial and temporal modes. Screenshots and Vulkan
synchronization logs are written under `build/reflection-lab-validation`.
