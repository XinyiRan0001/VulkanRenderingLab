# Dynamic character: BLAS refit versus rebuild

This experiment uses the current `assets/models/character/final.glb` and its
authored `walking` clip as a rendering workload. It does not modify the walking
controller, source keys or ending poses.

`--ray-blas-operation refit|rebuild` selects the mutable BLAS operation on every
submitted frame. Refit remains the default. Rebuild uses Vulkan BUILD mode with
a null source AS and the existing destination allocation; refit uses UPDATE
mode with the same source/destination. Both retain `PREFER_FAST_TRACE` and
`ALLOW_UPDATE`, identical input geometry and identical scratch/backing capacity.
Scratch storage already covers the larger of build and update requirements.
This isolates the operation; it is not a comparison against a separately tuned,
non-updatable rebuild-only AS allocation.

TLAS remains an update in both cases. Combined mode processes the whole scene
BLAS; split mode rebuilds/refits only the mutable prefix and retains the static
BLAS. GPU skinning, dynamic triangle gather, synchronization and hit metadata
are shared. The operation is reapplied when the renderer is reconstructed.

## Reproduce

### Interactive Workbench

Open **Animated mirrors** or **Character locomotion**, then expand
**Acceleration structures** in the right inspector. Select **BLAS refit (update)**
or **BLAS rebuild**. The panel reports the current combined/split layout and the
latest matching BLAS, TLAS and total GPU intervals. TLAS remains an update in both
modes. Static scenes and fixed-pose AS reuse disable this control.

Switching waits for the preceding submission and re-records the render commands.
Each policy change has a revision, captured with the submitted frame. Old or
intermediate-policy timings show a waiting message instead of being attributed
to the new selection, including quick refit/rebuild/refit changes. The profiler's
EMA and history reset on a policy change. Window/AS resource reconstruction
preserves the choice; resetting or changing showcase restores its default.
Pause animation for a steady pose comparison. Interactive timings include the
current camera and scene settings and are not a replacement for paired captures.

`--workbench-as-test` exercises switches, rapid reversal, resource reconstruction,
reset and showcase changes, checking completed timing provenance. For captures:

```powershell
./build/Release/VulkanRenderingLab.exe --workbench-as-test --width 1600 --height 1000 --capture build/workbench-as/panel
```

### Controlled benchmark

Build Release, then run:

```powershell
./tools/benchmark-dynamic-character.ps1
```

Default output is `build/dynamic-character-ray/`. Use `-ValidateOnly` or
`-BenchmarkOnly` to run a phase separately. Timing defaults are 300 warmup frames,
1000 measured frames and three repeats for each layout/operation combination.
Refit/rebuild execution order alternates between repeats. Lighting is frozen;
the authored animation continues at fixed 1/60 s steps. Linear glTF skinning is
explicitly selected; skinning/triangle buffers use the current device-local defaults.
Use a fresh output directory for another capture; the harness rejects existing
phase outputs to prevent stale runs from entering the summary.

Validation runs at 641 x 361 with Vulkan synchronization validation and per-frame
CPU/GPU skinning, raster-to-AS geometry and alpha-aware ray checks. Each completed
AS triangle packet emits a diagnostic position hash. The analyzer requires at
least ten distinct states, matching input sequences between operations, the
expected operation in every readback, and matching final RGB images within one
8-bit level. This prevents a frozen pose from masquerading as a dynamic test.
Hashes are diagnostics, not a proof of geometric equivalence; independent vertex
and ray tests provide the correctness checks.

Performance runs at 1280 x 720 without verification readbacks or validation
layers. The existing timestamp CSV separates skinning, gather, BLAS, TLAS, AS
total, prepass, shadows, main rendering and GPU total. Metadata now records
`blasOperation`, and the harness checks that animation is playing and the layout
and operation match the run name. Commit, tracked diff and exact timing arguments
are saved beside the raw data. `summary.csv` validates complete frame sequences
and reports per-run mean, median and nearest-rank P95.

Compare BLAS cost together with main-pass traversal and total GPU time. A cheaper
update does not automatically imply a cheaper frame, and rebuilding can change
traversal quality. These intervals include GPU dependencies; main-pass time is
not a pure ray traversal measurement. Unlocked GPU clocks and thermals require
repeated paired measurements. Startup allocation and diagnostic readbacks are
outside steady-state timing. The workload is one character, not a crowd or a
general conclusion about all deformation.

## Measured results, 2026-12-05

RTX 4050 Laptop GPU, 1280 x 720, 300 warmup + 1000 measured frames per run.
Each row averages three equally sized runs. Values are GPU milliseconds.
AO and shadows remain enabled; reflections use the existing stylized mirror path.

| BLAS layout | Operation | Skinning | Gather | BLAS | TLAS | AS total | Main | GPU total |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Combined | Refit | 0.0619 | 0.0284 | 0.1295 | 0.0109 | 0.1712 | 0.6850 | 2.0426 |
| Combined | Rebuild | 0.0611 | 0.0281 | 0.4219 | 0.0105 | 0.4629 | 0.6647 | 2.2790 |
| Split | Refit | 0.0661 | 0.0303 | 0.1220 | 0.0115 | 0.1663 | 0.7538 | 2.1346 |
| Split | Rebuild | 0.0660 | 0.0299 | 0.3657 | 0.0113 | 0.4093 | 0.7373 | 2.3447 |

Refit reduces mean BLAS-stage cost by 69.3% combined and 66.6% split relative to
rebuild. Mean GPU total is 10.4% and 9.0% lower respectively. Rebuild has slightly
lower main-pass means, but that does not offset its construction cost here.
These are measured differences under unlocked clocks, not a new optimization
against the previous default: the renderer already used refit. Combined and
split groups ran sequentially; their absolute frame times are not a controlled
interleaved layout comparison. Combined/refit remains the default.

All 12,000 timestamp samples passed completeness/finite-value checks. Four
validation processes completed 60 frames each, with 60 distinct geometry hashes
per process, identical per-layout refit/rebuild geometry sequences and exactly
RGB-identical final images. CPU/GPU skinning, raster-to-AS vertices, alpha-aware
rays, motion reconstruction and Vulkan synchronization checks passed. Final-image
equality does not prove image equivalence at every intermediate frame or for all
possible rays. RayQueryMathTests and Release compilation also passed.

The [per-run mean/median/P95 summary](benchmarks/data/dynamic-character-rays/summary.csv),
[validation report](benchmarks/data/dynamic-character-rays/validation.json) and
[raw CSVs, arguments, logs and validation images](benchmarks/data/dynamic-character-rays/captures.zip)
are archived. Extract the archive before passing its `timing-*.csv` files to
`tools/summarize-ray-timings.py`. The archive records base commit `df5dd16` plus
the experiment's tracked working-tree patch; the final CLI help and harness
metadata/stale-output guards were added after collection without changing the
measured GPU path.

After extraction, `python tools/analyze-dynamic-character.py <extracted-directory>
--frames 60` reproduces the dynamic geometry and image validation report.

![Current walking character reflected by floor and wall mirrors](benchmarks/data/dynamic-character-rays/character-reflections.png)
