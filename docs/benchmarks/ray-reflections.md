# Ray Query reflection timing

This is a dated experiment log. Descriptions and future-work notes inside earlier experiments refer to their captured version. The [systems overview](../renderer-overview.md) consolidates current defaults, all later AO optimizations and workbench features; [README](../../README.md) summarizes selected results.

The committed [measurement archive](data/ray-reflections/README.md) contains the complete raw captures, arguments, process logs and regenerated summaries behind this report. Build paths below identify the original local run locations.

Run from the repository root after a Release build.

```powershell
.\tools\benchmark-ray-reflections.ps1
python tools/summarize-ray-timings.py 'build/ray-benchmark/reflections-*.csv' > build/ray-benchmark/summary.csv
```

The script runs the animated Hello showcase at 1280 x 720 with reflections enabled and disabled. It alternates execution order between repeats. Each process warms up for 300 frames and records 1000 completed GPU frames. Animation advances by 1/60 second per submitted loop iteration and the light is frozen. Both modes retain skinning, triangle gather, BLAS update and TLAS update. The script records console logs, arguments, the commit and the tracked working-tree diff beside the CSVs.

For a short integration check use `-Warmup 5 -Samples 10 -Repeats 1`. For a single custom capture use:

```powershell
.\build\Release\VulkanRenderingLab.exe --ray-query-scene --animated-scene assets/models/character/character.glb --animation Hello --ray-reflections on --ray-timing build/ray-on.csv --ray-warmup 300 --ray-measure 1000
```

`--ray-timing` sets the frame limit to warmup + measured + 1 because timing readback consumes the preceding submission. The last extra submission is outside the measured interval. Early closure or missing timestamp results cause sample-count validation to fail. Resizing or minimizing aborts capture through the existing timing guard. Input callbacks are disabled during collection. Use separate runs for validation, captures and diagnostic readbacks.

## Timestamp boundaries

All CSV durations are GPU milliseconds. Frame zero is the first measured frame after warmup.

Fixed-pose validation times in this report refer to requested `--animation-time` values. Playback clamps requests to the clip duration. For Hello, a request of three seconds evaluates the clip-end pose at approximately 2.083 seconds.

| Column | Interval |
| --- | --- |
| skinning_ms | Existing GPU skinning region |
| prepass_ms | Normal/depth/motion prepass interval, appended in the skinning-output experiment |
| gather_ms | Start of AS update through completion of triangle gather and its following dependencies |
| blas_update_ms | End of gather interval through BLAS update completion |
| tlas_update_ms | End of BLAS interval through TLAS update completion, including the intervening dependency |
| as_update_ms | Entire RecordUpdates region, including final dependencies and optional verification work |
| main_ms | Main render pass, including inline mirror Ray Query shading |
| total_ms | Existing GPU interval from before skinning through the end of the main pass |
| reflection_trace_ms | Separate rough-reflection trace pass, zero for the stylized mirror path |
| reflection_filter_ms | Rough-reflection spatial filtering, zero when absent |
| reflection_temporal_ms | Rough-reflection temporal filtering, zero when absent |

These timestamps use top/bottom-of-pipe boundaries consistent with the existing instrumentation. Their intervals include dependency waits and instrumentation overhead. Fine-grained timestamps can affect scheduling. The AS total can exceed the sum of gather, BLAS and TLAS because it also includes the final dependencies. GPU total excludes CPU work, acquire and presentation, so it is unsuitable as an end-to-end FPS measurement.

## Interpreting the baseline

The current dynamic showcase uses one combined scene BLAS with 20119 triangles and a TLAS with one instance. The build log records the geometry count for each run. Static scene geometry is included in each dynamic update.

Compare main_ms and total_ms between matched on/off runs, retaining the per-run mean, median and nearest-rank P95. The difference includes ray traversal, hit shading, lighting and mirror-path processing. The coarse rough-reflection trace column cannot isolate mirror traversal. Check skinning and AS durations across modes for clock or power differences before attributing the entire frame delta to reflection work.

GPU clocks, power and thermals are uncontrolled. Keep other GPU applications idle and record external conditions when using these captures in a report. Repeatability across runs matters more than a single capture. Splitting static/dynamic BLAS and comparing fixed-pose AS reuse are subsequent experiments.

## Initial local baseline, 2026-11-30

NVIDIA GeForce RTX 4050 Laptop GPU, driverRaw 2559803392, Release, 1280 x 720, Hello animation, stylized mirrors enabled. Each row represents 1000 measured frames after 300 warmup frames. Run order was on/off, off/on, on/off. Values below are per-run means in milliseconds.

| Run | Reflections | Gather | BLAS | TLAS | AS total | Main | GPU total |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | on | 1.297 | 0.274 | 0.010 | 1.584 | 0.688 | 5.485 |
| 1 | off | 1.315 | 0.278 | 0.011 | 1.606 | 0.444 | 5.301 |
| 2 | off | 1.323 | 0.264 | 0.011 | 1.600 | 0.442 | 5.328 |
| 2 | on | 1.472 | 0.285 | 0.010 | 1.770 | 0.709 | 6.095 |
| 3 | on | 1.458 | 0.295 | 0.010 | 1.765 | 0.706 | 5.983 |
| 3 | off | 1.520 | 0.313 | 0.011 | 1.845 | 0.444 | 5.914 |

The main-pass on/off mean differences are 0.244, 0.268 and 0.262 ms. Gather is the largest measured part of the AS update region. Skinning means vary from 1.584 to 1.951 ms across these runs, demonstrating variation outside the reflection shader. Whole-frame differences range from 0.069 to 0.767 ms and require further controlled runs before making a precise performance claim.

Raw captures, arguments and logs are generated under `build/ray-benchmark/`; `summary.csv` contains mean, median and P95 per metric and per run. These local build outputs are untracked. The 10-frame smoke runs check integration only. Animated on/off, static mirrors and rough reflections completed successfully, and all 17 existing CTest targets passed.

## Fixed-pose update comparison

