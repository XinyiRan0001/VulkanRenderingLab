# Temporal AO off-path optimization, 2026-12-01

Temporal blending disabled previously still dispatched temporal compute and copied two RGBA32F history images. The normal off path now copies the resolved R32F AO image into the existing output image. Output descriptors remain stable. Transfer barriers restore both images to shader-read layout. History is invalid while disabled, and enabling starts with current AO before subsequent frames can accumulate.

CPU verification and history status/weight previews retain the complete compute/metadata path, including while blending is disabled. Temporal and history-view changes wait for the previous submission and refresh recorded command buffers. The `temporal_ms` region remains active and measures the off-path copy in ordinary disabled captures. It is not a zero-duration bypass. No shader, AO sampling, resolution or quality default changes accompany this optimization.

## Performance

Release build, RTX 4050 Laptop GPU, driverRaw 2559803392, 1280 x 720, animated Hello mirror showcase. All four memory policies are device-local, combined BLAS, dynamic gather, stylized Ray Query reflections on. Full-resolution AO uses 32 fixed samples with temporal blending off. Light is frozen and animation advances at fixed 1/60-second steps. Each run warms up for 300 frames, then records 1000 completed frames. All three baseline runs precede all three optimized runs. GPU clocks were not locked.

| Version / run | Mean GPU total | Median | P95 | Mean temporal region |
| --- | --- | --- | --- | --- |
| Before 1 | 2.4972 ms | 2.4809 ms | 2.5681 ms | 0.4040 ms |
| Before 2 | 2.5262 ms | 2.4995 ms | 2.5871 ms | 0.4173 ms |
| Before 3 | 2.5225 ms | 2.5520 ms | 2.5711 ms | 0.4223 ms |
| After 1 | 2.2269 ms | 2.0773 ms | 2.8673 ms | 0.0173 ms |
| After 2 | 2.0826 ms | 2.0763 ms | 2.1063 ms | 0.0170 ms |
| After 3 | 2.0811 ms | 2.0760 ms | 2.1074 ms | 0.0163 ms |
| Before, pooled 3000 | 2.5153 ms | 2.4873 ms | 2.5766 ms | 0.4145 ms |
| After, pooled 3000 | 2.1302 ms | 2.0765 ms | 2.5921 ms | 0.0169 ms |

Mean total falls by 0.3851 ms (15.3%), and the temporal region falls by 0.3977 ms (95.9%). Other phases vary, so the whole-frame gain differs from the temporal-region reduction. The optimized first run has elevated tail latency. Pooled P95 is slightly higher than baseline, so these captures establish a mean/median improvement, not a tail-latency improvement. Sequential version order, unlocked clocks and one laptop workload limit generalization.

[Comparison CSV](comparison.csv), [baseline profile](before/profile.png), [optimized profile](after/profile.png). Both directories include raw captures, scalar/stage summaries, coverage accounting, SVG plots, logs and argument records. Interval semantics follow the [frame profile](../frame-profile/README.md): measured regions include waits, and CPU/acquire/present time is outside GPU total.

## Validation

Release build and all 17 CTest targets passed. Validation-layer runs set `VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation` and `VK_LAYER_VALIDATE_SYNC=1`. Logs contain no VUID, synchronization hazard or application error.

- Full-resolution 1280 x 720, half-resolution AO at 641 x 361, and a temporal on/off/on cycle produce exactly RGB-identical baseline/optimized images at the fixed Hello pose of one second.
- Six consecutive animated Hello frames with varying AO sampling also match exactly, including changing poses and sampling phases. Together these are nine matched image pairs in [image-comparison.csv](image-comparison.csv).
- An additional optimized temporal cycle with `--verify-ray-query` exercises the diagnostic path. CPU temporal verification reports history invalid on both off frames and the first re-enabled frame, then valid history with accepted samples on following frames. Its CPU/GPU error is zero for this static-pose test.
- Optimized history-status display with temporal off, full/half/full AO resource rebuilding, and window resizing all complete without validation errors.

Images and normalized logs are in [validation](validation/after-full.png). Timing runs have no verification readbacks. The fixed-pose image matches and six animated frames do not establish equivalence for every possible scene.

## Reproduction and provenance

The parent commit is `1d63024`, with the full-frame profiling changes already present in both binaries. The baseline executable was saved before rebuilding the temporal optimization. Baseline capture patches were recorded while source editing was in progress, so they are not an exact reconstruction of that already-built binary. [Binary SHA-256 records](binary-checksums.txt) identify both local executables. Executables are kept under ignored `build/`, not archived here. [manifest.csv](manifest.csv) preserves raw CSV checksums and source paths. Logs and argument files normalize line endings and trailing whitespace.

Before changing the temporal implementation, run the first command. Rebuild after changing it, then run the second. Keep benchmark windows visible and at a fixed size. Plotting requires Python and Matplotlib.

```powershell
.\tools\benchmark-ray-reflections.ps1 -OutputDirectory build/temporal-bypass-before -FrameProfile
cmake --build build --config Release -j 6
.\tools\benchmark-ray-reflections.ps1 -OutputDirectory build/temporal-bypass-after -FrameProfile
foreach ($version in @('before', 'after')) {
    python tools/summarize-ray-timings.py "docs/benchmarks/data/temporal-bypass/$version/reflections-*.csv"
    python tools/plot-gpu-frame.py "docs/benchmarks/data/temporal-bypass/$version/reflections-*.csv" --output-prefix "build/reproduced-temporal-$version"
}
ctest --test-dir build -C Release --output-on-failure
```

For the three matched fixed-pose image cases, use the following base command with each binary. Add `--ao-resolution half --width 641 --height 361` for half resolution, or `--ao-temporal-cycle-test` for the switch cycle. Use distinct output filenames.

```powershell
.\build\Release\VulkanRenderingLab.exe --ray-query-scene --animated-scene assets/models/character/character.glb --animation Hello --animation-time 1 --paused --no-animation-panel --ssao --ao-temporal off --ao-sampling fixed --frames 8 --capture-frame 7 --capture build/temporal-bypass-validation/after-full.png
```

For continuous animation, omit `--animation-time`, use `--ao-sampling varying --frames 6 --capture-every-frame`, and omit `--capture-frame`. The baseline executable must be beside the existing Release DLLs to launch. Diagnostic cycle adds `--verify-ray-query`; history preview adds `--ao-history-view status --ao-temporal off`; rebuilding adds `--ao-resolution-cycle-test`; resizing adds `--resize-after 3`.
