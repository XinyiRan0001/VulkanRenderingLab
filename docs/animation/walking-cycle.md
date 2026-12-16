# Authored walking interval

Character locomotion uses the `walking` interval **0.416666667–1.875 seconds** from `final.glb`, approximately 1.458333333 seconds per cycle. The full clip includes a lead-in and is still available through Original full clip. The asset is unchanged.

CPU evaluation and an independent glTF evaluation agreed within approximately 2.6e-6 model units. The selected interval closes the full-body pose: endpoint shoe-proxy distances are below 1e-6 model units and the maximum local joint-angle difference is approximately 0.00004 degrees. These checks establish pose continuity, not velocity continuity or physical contact.

Endpoint shoe-proxy velocity differences remain approximately 0.525 and 2.340 model units/second, estimated with one-sided 1/240-second differences. Garment joints also retain velocity discontinuities. The Idle-ground proxy reference differs from the walking minimum by approximately -0.090 model units; a proxy is not complete shoe collision geometry.

Reproduce after building Release:

```powershell
.\build\Release\AuthoredWalkingTests.exe assets/models/character/final.glb build/walking-feet.csv
python tools/analyze-walk-cycle.py assets/models/character/final.glb build/walking-feet.csv build/walking-cycle-report.json
.\build\Release\VulkanRenderingLab.exe --workbench-character --walk-loop-preview
```

See [raw analysis](walking-cycle-analysis.json), [character asset](../character-asset.md) and [procedural stopping](../phase-stop.md).