```powershell
.\tools\benchmark-ray-reflections.ps1 -OutputDirectory build/ray-fixed-benchmark -FixedPose 1
python tools/summarize-ray-timings.py 'build/ray-fixed-benchmark/reflections-*.csv' > build/ray-fixed-benchmark/summary.csv
```

This experiment fixes Hello at one second, freezes lighting and hides playback controls in both modes. `every-frame` retains gather and both AS updates. `reuse` performs the selected pose's first skinning/gather/AS submission, waits for completion, then re-records the command buffers with further gather and AS updates disabled. Skinning still executes every frame in both modes. The first completed submission is discarded during warmup, which must be at least one frame. This avoids reusing the initial imported geometry before the selected pose has been evaluated.

The explicit mode requires `--animation-time` and an animated ray scene. It locks input and rejects resize, diagnostics and state cycling. Without `--ray-update-mode`, existing playback and updating behavior is retained. CSV metadata records the update mode, playback state and selected time.

For an independent image check, run each mode with `--animation-time 1 --ray-update-mode every-frame|reuse --frames 5 --capture-frame 4 --capture path.png`, alongside the usual ray scene, character and Hello options. The local 1280 x 720 captures in `build/ray-fixed-smoke/` matched exactly in all RGB channels. This verifies that the tested fixed pose's reflected image survives AS reuse. It does not justify reusing acceleration structures while geometry moves.

## Gather inspection

`ray_query_gather.comp` dispatches one invocation per triangle. Each invocation loads three vertex indices, gathers three positions, three normals and three UVs from the deformed vertex buffer, then writes eight vec4 fields into a 160-byte triangle record. The material color and properties remain initialized from the CPU. Shared indexed vertices are fetched repeatedly across neighboring triangles. Each triangle has 96 bytes of vertex attribute payload, 16 bytes of index metadata and 128 bytes of output writes, before cache effects and hardware transaction granularity.

The current showcase contains 20119 triangles. The four static spheres contribute 9216 triangles and the four static quads contribute eight, so 9224 triangles, about 45.85%, are gathered and refitted despite remaining stationary. The character contributes the remaining 10895 triangles. The output triangle buffer occupies 3219040 bytes, with 2575232 bytes of attribute writes per gather dispatch.

Both the source vertex buffer and triangle output request HOST_VISIBLE | HOST_COHERENT memory. `Buffer::FindMemoryType` selects the first compatible type. This warrants testing GPU-local placement, but those requested flags alone cannot establish which physical heap or interconnect limits performance. The existing gather timing also includes the initial dependency and following barriers. A costly interval therefore does not establish that the gather shader's arithmetic is the bottleneck.

The static fraction makes separating static and dynamic gathering a concrete candidate. Splitting BLAS also requires adapting hit indexing and validating alpha-aware and stylized mirror paths. GPU-local triangle storage would require staging upload and readback support for existing verification. Either change should be measured independently against this baseline before combining them.

## Fixed-pose results, 2026-11-30

The successful three-repeat capture is in `build/ray-fixed-benchmark-retry/`, with 1000 measured frames after 300 warmup frames per run. Hardware and resolution match the initial baseline. Hello is frozen at one second, reflections remain enabled and skinning continues in both modes. Values are per-run GPU means in milliseconds.

| Repeat | Mode | Skinning | Gather | BLAS | TLAS | AS total | Main | GPU total | GPU total P95 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | every-frame | 1.516 | 1.262 | 0.264 | 0.010 | 1.538 | 0.672 | 5.356 | 5.507 |
| 1 | reuse | 1.585 | 0 | 0 | 0 | 0 | 0.673 | 3.930 | 4.071 |
| 2 | every-frame | 1.498 | 1.247 | 0.260 | 0.010 | 1.520 | 0.671 | 5.318 | 5.370 |
| 2 | reuse | 1.625 | 0 | 0 | 0 | 0 | 0.675 | 3.973 | 4.113 |
| 3 | every-frame | 1.516 | 1.266 | 0.269 | 0.010 | 1.547 | 0.672 | 5.367 | 5.428 |
| 3 | reuse | 1.473 | 0 | 0 | 0 | 0 | 0.674 | 3.818 | 3.853 |

Across the equally sized runs, GPU total averages 5.347 ms with updates and 3.907 ms with reuse, a 1.440 ms reduction, about 26.9% of the measured GPU interval. Per-repeat reductions range from 1.345 to 1.549 ms. Main-pass means remain within 0.671–0.675 ms. Gather accounts for about 82% of the measured AS-update region in the every-frame runs.

This measures the cost of repeating the complete update chain for a stationary pose. It does not predict the savings available while the character animates, nor isolate host memory, duplicate vertex reads or barrier cost individually. Static geometry elimination and GPU-local buffer placement remain unimplemented experiments. The code inspection and current timing justify measuring those next, with static gather elimination providing a direct test of the 45.85% redundant triangle workload.

An earlier attempt in `build/ray-fixed-benchmark/` was interrupted by window minimization during repeat two. Its incomplete CSV was rejected and excluded from these results. The successful retry retained fixed resolution throughout. Release build, all 17 CTest targets, short fixed-pose CSV checks and the exact RGB image comparison passed.

## Dynamic triangle gather

The default gather now updates only triangles referencing the animated vertex range. The animated mesh builder puts all rig primitive vertices first, followed by static scene vertices. The caller supplies that prefix length explicitly. A triangle with any vertex in the animated range remains in the dynamic work list. Callers that omit the range retain gathering of all vertices in a deformed buffer.

Build creates a gather metadata list with dynamic entries first. Each entry stores three vertex IDs and its original triangle ID. The shader uses the work index to read metadata and the original triangle ID to write attributes. This preserves primitive indexing, materials, alpha handling and hit shading. Static records retain their initialized scene-space positions, normals and UVs. Only gather's dispatch count changes, from 20119 to 10895 triangles for the Hello showcase. The combined BLAS still refits all 20119 primitives, and TLAS updates still run.

