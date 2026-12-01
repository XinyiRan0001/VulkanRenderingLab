# Shared-tile AO blur, 2026-12-01

The 5 x 5 bilateral blur repeatedly fetched normal, depth and AO and reconstructed view positions for overlapping neighborhoods. Each 8 x 8 output group now cooperatively loads its 12 x 12 footprint, including a two-pixel halo, into shared memory. Two arrays of 144 vec4 values use 4608 bytes. Normalization, position reconstruction and source image loads are reused within the group. The 25-tap order, spatial/depth/normal weights, radius rejection, resolution and AO sample count are unchanged.

All 64 invocations initialize their assigned shared entries and reach `barrier()` before any out-of-bounds or background return. Invalid halo cells are zeroed and existing neighborhood bounds checks remain. Half-resolution guide coordinates are resolved once per loaded cell. This is a shader-only change. [Original source](before.comp) and [optimized source](after.comp) are archived here.

## Paired performance results

RTX 4050 Laptop GPU, driverRaw 2559803392, Release executable, 1280 x 720 animated Hello mirror showcase. All buffer policies are device-local, BLAS combined, gather dynamic-only, stylized Ray Query on. Full-resolution AO uses 32 fixed samples, temporal blending off with the preceding copy optimization. Lighting is frozen and animation advances at fixed 1/60-second steps. Each run has 300 warmup frames and 1000 completed measured frames.

The same executable loads the selected original or optimized SPIR-V before each run. Order is before/after, after/before, before/after. The optimized shader is restored after the experiment. GPU clocks are unlocked.

| Repeat | Before blur | After blur | Before total | After total | Before total P95 | After total P95 |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | 0.3990 ms | 0.2914 ms | 2.0985 ms | 1.9901 ms | 2.1249 ms | 2.0251 ms |
| 2 | 0.4037 ms | 0.2921 ms | 2.1109 ms | 1.9908 ms | 2.3039 ms | 2.0603 ms |
| 3 | 0.4033 ms | 0.3278 ms | 2.1915 ms | 2.1825 ms | 2.2870 ms | 2.5899 ms |
| Pooled, 3000 frames/version | 0.4020 ms | 0.3037 ms | 2.1337 ms | 2.0545 ms | 2.2779 ms | 2.2792 ms |

Blur mean decreases by 0.0983 ms (24.4%), and whole-frame mean decreases by 0.0792 ms (3.7%). Whole-frame median changes from 2.0997 to 1.9863 ms. Paired mean total reductions are 0.1084, 0.1201 and 0.0090 ms. The third pair has elevated runtime variation and the optimized third-run P95 is higher. Pooled P95 is essentially unchanged, slightly higher after optimization. These results support a mean improvement for this workload, not a tail-latency claim or a general result across GPUs/scenes.

An earlier sequential exploratory capture also has three runs/version. Its mean blur changes from 0.4121 to 0.3095 ms, and mean total from 2.1810 to 2.0977 ms. Its optimized first run has high total latency (2.3225 ms mean, 2.8317 ms P95), motivating the paired experiment. All exploratory captures are retained separately. They are not pooled with the paired results.

[Comparison table](comparison.csv), [before phase profile](paired/before/profile.png), [after phase profile](paired/after/profile.png). The paired directories also contain SVG figures, stage summaries and coverage accounting. Both cohorts include scalar summaries, raw captures, logs and exact arguments. Timing intervals include dependencies; CPU/acquire/present is outside the measured GPU total. The [frame profile](../frame-profile/README.md) defines interval coverage and AS nesting.

## Correctness

Four baseline/optimized validation pairs each capture six consecutive animated frames with varying AO sampling: full-resolution 1280 x 720, half-resolution at 641 x 361, depth-weight inspection mode at 643 x 363, and temporal AO enabled at 1280 x 720. Validation layers and synchronization validation are enabled.

Of 24 compared frame pairs, 23 are exactly RGB-identical. The last half-resolution pair differs at one pixel by one 8-bit channel level. This change preserves the filter definition but does not promise bit-exact floating-point evaluation after shared-memory caching. [image-comparison.csv](image-comparison.csv) records every pair, dimensions, difference counts and file hashes. Frame-five images for all four modes are archived in `validation/`, including the pair with the observed difference. Other per-frame images remain under ignored `build/ao-blur-validation/`.

Separate optimized `--verify-ray-query` runs at 641 x 361 exercise CPU/GPU checks for both full and half AO resolution over four frames. Sampled blur-reference maximum error is 1.7881393e-7 in both modes. Full-resolution resolve error is zero; half-resolution resolve error is at most 1.1920929e-7. The verifier also checks finite/range/background conditions. Reference samples are not an exhaustive floating-point comparison of every pixel. All runs complete without VUID or synchronization hazards. All 17 Release CTest targets pass, including existing blur geometry tests. `RendererShaders` builds successfully.

## Provenance and reproduction

Parent commit: `8e6d35f`. The C++ executable is unchanged throughout. [Executable hash](executable-checksum.txt), [SPIR-V hashes](shader-checksums.txt) and [capture manifest](manifest.csv) identify the binaries selected for each run and preserve raw CSV hashes and local source paths. Source was edited while the already-built baseline shader was still used, so a captured working-tree patch alone does not identify the runtime shader. Use the recorded shader hashes and original/optimized source snapshots. Logs and argument records normalize trailing whitespace and line endings. All 12000 archived frames pass sample completeness, finite-value, frame-sequence and interval checks.

Save the original SPIR-V before building the changed shader. The following assumes those local snapshots exist, as in this experiment. Run from the repository root and keep windows visible at a fixed size. The `finally` block restores the optimized shader even if a capture fails.

```powershell
cmake --build build --config Release --target RendererShaders -j 6
try {
    for ($repeat = 1; $repeat -le 3; $repeat++) {
        $versions = if ($repeat -eq 2) { @('after', 'before') } else { @('before', 'after') }
        foreach ($version in $versions) {
            Copy-Item "build/ao-blur-validation/$version.spv" build/shaders/ssao_blur.comp.spv
            .\tools\benchmark-ray-reflections.ps1 -FrameProfile -Repeats 1 -OutputDirectory "build/ao-blur-interleaved/r$repeat-$version"
        }
    }
} finally {
    Copy-Item build/ao-blur-validation/after.spv build/shaders/ssao_blur.comp.spv
}
foreach ($version in @('before', 'after')) {
    python tools/plot-gpu-frame.py "docs/benchmarks/data/ao-blur-tile/paired/$version/reflections-*.csv" --output-prefix "build/reproduced-blur-$version"
}
ctest --test-dir build -C Release --output-on-failure
```

The archived [validation script](validate.ps1) uses the currently installed shader and writes under `build/ao-blur-validation/`. Run it with `-Variant before` or `-Variant after` after selecting the corresponding shader. It enables `VK_LAYER_KHRONOS_validation` and synchronization validation. For the two additional CPU-reference runs, use the common showcase arguments with `--ssao --ao-temporal off --ao-resolution full` (then `half`), `--width 641 --height 361 --verify-ray-query --frames 4`; omit image capture. Plot generation requires Python and Matplotlib.
