# Demonstration guide

Build Release and open `Launch Workbench.cmd`. Start with Animated mirrors: pause the character, compare PBR and stylized mirror shading, then resume animation. Floor and wall styles are independent; reflected geometry follows GPU skinning.

Switch to Rough reflections and compare raw/filtered output at the same pose, sample count and camera. Motion history, skinned-hit tracking and variance reconstruction are separate controls. The latter two are experiments, disabled by default; variance reconstruction has no demonstrated general quality or performance advantage.

Use Character locomotion for arrow-key travel and stopping, or Stair ascent for supported foot placement. Explain authored motion separately from optional procedural gait adaptation. The character, rig and original animation were authored by the project owner.

Finish with GPU visibility or the Reflection sampling lab. Show completed GPU timings and the active configuration. Use archived reports for performance claims; an interactive FPS counter alone is insufficient evidence.

Before sharing, run `tools/verify-portfolio.ps1`. Release archives are produced by `tools/package-release.ps1`; see [release policy](release.md).