Use `--ray-gather all` for the full-gather reference or `--ray-gather dynamic` for the optimized path. CSV metadata records both the selected mode and dispatch triangle count. The script's original reflection on/off and fixed-pose comparisons explicitly select full gather to preserve their historical baseline. Compare gather modes with animated playback using:

```powershell
.\tools\benchmark-ray-reflections.ps1 -OutputDirectory build/ray-gather-benchmark -CompareGather
python tools/summarize-ray-timings.py 'build/ray-gather-benchmark/reflections-*.csv' > build/ray-gather-benchmark/summary.csv
```

The script alternates all/dynamic order between repeats and keeps reflections enabled in both modes. This isolates static gather elimination from disabling AS updates or reflections. Each process evaluates the same fixed-step animation sequence. Initial build cost and CPU metadata partitioning occur before warmup.

Correctness checks used Hello at 0, 1 and 3 seconds, each with stylized mirrors enabled and disabled. All 12 runs passed the GPU-to-CPU ray verification and raster/skinned geometry checks. The six paired 1280 x 720 captures matched exactly in all RGB channels, covering the character's materials, cutout details and the two mirror shading styles in these views. Logs and screenshots are in `build/ray-gather-validation/`. The Release build and all 17 CTest targets passed.

### Gather comparison results, 2026-11-30

The animated Hello showcase used the same GPU, resolution and warmup/sample counts as the earlier captures. Each row contains 1000 measured frames after 300 warmup frames. Run order was all/dynamic, dynamic/all, all/dynamic. Raw captures, logs and the mean/median/P95 summary are in `build/ray-gather-benchmark/`. Durations below are per-run means in GPU milliseconds.

| Repeat | Gather mode | Skinning | Gather | BLAS | AS total | Main | GPU total | GPU total P95 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | all | 1.857 | 1.466 | 0.302 | 1.781 | 0.721 | 6.019 | 6.570 |
| 1 | dynamic | 1.532 | 0.649 | 0.275 | 0.937 | 0.689 | 4.812 | 4.852 |
| 2 | all | 1.564 | 1.295 | 0.252 | 1.560 | 0.690 | 5.440 | 5.489 |
| 2 | dynamic | 1.565 | 0.649 | 0.279 | 0.941 | 0.688 | 4.845 | 4.930 |
| 3 | all | 1.557 | 1.291 | 0.255 | 1.559 | 0.689 | 5.431 | 5.476 |
| 3 | dynamic | 1.603 | 0.638 | 0.264 | 0.915 | 0.688 | 4.861 | 4.915 |

Across the equally sized runs, gather averages 1.351 ms for all triangles and 0.645 ms for dynamic triangles, a 52.2% reduction. AS total averages 1.633 versus 0.931 ms, a 43.0% reduction. The measured GPU total averages 5.630 versus 4.840 ms, a 14.0% reduction in this capture.

The first full-gather run also has higher skinning and main-pass durations, so the aggregate whole-frame difference includes variation outside the optimized stage. Repeat two has nearly identical skinning means, 1.564 versus 1.565 ms, with GPU total reduced by 0.595 ms, about 10.9%. Repeat three reduces GPU total by 0.569 ms, about 10.5%. These measurements support retaining dynamic gather as the default for this workload, while further runs would be needed for a hardware-independent performance claim.

BLAS work still covers the entire combined scene, so this result does not measure static/dynamic BLAS separation. Static geometry edits would require rebuilding or explicitly refreshing those records. The optimization currently relies on the existing immutable scene suffix contract.

## Static and dynamic BLAS comparison

Select `--ray-blas combined` or `--ray-blas split`. Splitting applies when the deformed scene has both dynamic and static triangles. Scenes with only one group retain a single BLAS and one TLAS instance. The combined path remains available as the reference.

The split showcase builds a static BLAS for 9224 scene triangles and an updatable BLAS for 10895 character triangles. Only the character BLAS is refitted each frame. TLAS has two identity-transform instances and still updates each frame. Both modes retain dynamic-only gather and the same materials, lighting, animation and reflection options.

