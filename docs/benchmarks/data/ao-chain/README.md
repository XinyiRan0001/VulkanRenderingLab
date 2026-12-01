# AO chain isolation, 2026-12-01

Nine Release captures on NVIDIA GeForce RTX 4050 Laptop GPU, driverRaw 2559803392, at 1280 x 720. Each configuration has three runs of 1000 completed frames after 300 warmup frames. The animated Hello mirror scene uses fixed 1/60-second animation steps and frozen lighting. All four buffer policies are device-local, BLAS is combined, gather is dynamic-only, and stylized Ray Query reflections remain enabled.

The three modes select AO mode 7 (`--ssao`), geometry prepass only, mode 4 (`--prepass`), or mode 0 (`--no-ssao`). AO is full resolution with 32 fixed samples and temporal blending disabled. Mode 7 still records temporal compute and history copies. Standalone rough reflections, Hi-Z and culling are inactive. Run order rotates: on/prepass/off, prepass/off/on, off/on/prepass. The capture base commit is `1d63024`, with the accompanying schema-2 timing export and benchmark script changes.

## Results

All values below are GPU milliseconds. Each pooled row contains 3000 frames.

| Mode | Run 1 mean | Run 2 mean | Run 3 mean | Pooled mean | Median | P95 |
| --- | --- | --- | --- | --- | --- | --- |
| AO on | 2.5495 | 2.5100 | 2.4893 | 2.5163 | 2.5445 | 2.5602 |
| Prepass only | 1.0353 | 1.0372 | 1.0826 | 1.0517 | 1.0368 | 1.2643 |
| AO and prepass off | 0.9579 | 0.9222 | 0.9266 | 0.9356 | 0.9224 | 1.0587 |

| Phase mean | AO on | Prepass only | Off |
| --- | --- | --- | --- |
| Skinning | 0.0640 | 0.0611 | 0.0615 |
| AS update | 0.1472 | 0.1472 | 0.1472 |
| Geometry prepass | 0.1207 | 0.1175 | 0 |
| SSAO | 0.5872 | 0 | 0 |
| AO blur | 0.3983 | 0 | 0 |
| AO resolve | 0.0203 | 0 | 0 |
| AO temporal / history copy | 0.4240 | 0 | 0 |
| Shadow map | 0.0717 | 0.0507 | 0.0597 |
| Main | 0.6827 | 0.6751 | 0.6660 |

Holding the geometry prepass enabled, disabling AO reduces mean total by 1.4646 ms (58.2%). The four AO regions sum to 1.4297 ms, or 56.8% of the AO-on total. Removing the remaining prepass reduces total by another 0.1161 ms. Removing both reduces total by 1.5807 ms (62.8%). These are feature-cost comparisons with different AO shading, not equivalent-quality optimizations.

The total changes do not exactly equal the removed phase sums. Shadow and main intervals also change, and timestamp regions include dependencies. Clock, cache and scheduling effects are not isolated. AS update remains approximately 0.1472 ms in all three modes. Main includes ordinary shading, inline Ray Query, skybox and overlay, so its duration is not a standalone reflection cost. GPU clocks were not locked. Three runs on one laptop scene do not establish general performance.

The next focused optimization candidate is the temporal compute/history-copy work while blending is disabled. This dataset establishes its 0.4240 ms interval, but does not prove that all of it can be removed safely. An implementation must preserve AO output, image layouts and re-enabling history behavior, then repeat equivalent-image and GPU timing checks.

## Correctness and images

Three separate five-frame validation runs used a paused Hello pose at one second, captured frame four, and enabled `VK_LAYER_KHRONOS_validation` with synchronization validation. All completed successfully without VUID or synchronization errors. The logs retain CPU/GPU ray, skinning and applicable prepass checks. The 17 existing Release CTest targets also passed.

The prepass-only and off images are exactly RGB-identical at 1280 x 720. AO on versus off changes 45000 pixels (4.88%), with maximum 8-bit channel difference 21. This image check covers this fixed pose. Performance captures animate the scene separately.

[AO on image](validation/on.png), [prepass-only image](validation/prepass.png), [off image](validation/off.png). Validation logs are alongside the images.

## Data and reproduction

[Scalar summaries](summary.csv), [capture manifest](manifest.csv). Each mode has phase plots, stage summaries and coverage accounting:

- [AO on](profile-on.png), [SVG](profile-on.svg), [stages](profile-on-stages.csv), [accounting](profile-on-accounting.csv).
- [Prepass only](profile-prepass.png), [SVG](profile-prepass.svg), [stages](profile-prepass-stages.csv), [accounting](profile-prepass-accounting.csv).
- [Off](profile-off.png), [SVG](profile-off.svg), [stages](profile-off-stages.csv), [accounting](profile-off-accounting.csv).

All 9000 frames passed completeness, finite-value, frame-sequence and interval-bound checks. Active flags confirm that only mode 7 schedules the four AO regions, mode 4 retains geometry prepass, and mode 0 disables both. No resolved top-level overlap occurs. Coverage accounting and timestamp definitions follow the [full-frame profile](../frame-profile/README.md). Covered time includes waits and is not hardware utilization. CPU/acquire/present time is outside the GPU total.

Raw CSV bytes are preserved, with SHA-256 checksums and original local paths in the manifest. Argument records and process logs normalize trailing whitespace and line endings. Run from the repository root after a Release build. Plot generation requires Python and Matplotlib.

```powershell
.\tools\benchmark-ray-reflections.ps1 -OutputDirectory build/ao-chain-benchmark -CompareAoChain
python tools/summarize-ray-timings.py 'docs/benchmarks/data/ao-chain/reflections-*.csv'
foreach ($mode in @('on', 'prepass', 'off')) {
    python tools/plot-gpu-frame.py "docs/benchmarks/data/ao-chain/reflections-$mode-*.csv" --output-prefix "build/reproduced-ao-$mode"
}
```

For the separate validation images, set `VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation` and `VK_LAYER_VALIDATE_SYNC=1`, then run the following for each of `--ssao`, `--prepass`, `--no-ssao`, using the matching output filename:

```powershell
.\build\Release\VulkanRenderingLab.exe --ray-query-scene --animated-scene assets/models/character/character.glb --animation Hello --animation-time 1 --paused --no-animation-panel --ssao --ao-temporal off --ao-resolution full --ao-sampling fixed --verify-ray-query --frames 5 --capture-frame 4 --capture build/ao-chain-validation/on.png
```
