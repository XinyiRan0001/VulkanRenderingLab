# Per-mirror style tool

Open **Animated mirrors** or **Character locomotion**. The right inspector starts
with **Mirror style tool**. Select the floor or wall receiver, choose PBR, Toon or
cool/warm, adjust strength, and edit the HDR palette. Strength zero recovers PBR;
the master **Mirror-specific styles** switch bypasses all styles for comparison.
Source-object materials are unchanged. Paths reflecting through the edited mirror
also use its profile, so nested portions of another mirror can change correctly.

Toon exposes shadow/lit tints; cool/warm exposes its two palette colors. Values
are linear RGB in 0..4, with strength in 0..1. Reset selected mirror changes only
that profile. Lighting, shadows and AS controls remain separate collapsible panels.

**Save styles** writes both profiles to the displayed path (default
`build/mirror-styles.vrlmirrors`). **Load styles** validates the complete document
and scene receiver IDs before replacing the live library. Errors appear in the
panel and preserve existing settings. Loading is manual on a new launch. Files
persist after resetting the showcase; resizing and AO resource reconstruction
preserve the live profiles and editor selection. Showcase reset restores defaults.

## Portable boundary and scope

`src/Rendering/MirrorStyleConfig.h` contains the versioned data model, validation
and stream serialization using only the C++17 standard library. It has no Vulkan,
GLM or engine object dependencies. The CPU test target likewise links no renderer.
The data schema accepts up to eight unique IDs; this first curated-scene adapter
maps only `floor` and `wall` to slots 0 and 1 and requires both in a loaded file.
It does not yet discover arbitrary imported mirror objects or pick them in 3D.

The Vulkan adapter packs profiles into the existing reflection settings buffer.
Receiver slots travel separately from selected style through raster material
metadata and alpha-safe triangle flag bits. Editing a profile changes uniform
data, without altering mesh topology, source materials or rebuilding BLAS/TLAS.
Both primary and nested reflections resolve the same stable receiver IDs.
Rough-reflection and final TAA history invalidate after applying profiles.

The configuration schema is independent of Vulkan handles. The native workbench
provides scene bindings, shader implementation and render-pass integration;
those components remain part of this renderer.

## Format, version 1

Plain text with classic-locale decimal floats and roundtrip precision:

```text
VRL_MIRROR_STYLES 1
2
"floor" 1 1 0.035 0.12 0.42 1.35 0.55 0.1 0.65 0.57 0.88 1.04 1 0.9
"wall" 2 1 0.035 0.12 0.42 1.35 0.55 0.1 0.65 0.57 0.88 1.04 1 0.9
```

Each row is ID, style (0 PBR / 1 Toon / 2 cool-warm), strength, then cool RGB,
warm RGB, shadow-tint RGB and lit-tint RGB. IDs are case-sensitive. Record order
does not define receiver slots. Unsupported versions, duplicate/unknown IDs,
missing records, trailing data, nonfinite or out-of-range values are rejected.
The file stores styles only, not geometry, lighting, camera or shadow quality.

## Validation

`MirrorStyleConfigTests` covers roundtrip precision, reordered IDs and malformed
inputs. The native smoke test exercises per-mirror edits, saving, mutation,
reloading, resource reconstruction, zero-strength/PBR equivalence, black palettes,
failed-load preservation, unknown IDs, reset and scene changes:

```powershell
./build/Release/VulkanRenderingLab.exe --workbench-mirror-test --width 1600 --height 1000 --capture build/mirror-tool/panel
python tools/analyze-mirror-tool.py build/mirror-tool/panel
```

The image analyzer checks fixed-camera viewport/receiver regions, excluding UI,
and a small source-character region. This is scene-specific regression evidence,
not proof for all assets, cameras or future engine backends.