In split mode, the acceleration-structure index buffer follows the partitioned gather metadata order. Combined mode keeps its original index order and returns primitive IDs directly, avoiding the mapping-buffer read. Triangle records retain their original indices. Each TLAS instance carries the start of its metadata range in `instanceCustomIndex`; candidate and committed ray hits combine that offset with the BLAS-local primitive ID to recover the original triangle ID. The fragment path, rough-reflection compute path, alpha acceptance and GPU verification all use this mapping. The custom index is limited to 24 bits, and the split build checks its offset against that limit. [Vulkan instance structure reference](https://docs.vulkan.org/refpages/latest/refpages/source/VkAccelerationStructureInstanceKHR.html)

Static BLAS builds omit ALLOW_UPDATE. Its temporary scratch allocation is released after the initial build completes. Dynamic BLAS and TLAS retain their own update scratch allocations. Existing skinning-to-gather, gather-to-AS, BLAS-to-TLAS and AS-to-shader dependencies are retained. Per-frame BLAS timing covers only the dynamic BLAS update in split mode.

```powershell
.\tools\benchmark-ray-reflections.ps1 -OutputDirectory build/ray-blas-benchmark-final-retry -CompareBlas
python tools/summarize-ray-timings.py 'build/ray-blas-benchmark-final-retry/reflections-*.csv' > build/ray-blas-benchmark-final-retry/summary.csv
```

The benchmark alternates combined/split execution order and enables reflections and dynamic gather in both modes. Use BLAS, TLAS, AS total, main-pass and GPU total intervals together to evaluate the tradeoff between update cost and traversal cost.

Correctness checks covered Hello at 0, 1 and 3 seconds with stylized mirrors on and off, plus the animated rough-reflection scene at one second. All seven paired 1280 x 720 captures matched exactly in every RGB channel. The 14 captured runs used Vulkan synchronization validation and CPU/GPU geometry and alpha-aware ray checks. A static-only scene requested split mode and correctly used one BLAS/instance. A split animated scene survived window resize and rebuilt two BLAS with two TLAS instances. All 16 validation runs completed without VUID, synchronization-hazard or validation-error messages. Their logs and images are in `build/ray-blas-validation/`. Release build and all 17 existing CTest targets passed.

After restoring direct primitive indexing for the combined reference, all 14 captured validation runs were repeated in `build/ray-blas-validation-final/`. All seven final image pairs remained exactly RGB-identical, and the CPU/GPU and synchronization checks passed. `build/ray-blas-benchmark/` contains an exploratory capture where both modes used the metadata mapping. The first final-version attempt in `build/ray-blas-benchmark-final/` was interrupted by window minimization and is excluded. Final comparisons use the complete retry in `build/ray-blas-benchmark-final-retry/`, whose combined reference skips that mapping-buffer read.

### BLAS comparison results, 2026-11-30

The final retry contains three complete runs per mode, each with 1000 measured frames after 300 warmup frames. Resolution is 1280 x 720 on the same RTX 4050 Laptop GPU. Hello animation advances at fixed steps, lighting is frozen and reflections remain enabled. Run order was combined/split, split/combined, combined/split. Values are per-run means in GPU milliseconds.

| Repeat | BLAS mode | Skinning | Gather | BLAS | TLAS | AS total | Main | GPU total | GPU total P95 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | combined | 1.530 | 0.659 | 0.258 | 0.0104 | 0.929 | 0.693 | 4.809 | 4.871 |
| 1 | split | 1.508 | 0.648 | 0.171 | 0.0107 | 0.832 | 0.724 | 4.717 | 4.787 |
| 2 | combined | 1.525 | 0.638 | 0.273 | 0.0105 | 0.924 | 0.691 | 4.795 | 4.869 |
| 2 | split | 1.593 | 0.641 | 0.170 | 0.0107 | 0.824 | 0.724 | 4.796 | 4.864 |
| 3 | combined | 1.676 | 0.680 | 0.257 | 0.0103 | 0.950 | 0.693 | 4.978 | 5.617 |
| 3 | split | 1.773 | 0.722 | 0.172 | 0.0112 | 0.907 | 0.723 | 5.070 | 5.649 |

Across equally sized runs, BLAS update averages 0.263 ms combined versus 0.171 ms split, a 35.0% reduction. AS total averages 0.934 versus 0.855 ms, an 8.5% reduction. Main-pass time increases from 0.692 to 0.724 ms, about 4.5%. That main-pass increase includes traversal through two instances and the split-only metadata lookup; this experiment does not isolate their individual costs.

GPU total averages 4.860 ms combined versus 4.861 ms split. The paired differences favor split by 0.092 ms in repeat one, are nearly equal in repeat two, and favor combined by 0.093 ms in repeat three. Skinning also drifts across the runs, particularly repeat three, so these captures do not establish a stable whole-frame benefit from splitting.

Combined BLAS remains the default. Split mode is retained as an explicit `--ray-blas split` experiment, with correctness checks and a reproducible comparison harness. The dynamic-only gather optimization remains enabled by default in both modes. A larger static workload or better control of GPU clocks could change the tradeoff, but neither is demonstrated by this capture. All 6000 final samples passed CSV validation, and all 17 CTest targets passed after the final code changes.

## Triangle buffer memory placement

`--ray-triangle-memory host|device` selects the memory policy of the shared triangle buffer. Host requests HOST_VISIBLE | HOST_COHERENT and retains direct initialization and verification mapping. Device requests DEVICE_LOCAL, adds transfer-source/destination usage and initializes through a temporary coherent staging buffer. The staging allocation survives until the copy submission completes. Descriptor ranges, triangle layout, gather work, acceleration-structure flags and shading inputs are identical.

For dynamic verification, device mode allocates a coherent transfer-destination readback buffer. After the completed frame, a shader/transfer-write to transfer-read dependency precedes the triangle copy, followed by a transfer-write to host-read dependency. The existing verification then compares the copied records with completed skinned vertices. These copies and queue waits are diagnostic work and do not run during benchmark captures. Initialization copies occur before warmup. The path uses the existing graphics queue and submission helper. [Vulkan synchronization examples](https://docs.vulkan.org/guide/latest/synchronization_examples.html)

Only the triangle buffer's placement changes. The skinned vertex source, gather metadata, indices and other allocations retain their existing memory policy. Each build prints the selected triangle memory type, heap, property flags and byte count. Use those logs to distinguish requested properties from the actual chosen type, especially on systems whose device-local memory is also host-visible.

```powershell
.\tools\benchmark-ray-reflections.ps1 -OutputDirectory build/ray-triangle-memory-benchmark -CompareTriangleMemory
python tools/summarize-ray-timings.py 'build/ray-triangle-memory-benchmark/reflections-*.csv' > build/ray-triangle-memory-benchmark/summary.csv
```

The comparison fixes combined BLAS, dynamic gather and enabled reflections, alternating host/device order between repeats. Older benchmark modes explicitly request host triangle memory so their earlier comparisons remain reproducible. CSV metadata includes `triangleMemory`, and the corresponding process log records the actual allocation properties.

Correctness validation compared host and device paths at Hello times 0, 1 and 3 seconds with stylized mirrors on and off, plus the animated rough-reflection scene at one second. All seven paired 1280 x 720 captures were exactly RGB-identical. All 14 captured runs passed CPU/GPU geometry, alpha-aware ray and Vulkan synchronization checks. Logs and images are in `build/ray-triangle-memory-validation/`. The Release build and all 17 CTest targets passed.

On this RTX 4050 Laptop GPU, the host triangle allocation selects memory type 2, heap 1, flags 6, corresponding to HOST_VISIBLE | HOST_COHERENT. Device selects memory type 1, heap 0, flags 1, corresponding to DEVICE_LOCAL. Both allocate 3219040 triangle bytes. The selected memory types are therefore distinct in this experiment.

Additional device-path validation covered a static-only ray scene and an animated split-BLAS scene resized from 641 x 361 to 801 x 451. Both passed synchronization and ray checks, including geometry readback after reconstruction. The complete 16-run validation set contains no VUID, synchronization-hazard or validation-error messages.

### Triangle memory results, 2026-12-01

All six runs completed with 1000 measured frames after 300 warmup frames. Resolution is 1280 x 720 on the RTX 4050 Laptop GPU, with combined BLAS, dynamic gather, fixed-step Hello playback, frozen lighting and enabled stylized reflections. Order was host/device, device/host, host/device. Values below are per-run GPU means in milliseconds.

| Repeat | Triangle memory | Skinning | Gather | BLAS | AS total | Main | GPU total | GPU total P95 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | host | 1.533 | 0.652 | 0.265 | 0.930 | 0.694 | 4.808 | 5.000 |
| 1 | device | 1.602 | 0.038 | 0.111 | 0.162 | 0.674 | 4.097 | 4.267 |
| 2 | host | 1.600 | 0.676 | 0.272 | 0.960 | 0.696 | 4.913 | 5.243 |
| 2 | device | 1.620 | 0.037 | 0.112 | 0.162 | 0.674 | 4.113 | 4.296 |
| 3 | host | 1.573 | 0.639 | 0.273 | 0.925 | 0.693 | 4.846 | 5.032 |
| 3 | device | 1.626 | 0.039 | 0.111 | 0.163 | 0.675 | 4.121 | 4.302 |

Across equally sized runs, gather averages 0.656 ms host versus 0.038 ms device, a 94.2% reduction. BLAS update averages 0.270 versus 0.111 ms, a 58.8% reduction. AS total averages 0.939 versus 0.162 ms, an 82.7% reduction. Main pass averages 0.694 versus 0.675 ms. GPU total averages 4.856 versus 4.110 ms, a reduction of 0.745 ms, or 15.4% for this measured workload.

Every paired run improves GPU total, with reductions of 0.711, 0.800 and 0.725 ms. Skinning varies across the runs even though its implementation and source buffer are unchanged, so the precise percentage remains sensitive to runtime conditions. This experiment establishes the effect of the triangle allocation's placement in this scene; it does not isolate individual cache, bandwidth or interconnect mechanisms. Initial allocation, staging upload and diagnostic readback costs are outside the measured steady-state intervals.

The application's default triangle memory policy is now device. `--ray-triangle-memory host` retains the previous path for comparison. Combined BLAS and dynamic gather remain the other defaults. All 6000 samples passed CSV validation; raw captures, process logs, arguments and the mean/median/P95 summary are in `build/ray-triangle-memory-benchmark/`.

A final 10-sample smoke run without an explicit memory-policy argument confirmed `triangleMemory=device`, memory type 1 and heap 0 through the normal application entry point. Its CSV and log are in `build/ray-triangle-memory-validation/default-device.*`.

## Skinning output memory placement

`--skinning-output-memory host|device` selects the animated vertex output allocation. The packet contains packed 60-byte vertices followed by the previous-position float4 tail. Both modes preserve that layout and all offsets. Device mode adds transfer-source/destination usage, stages the initial vertex prefix into device-local memory and reads the full packet back only for verification. Skinning initializes the previous-position tail before subsequent passes consume it. Input vertices, morph/adjacency data, bone matrices and the skinning shader remain unchanged.

The synchronous `Buffer::CopyTo` operation handles initialization and diagnostic copies on the existing graphics queue. It validates the copy range and device, supplies dependencies before and after the transfer, waits for completion and releases its temporary command pool. The existing device-local triangle path reuses the same operation. Normal benchmark frames execute no diagnostic copies or copy-related queue waits. Host mode retains its direct initialization and readback path.

```powershell
.\tools\benchmark-ray-reflections.ps1 -OutputDirectory build/skinning-output-memory-benchmark -CompareSkinningMemory
python tools/summarize-ray-timings.py 'build/skinning-output-memory-benchmark/reflections-*.csv' > build/skinning-output-memory-benchmark/summary.csv
```

Both modes use device-local triangle memory, combined BLAS, dynamic gather and enabled reflections. Order alternates host/device between repeats. Metadata records `skinningMemory`; initialization logs record actual memory type, heap, flags and output bytes. The ray timing CSV now appends `prepass_ms`, allowing comparison of vertex consumers as well as skinning. The summary tool accepts older captures without that column and leaves those statistics blank. Older benchmark modes explicitly select host skinning output to preserve their earlier configurations.

Validation at Hello times 0, 1 and 3 seconds with stylized mirrors on/off, plus an animated rough-reflection pair, produced seven exactly RGB-identical pairs at 1280 x 720. All 14 runs passed CPU/GPU geometry, alpha-aware ray and synchronization checks. Three additional device-output runs covered playback controls and discontinuities, previous-position/motion reconstruction, linear skinning with transformed normals, split-BLAS resize and an ordinary raster animation scene. Tested motion reconstruction errors stayed below 0.002 pixels. All 17 GPU validation runs and all 17 existing CTest targets passed. Logs and images are in `build/skinning-output-memory-validation/`.

On the tested RTX 4050 Laptop GPU, both output packets occupy 1048648 bytes. Host selects memory type 2, heap 1, flags 6 (HOST_VISIBLE | HOST_COHERENT); device selects memory type 1, heap 0, flags 1 (DEVICE_LOCAL). Both policies therefore use different physical memory types in this capture.

### Skinning output results, 2026-12-01

Three complete paired repeats contribute 6000 measured frames, with 1000 measured frames after 300 warmup frames per process. Resolution is 1280 x 720 on the RTX 4050 Laptop GPU. Both configurations use device-local triangles, combined BLAS, dynamic gather, fixed-step Hello animation and frozen lighting. Only the skinning output policy differs. Values are GPU milliseconds, with means per run except the P95 column.

| Repeat | Output memory | Skinning | Gather | Prepass | AS total | Main | GPU total | GPU total P95 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | host | 1.833 | 0.0560 | 0.1599 | 0.1830 | 0.6828 | 4.399 | 4.437 |
| 1 | device | 1.060 | 0.0223 | 0.1173 | 0.1490 | 0.6823 | 3.478 | 3.507 |
| 2 | host | 1.840 | 0.0558 | 0.1588 | 0.1841 | 0.6740 | 4.396 | 4.432 |
| 2 | device | 0.903 | 0.0219 | 0.1162 | 0.1455 | 0.6819 | 3.315 | 3.351 |
| 3 retry | host | 1.869 | 0.0583 | 0.1606 | 0.1856 | 0.6715 | 4.428 | 4.555 |
| 3 retry | device | 0.896 | 0.0217 | 0.1159 | 0.1450 | 0.6750 | 3.300 | 3.358 |

Across equally sized runs, skinning averages 1.847 ms host versus 0.953 ms device, a 48.4% reduction. Gather averages 0.0567 versus 0.0220 ms, a 61.2% reduction, and prepass averages 0.1598 versus 0.1165 ms, a 27.1% reduction. GPU total averages 4.408 versus 3.364 ms, a reduction of 1.044 ms or 23.7% for this workload. Main-pass means are close, 0.6761 versus 0.6797 ms.

All three pairs improve GPU total, by 0.921, 1.081 and 1.128 ms. The first device run has higher skinning time than the other device runs, so uncontrolled clocks/runtime conditions still affect the precise percentage. Initialization copies, allocation and diagnostic readback are outside the measured steady-state GPU intervals. The experiment measures output placement and its downstream effects; input and matrix buffers retain their previous placement.

The original third host run was interrupted by window minimization and is excluded. The first two complete pairs are in `build/skinning-output-memory-benchmark/`. The replacement third pair is in `build/skinning-output-memory-benchmark-repeat3/`, with local repeat number 1. The combined `summary.csv` in the original directory uses exactly these six complete captures. To regenerate that summary while excluding the interrupted file:

```powershell
$captures = @(
    'build/skinning-output-memory-benchmark/reflections-host-1.csv',
    'build/skinning-output-memory-benchmark/reflections-device-1.csv',
    'build/skinning-output-memory-benchmark/reflections-host-2.csv',
    'build/skinning-output-memory-benchmark/reflections-device-2.csv',
    'build/skinning-output-memory-benchmark-repeat3/reflections-*.csv'
)
python tools/summarize-ray-timings.py @captures > build/skinning-output-memory-benchmark/summary.csv
```

The application now defaults to device-local skinning output for animated scenes. `--skinning-output-memory host` retains the reference path. Static vertex buffers retain their previous allocation policy. Both policies passed the image, geometry, previous-position, motion and synchronization checks described above.

A final 10-sample run through the normal entry point, without either memory-policy argument, confirmed both `skinningMemory=device` and `triangleMemory=device`. The appended prepass column and sample counts passed CSV validation. Its files are `build/skinning-output-memory-validation/default-device.*`.

## Original skinning input memory placement

`--skinning-input-memory host|device` selects the immutable binding-0 input buffer. Its 96-byte records contain base position and normal, joints, weights, morph metadata and surface-adjacency references. All records are finalized before the buffer is created. Device mode uploads them once through the existing staging-copy operation. CPU records remain available for reference evaluation and draw ordering. The descriptor layout, shader and record offsets are preserved.

This comparison varies the original input buffer. Pose matrices/morph weights and the delta/adjacency buffer use their existing host-visible allocations. Both configurations use device-local skinning output, device-local triangles, combined BLAS, dynamic gather and enabled reflections. The input buffer has no per-frame uploads or diagnostic readbacks. Startup staging work is outside the measured intervals.

```powershell
.\tools\benchmark-ray-reflections.ps1 -OutputDirectory build/skinning-input-memory-benchmark-retry -CompareSkinningInputMemory
python tools/summarize-ray-timings.py 'build/skinning-input-memory-benchmark-retry/reflections-*.csv' > build/skinning-input-memory-benchmark-retry/summary.csv
```

The harness alternates host/device order between repeats. Metadata includes `skinningInputMemory`, and logs include the actual memory type, heap, flags and byte count. Other comparison modes explicitly request host input, preserving their earlier baseline configurations.

Correctness validation used Hello at 0, 1 and 3 seconds with stylized mirrors enabled/disabled, plus an animated rough-reflection pair. All seven 1280 x 720 image pairs were exactly RGB-identical. All 14 captured runs passed CPU/GPU geometry, alpha-aware ray and Vulkan synchronization checks. Three additional device-input runs exercised playback discontinuities and motion reconstruction, linear skinning with transformed normals, split-BLAS resize, and ordinary raster animation. Motion reconstruction errors stayed below 0.002 pixels. All 17 GPU validation runs and all 17 existing CTest targets passed. Logs and images are in `build/skinning-input-memory-validation/`.

The mirror showcase's original input buffer occupies 1324608 bytes. Host selects memory type 2, heap 1, flags 6 (HOST_VISIBLE | HOST_COHERENT). Device selects memory type 1, heap 0, flags 1 (DEVICE_LOCAL). These are distinct memory types on the tested RTX 4050 Laptop GPU.

### Original input results, 2026-12-01

The complete retry contains three host/device pairs, each with 1000 measured frames after 300 warmup frames. All use 1280 x 720, device-local output and triangles, combined BLAS, dynamic gather, fixed-step Hello animation and frozen lighting. Order was host/device, device/host, host/device. Durations are per-run GPU means in milliseconds, except P95.

| Repeat | Original input | Skinning | Gather | Prepass | AS total | Main | GPU total | GPU total P95 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | host | 0.966 | 0.0219 | 0.1171 | 0.1468 | 0.6816 | 3.381 | 3.546 |
| 1 | device | 0.775 | 0.0212 | 0.1168 | 0.1464 | 0.6754 | 3.182 | 3.320 |
| 2 | host | 0.933 | 0.0217 | 0.1165 | 0.1450 | 0.6754 | 3.339 | 3.420 |
| 2 | device | 0.766 | 0.0217 | 0.1167 | 0.1457 | 0.6749 | 3.171 | 3.281 |
| 3 | host | 0.938 | 0.0215 | 0.1166 | 0.1448 | 0.6751 | 3.344 | 3.423 |
| 3 | device | 0.756 | 0.0217 | 0.1161 | 0.1457 | 0.6751 | 3.162 | 3.227 |

Across equally sized captures, skinning averages 0.946 ms host versus 0.766 ms device, a 19.0% reduction. GPU total averages 3.354 versus 3.172 ms, a reduction of 0.183 ms or 5.4% for this workload. Paired total reductions are 0.199, 0.167 and 0.182 ms. Gather and prepass means are close across modes, consistent with the effect being concentrated in skinning. GPU clocks and runtime conditions remain uncontrolled, so the precise percentage is specific to these captures.

All 6000 samples in `build/skinning-input-memory-benchmark-retry/` passed CSV validation. Its `summary.csv` contains per-run mean, median and P95 metrics. The earlier attempt in `build/skinning-input-memory-benchmark/` was interrupted by window minimization during the first device run and is excluded entirely.

The application now defaults to device-local original skinning input. `--skinning-input-memory host` retains the reference path. This step migrates binding 0 only. The next read-only data candidate, the delta/adjacency buffer, remains a separate experiment. Startup staging time is outside the measured steady-state intervals.

A final 10-sample run without memory-policy arguments confirmed device-local input, output and triangles through the normal entry point. Input selected type 1, heap 0, flags 1, and CSV validation passed. Its files are `build/skinning-input-memory-validation/default-device.*`.

## Morph and normal-adjacency memory placement

`--skinning-delta-memory host|device` selects the immutable binding-2 buffer. Its 32-byte records store morph position/normal deltas and packed triangle-adjacency references used by the surface-normal pass. Device mode stages the completed array once into device-local memory. CPU reference evaluation retains its original arrays. Descriptor bindings, record offsets, shader arithmetic and the four-storage-buffer layout are preserved.

The comparison uses device-local original input, skinning output and triangles, combined BLAS, dynamic gather and enabled reflections. The pose/morph-weight buffer uses its existing host-visible allocation. Startup copies are outside the measured GPU intervals. Metadata includes `skinningDeltaMemory`, and each process logs the actual type, heap, flags and byte count. Earlier benchmark modes explicitly select host delta data to retain their baseline configuration.

```powershell
.\tools\benchmark-ray-reflections.ps1 -OutputDirectory build/skinning-delta-memory-benchmark -CompareSkinningDeltaMemory
python tools/summarize-ray-timings.py 'build/skinning-delta-memory-benchmark/reflections-*.csv' > build/skinning-delta-memory-benchmark/summary.csv
```

CPU rig inspection reports zero animated morph-weight change for the character's Hello clip. Morph validation therefore also uses the repository's `animation-validation/rig.gltf` fixture. Its `joint-and-morph` clip has a morph-weight delta of one and includes a sparse morph accessor, providing nonzero shape deformation independently of the character benchmark. The performance workload remains the Hello mirror showcase.

Validation paired host/device captures for Hello at 1 and 3 seconds with stylized mirrors on/off, rough reflections, and the morph fixture at 0.25 and 0.75 seconds. All seven 1280 x 720 pairs were exactly RGB-identical. Additional checks covered playback controls, linear skinning with transformed normals, split-BLAS resize, and continuous morph animation in the ordinary raster path. The default raster camera initially produced no visible deformed samples for the tiny fixture; a camera facing the triangle produced 19–22 samples per valid-history frame with error below 0.002 pixels.

The fixture also contains nonzero morph normal deltas. A further host/device pair at weight 0.5 used `--skinning-normals transformed`, directly validating those normal deltas without the surface-normal pass overwriting the result. That 641 x 361 pair was exactly RGB-identical and passed CPU/GPU position, normal and previous-position checks. In total, all 20 GPU validation runs passed synchronization checks, and all 17 existing CTest targets passed. Logs and images are in `build/skinning-delta-memory-validation/`.

The character's delta/adjacency allocation occupies 3690208 bytes. Host selects type 2, heap 1, flags 6 (HOST_VISIBLE | HOST_COHERENT), and device selects type 1, heap 0, flags 1 (DEVICE_LOCAL) on the tested RTX 4050 Laptop GPU.

### Delta/adjacency results, 2026-12-01

Each row contains 1000 measured frames after 300 warmup frames, at 1280 x 720. Input, output and triangles are device-local; BLAS is combined and gather is dynamic-only. Hello advances with fixed steps and lighting is frozen. Order was host/device, device/host, host/device. Values are per-run GPU means in milliseconds, except P95.

| Repeat | Delta memory | Skinning | Gather | Prepass | AS total | Main | GPU total | GPU total P95 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | host | 0.738 | 0.0224 | 0.1159 | 0.1488 | 0.6811 | 3.149 | 3.178 |
| 1 | device | 0.0612 | 0.0214 | 0.1166 | 0.1452 | 0.6792 | 2.477 | 2.550 |
| 2 | host | 0.753 | 0.0213 | 0.1164 | 0.1450 | 0.6756 | 3.158 | 3.191 |
| 2 | device | 0.0616 | 0.0218 | 0.1184 | 0.1482 | 0.6934 | 2.521 | 2.807 |
| 3 | host | 0.743 | 0.0213 | 0.1162 | 0.1459 | 0.6750 | 3.148 | 3.179 |
| 3 | device | 0.0614 | 0.0215 | 0.1176 | 0.1467 | 0.6804 | 2.485 | 2.625 |

Across equally sized runs, skinning averages 0.745 ms host versus 0.0614 ms device, a 91.8% reduction. GPU total averages 3.152 versus 2.494 ms, a reduction of 0.658 ms or 20.9% for this workload. Paired total reductions are 0.672, 0.637 and 0.663 ms. Gather, prepass and main-pass changes are much smaller than the skinning reduction. Device repeat two has higher main-pass time and total P95, illustrating residual runtime variation.

This experiment measures placement of the shared morph/adjacency array. It does not separate morph-read cost from adjacency-read cost or isolate individual cache/interconnect mechanisms. The performance scene's Hello morph weights have no animated change; separate nonzero-morph validation establishes correctness. Initial staging and diagnostic copies are outside the measured steady-state intervals. Raw data, logs, arguments and the validated 6000-sample summary are in `build/skinning-delta-memory-benchmark/`.

The application's default delta/adjacency policy is now device-local. `--skinning-delta-memory host` retains the reference path. Pose matrices and morph weights use their existing per-frame upload path.

A final 10-sample run without memory-policy arguments confirmed device-local delta, input, output and triangle buffers through the normal entry point. Delta selected memory type 1, heap 0, flags 1; CSV sample validation passed. Its files are `build/skinning-delta-memory-validation/default-device.*`.

## Complete GPU frame profile

The next capture exports the existing SSAO, blur, resolve, temporal, Hi-Z, culling and shadow timings along with 14 top-level start/end intervals and active flags. Schema 2 retains earlier scalar-column ordering. The plotting tool computes per-frame coverage unions and overlaps, counting AS children through their parent. Earlier captures remain supported by the scalar summarizer.

The animated Hello mirror baseline averages 2.516 ms over three runs and 3000 measured frames. The AO chain averages 1.423 ms, or 56.6% of that interval; main averages 0.692 ms. AO temporal blending is disabled, but its compute/history-copy region still averages 0.397 ms. These measurements make AO the next candidate for a controlled pass-bypass comparison.

The [full profile, figure and archived data](data/frame-profile/README.md) record interval boundaries, enabled stages, per-run statistics and coverage caveats. Active intervals leave 0.000227 ms uncovered on average, with no resolved overlap in this dataset. Dependency waits can lie within those active intervals.

## AO chain isolation, 2026-12-01

The three-mode comparison holds Ray Query reflections and all device-local buffer policies fixed. Each mode has three runs of 1000 measured frames after 300 warmup frames, with the mode order rotated each round. Mean GPU total is 2.5163 ms with AO, 1.0517 ms with only geometry prepass, and 0.9356 ms with both disabled. The four AO regions sum to 1.4297 ms. AS update stays approximately 0.1472 ms across modes.

Prepass-only and off captures are exactly RGB-identical at a fixed Hello pose. AO on changes 45000 pixels with maximum channel difference 21, so disabling AO represents a quality tradeoff. The next candidate is removing unnecessary temporal compute/history-copy work while temporal blending is disabled, with equivalent-image and history-state validation. That region currently averages 0.4240 ms.

The [AO comparison report and archived 9000-frame dataset](data/ao-chain/README.md) include per-run statistics, phase plots, arguments, validation images and synchronization logs. All three validation runs and 17 Release CTest targets passed. Total differences also include changes in other phase intervals and runtime variation.

## Temporal AO disabled-path optimization, 2026-12-01

With temporal blending off, ordinary rendering now copies resolved R32F AO into the stable output image instead of dispatching temporal compute and copying two RGBA32F history images. History previews and CPU diagnostics retain their metadata path. Disabled frames invalidate history, and switching paths waits for the previous submission and refreshes command buffers.

Three runs per version, totaling 6000 measured frames, reduce mean temporal-region time from 0.4145 to 0.0169 ms and mean GPU total from 2.5153 to 2.1302 ms (15.3%). The optimized first run has elevated tail latency, and pooled P95 increases slightly from 2.5766 to 2.5921 ms. Version order was sequential and clocks were unlocked. This result supports a mean improvement in this workload.

Nine baseline/optimized image pairs are exactly RGB-identical: full-resolution and odd-sized half-resolution AO, a temporal switch cycle, and six animated frames with varying sampling. Diagnostic history reset, disabled history preview, AO resource rebuilding and resize runs pass synchronization validation. Release build and all 17 CTest targets pass. See the [implementation analysis, validation evidence and archived timings](data/temporal-bypass/README.md).

## Shared-tile AO blur, 2026-12-01

AO blur now loads a 12 x 12 halo footprint per 8 x 8 output group into 4608 bytes of shared memory, reusing normal normalization, view-position reconstruction and source image reads. The 5 x 5 filter, weight formulas and tap accumulation order remain unchanged. All invocations reach the shared-memory barrier before edge/background returns, including odd-sized half-resolution workgroups.

Three interleaved pairs of 1000 measured frames/version reduce mean blur from 0.4020 to 0.3037 ms (24.4%) and mean GPU total from 2.1337 to 2.0545 ms (3.7%). Pooled P95 is essentially unchanged (2.2779 versus 2.2792 ms), and the third pair shows substantial variation. Earlier sequential exploratory captures are retained separately in the [report and 12000-frame dataset](data/ao-blur-tile/README.md).

Twenty-three of 24 animated image pairs are exactly RGB-identical. One half-resolution frame has one pixel differ by one 8-bit level. Optimized full/half CPU-reference samples have maximum blur error 1.79e-7. Full/half, depth-weight mode and temporal-enabled validation runs pass synchronization checks, shader compilation succeeds, and all 17 Release CTest targets pass.

## SSAO zero-contribution rejection, 2026-12-01

SSAO now rejects samples that cannot pass the existing surface-depth occlusion test before computing tangent-plane rejection and distance attenuation. Sampling locations, counts and contributing-sample order remain unchanged. ScenePrepass verification also gains a sparse independent CPU reference for raw SSAO, including submitted sampling phases and half-resolution guides, with explicit projection-boundary skips.

Three paired runs per version reduce mean SSAO from 0.5888 to 0.5775 ms (1.9%). Whole-frame mean changes from 1.9882 to 1.9809 ms (0.37%), with the first optimized total slower; P95 increases from 2.0170 to 2.0444 ms. This is a small phase improvement, without evidence of a stable whole-frame or tail-latency gain. [The 6000-frame report](data/ssao-early-reject/README.md) includes all results and limitations.

All 36 animated image pairs are exactly RGB-identical across fixed/varying sampling, full/half AO, 1/64 sample limits and temporal AO enabled. Raw SSAO CPU reference runs pass with maximum observed error approximately 1.2e-7 for full resolution and zero for half resolution. Synchronization validation, Release build and all 17 CTest targets pass.
