# Archived Ray Query measurements

These are the complete captures supporting the [experiment report](../../ray-reflections.md). Eight experiments contain 48 CSV captures and 48000 measured frames. Each capture has 1000 measured frames after 300 warmup frames. Hardware, driver, resolution and available configuration fields are recorded in each CSV's first line.

Each experiment directory includes raw CSVs, the original argument records, process logs and a regenerated summary. `manifest.csv` records the original local CSV path, archived path, logical repeat, sample count and SHA-256 checksum. Raw CSV captures were copied byte-for-byte. Argument records and logs have normalized line endings and trailing whitespace. Summaries use repository-relative archive paths and include mean, median and nearest-rank P95. Empty prepass statistics identify earlier captures that did not export that interval.

Scoped Git attributes preserve raw CSV line endings so the recorded checksums remain valid across platforms.

| Experiment | Archived data | Harness option |
| --- | --- | --- |
| Reflection on/off baseline | [baseline](baseline/summary.csv) | Default comparison |
| Fixed pose AS update/reuse | [fixed-pose](fixed-pose/summary.csv) | `-FixedPose 1` |
| Full/dynamic gather | [gather](gather/summary.csv) | `-CompareGather` |
| Combined/split BLAS | [blas](blas/summary.csv) | `-CompareBlas` |
| Triangle buffer placement | [triangle-memory](triangle-memory/summary.csv) | `-CompareTriangleMemory` |
| Skinning output placement | [skinning-output](skinning-output/summary.csv) | `-CompareSkinningMemory` |
| Original skinning input placement | [skinning-input](skinning-input/summary.csv) | `-CompareSkinningInputMemory` |
| Morph/normal-adjacency placement | [skinning-delta](skinning-delta/summary.csv) | `-CompareSkinningDeltaMemory` |

Run the harness from the repository root after a Release build, using a fresh output directory. The current harness explicitly selects historical memory policies for each comparison. Original argument records preserve the commands used at capture time, including local executable and output paths; current application defaults have evolved since those earlier captures.

```powershell
.\tools\benchmark-ray-reflections.ps1 -OutputDirectory build/new-delta-run -CompareSkinningDeltaMemory
python tools/summarize-ray-timings.py 'build/new-delta-run/reflections-*.csv' > build/new-delta-run/summary.csv
```

To regenerate an archived summary without rerunning the renderer:

```powershell
python tools/summarize-ray-timings.py 'docs/benchmarks/data/ray-reflections/skinning-delta/reflections-*.csv'
```

## Capture selection

Only complete runs were selected. Interrupted, smoke and exploratory runs are retained locally under ignored build directories. The BLAS comparison uses the final implementation with direct primitive indexing in combined mode. Its earlier shared-mapping experiment is excluded.

The third skinning-output pair came from the separate repeat-three retry directory. It is archived with logical repeat number 3, while its unchanged argument/log files retain their original local repeat number 1. `manifest.csv` records that correspondence. The other selected experiment directories already contain complete three-repeat sets.

The captures establish local GPU interval measurements for the documented workloads. GPU clocks and power were uncontrolled. Startup uploads, verification readbacks, CPU work and presentation are outside the measured GPU total. Individual phase intervals include their documented dependencies and timestamp overhead.
