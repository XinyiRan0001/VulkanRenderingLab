# Full GPU frame profile

Three Release runs of the animated Hello mirror showcase on NVIDIA GeForce RTX 4050 Laptop GPU, driverRaw 2559803392, at 1280 x 720. Each run warms up for 300 frames and records 1000 completed frames. Skinning input, output, delta/adjacency and triangle buffers are device-local. BLAS is combined, gather is dynamic-only, reflection shading is stylized, and the light is frozen. Animation advances at fixed 1/60-second steps.

AO uses mode 7, full resolution and 32 samples. Temporal blending is disabled. The temporal compute/history-copy pass still executes in this configuration. Shadow mode is 3. Main includes ordinary shading, inline mirror Ray Query, skybox and the playback overlay. The three standalone rough-reflection stages, Hi-Z and culling are inactive in this workload.

![GPU phase durations and representative frame intervals](profile.png)

[SVG figure](profile.svg), [scalar summaries](summary.csv), [phase summaries](profile-stages.csv), [coverage accounting](profile-accounting.csv).

## Reproduce

Run from the repository root after a Release build. Plot generation requires Python and Matplotlib. These figures were generated with Matplotlib 3.9.2.

```powershell
.\tools\benchmark-ray-reflections.ps1 -OutputDirectory build/gpu-frame-profile -FrameProfile
python tools/summarize-ray-timings.py 'build/gpu-frame-profile/reflections-*.csv'
python tools/plot-gpu-frame.py 'docs/benchmarks/data/frame-profile/reflections-*.csv' --output-prefix build/reproduced-frame-profile
```

Raw captures retain their original bytes and line endings. `manifest.csv` records original local paths, sample counts and SHA-256 checksums. Argument records and process logs have normalized trailing whitespace and line endings. Summary paths refer to the archived captures. All 3000 frames passed completeness, finite-value, frame-sequence and interval-bound checks. The capture base commit is `1d63024`; the schema-2 export changes accompany this dataset.

## Interval definitions

`total_ms` spans query 18 at top-of-pipe before skinning through query 3 at bottom-of-pipe after main. Existing scalar columns remain in their original order. Schema 2 appends SSAO, blur, resolve, temporal, Hi-Z, culling and shadow durations, then start/end offsets and an active flag for every top-level region. Offsets are GPU milliseconds from query 18. No new GPU timestamp queries were added.

| Region | Start / end query |
| --- | --- |
| Skinning | 18 / 19 |
| AS update | 20 / 21 |
| Geometry prepass | 8 / 9 |
| Rough reflection trace | 22 / 23 |
| Rough reflection temporal | 26 / 27 |
| Rough reflection spatial | 24 / 25 |
| SSAO | 10 / 11 |
| AO blur | 12 / 13 |
| AO resolve | 14 / 15 |
| AO temporal / history copy | 16 / 17 |
| Hi-Z | 6 / 7 |
| Culling / inspector | 4 / 5 |
| Shadow map | 0 / 1 |
| Main | 2 / 3 |

Active means that the command region was scheduled. Feature settings are separate from this flag, so AO temporal remains active with blending disabled. Legacy Hi-Z/culling scalar brackets may contain timestamp overhead when their passes are inactive; phase plots and coverage accounting use active flags. Full-resolution AO resolve still dispatches, and its label describes the resolve operation in this configuration.

AS gather, BLAS and TLAS are nested within the AS update interval and are shown separately in the figure footer. They are counted through the parent AS interval in coverage accounting. The prepass scalar now follows the actual recording condition, including the rough-reflection geometry prepass when AO is disabled.

Top/bottom-of-pipe intervals include dependencies and can overlap. The plot computes the union of active intervals per frame. Uncovered time is total minus that union, overlap is summed phase duration minus the union, and signed residual is total minus summed phase duration. Thus residual equals uncovered minus overlap. The representative timeline is the actual frame closest to the pooled median total. Error bars on the phase chart show the standard deviation of the three run means.

Uncovered intervals may contain timestamp overhead, setup or dependencies. Covered intervals can also include waits. These quantities describe interval coverage and cannot establish hardware utilization or isolate synchronization cost. CPU work, acquire, presentation and query-pool reset precede or fall outside this measured interval. Diagnostic readbacks are disabled during these captures.

## Results

| Run | Mean GPU total | Median | P95 |
| --- | --- | --- | --- |
| 1 | 2.583 ms | 2.476 ms | 3.175 ms |
| 2 | 2.497 ms | 2.466 ms | 2.563 ms |
| 3 | 2.467 ms | 2.467 ms | 2.477 ms |
| All 3000 frames | 2.516 ms | 2.469 ms | 2.911 ms |

| Active phase | Mean duration |
| --- | --- |
| Main | 0.6921 ms |
| SSAO | 0.5985 ms |
| AO blur | 0.4070 ms |
| AO temporal / history copy | 0.3967 ms |
| AS update | 0.1500 ms |
| Geometry prepass | 0.1188 ms |
| Shadow map | 0.0698 ms |
| Skinning | 0.0617 ms |
| AO resolve | 0.0207 ms |

The AO chain, comprising SSAO, blur, resolve and temporal/history copy, totals 1.4229 ms in mean intervals, or 56.6% of the mean measured total. Main is 27.5%. These proportions identify candidates for controlled experiments; main combines multiple shading operations, including inline reflection traversal.

Active intervals cover 2.515332 ms on average. Mean uncovered time is 0.000227 ms, and no interval overlap is resolved in these captures. The negligible residual does not imply negligible synchronization overhead, which can lie inside the named intervals. Run one has higher mean/P95 than the other runs. GPU clocks and other runtime conditions were uncontrolled.

The next controlled comparison should target the AO chain, especially the temporal/history-copy work still present with blending disabled. The profile alone does not establish the savings from bypassing a pass; that requires a matched timing and image comparison.

## Validation

Release build and all 17 existing CTest targets passed. Short schema-2 runs covered current defaults, AO disabled, and rough reflections with AO disabled. Their enabled flags and interval bounds passed plotting validation. Rough reflections correctly retain a measured geometry prepass with AO disabled. Synthetic checks exercised overlapping, nested, inactive and uncovered intervals, including a negative signed residual. The scalar summarizer still accepts the earlier archived CSV schema and leaves newly unavailable statistics blank.
