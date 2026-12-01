# SSAO zero-contribution rejection, 2026-12-01

The SSAO loop previously computed tangent-plane rejection and distance attenuation before multiplying a non-occluding sample's weight by zero. It now rejects that sample immediately after reconstructing the fetched surface. Sample positions, projection, depth fetches, kernel selection, sample count and contributing-sample accumulation order are unchanged. [Original shader](before.comp) and [optimized shader](after.comp) are archived.

This is a small optimization. It retains depth projection/fetch/reconstruction work and cannot remove the entire cost of rejected samples. The measured phase improvement is repeatable across three pairs, but the whole-frame change is small relative to runtime variation.

## Performance

RTX 4050 Laptop GPU, driverRaw 2559803392, 1280 x 720 Release Hello mirror showcase. Same executable for both shaders. All buffer policies are device-local, BLAS combined, dynamic-only gather, stylized Ray Query on. AO is full resolution, 32 fixed samples, temporal blending off with the copy path, and shared-tile blur enabled. Animation advances at fixed 1/60-second steps with frozen light. Every run warms up for 300 frames and records 1000 completed frames. Order is before/after, after/before, before/after. Clocks are unlocked.

| Repeat | Before SSAO | After SSAO | Before total | After total |
| --- | --- | --- | --- | --- |
| 1 | 0.5875 ms | 0.5766 ms | 1.9840 ms | 1.9914 ms |
| 2 | 0.5897 ms | 0.5766 ms | 1.9936 ms | 1.9780 ms |
| 3 | 0.5891 ms | 0.5792 ms | 1.9868 ms | 1.9732 ms |
| Pooled, 3000 frames/version | 0.5888 ms | 0.5775 ms | 1.9882 ms | 1.9809 ms |

SSAO mean falls by 0.0113 ms (1.9%). Whole-frame mean changes by 0.0073 ms (0.37%), and the first pair has a slower optimized total. Pooled total median changes from 1.9831 to 1.9702 ms, while P95 increases from 2.0170 to 2.0444 ms. These captures do not establish a stable whole-frame or tail-latency improvement. Other phase intervals vary, and their dependencies are included. CPU/acquire/present is outside GPU total.

[Comparison CSV](comparison.csv), [before profile](before/profile.png), [after profile](after/profile.png). Both directories contain raw CSVs, arguments, logs, scalar summaries, SVG plots, stage summaries and interval accounting. The [frame-profile documentation](../frame-profile/README.md) defines timestamp and coverage semantics. All 6000 frames pass sample-count, frame-sequence, finite-value and interval checks.

## Correctness and reference validation

Six configurations each capture six consecutive animated frames: full resolution with fixed sampling, full with varying sampling, odd-size half AO at 641 x 361 with varying sampling, 1 sample at 643 x 363, 64 samples at 643 x 363, and temporal AO enabled with varying sampling. All 36 baseline/optimized RGB pairs are exactly identical. [Image comparison and hashes](image-comparison.csv) record all frames. Frame-five images for each configuration are archived in `validation/`; the other images remain under ignored `build/ssao-early-validation/`.

ScenePrepass diagnostics now independently reconstruct raw SSAO on the CPU using captured depth/normals, submitted projection/kernel and sampling phase. The reference retains the original multiply-by-zero formulation rather than the new early branch. It samples the AO grid every 67 columns and 53 rows. If any projected sample is within 0.002 pixels of a depth-texel boundary, the whole reference pixel is skipped to avoid CPU/GPU rounding selecting different texels. The check rejects nonfinite errors or absolute visibility error above 0.001 and logs checked/skipped counts. It is a sparse reference, not an exhaustive proof across all pixels or scenes. It runs only in the existing readback verification path, outside performance captures.

Four additional verification runs test original/optimized shaders in both full and half resolution at 641 x 361, with varying sampling and four animated frames each. Both shaders produce matching CPU-reference statistics. Full AO checks 45–56 covered pixels/frame, with 7–18 projection-boundary skips and maximum error approximately 1.2e-7. Half AO checks 14–18 pixels/frame, with 2–6 skips and zero observed error. Existing finite/range/background, guide-map, blur, resolve, motion and ray checks also pass.

All validation runs enable `VK_LAYER_KHRONOS_validation` and synchronization validation, and complete without VUID or synchronization errors. Release build and all 17 existing CTest targets pass.

## Reproduction and provenance

Parent commit: `6df258d`. Baseline images were captured with the existing executable and original SPIR-V. The C++ rebuild adds the diagnostic-only raw SSAO reference. Both versions in the paired performance experiment use that same rebuilt executable, with readbacks disabled. Source editing while using the saved baseline shader means captured working-tree patches alone do not identify runtime shaders. [Executable checksum](executable-checksum.txt), [SPIR-V checksums](shader-checksums.txt) and [capture manifest](manifest.csv) identify the actual selected artifacts. Original raw CSV bytes are preserved. Logs and argument records normalize trailing whitespace and line endings.

Save `build/shaders/ssao.comp.spv` as `build/ssao-early-validation/before.spv` before building the optimization. After the build save its SPIR-V as `after.spv`. The following assumes those local snapshots exist. Keep benchmark windows visible and fixed in size.

```powershell
cmake --build build --config Release -j 6
try {
    for ($repeat = 1; $repeat -le 3; $repeat++) {
        $versions = if ($repeat -eq 2) { @('after', 'before') } else { @('before', 'after') }
        foreach ($version in $versions) {
            Copy-Item "build/ssao-early-validation/$version.spv" build/shaders/ssao.comp.spv
            .\tools\benchmark-ray-reflections.ps1 -FrameProfile -Repeats 1 -OutputDirectory "build/ssao-early-paired/r$repeat-$version"
        }
    }
} finally {
    Copy-Item build/ssao-early-validation/after.spv build/shaders/ssao.comp.spv
}
foreach ($version in @('before', 'after')) {
    python tools/plot-gpu-frame.py "docs/benchmarks/data/ssao-early-reject/$version/reflections-*.csv" --output-prefix "build/reproduced-ssao-$version"
}
ctest --test-dir build -C Release --output-on-failure
```

The [validation script](validate.ps1) uses the currently installed shader, enables validation layers, and writes six configuration captures under `build/ssao-early-validation/`. Run with `-Variant before` and `-Variant after` after selecting the corresponding shader. The additional CPU-reference command uses the common showcase arguments plus `--ssao --ao-temporal off --ao-sampling varying --ao-resolution full` (then `half`), `--width 641 --height 361 --verify-ray-query --frames 4`, with no image capture. Plotting requires Python and Matplotlib.
