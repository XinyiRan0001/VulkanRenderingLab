"""Summarize complete Ray Query timestamp captures, one row per run."""
import argparse
import csv
import glob
import math
import re
import statistics
import sys
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("files", nargs="+", help="CSV paths or wildcard patterns")
args = parser.parse_args()
paths = sorted({path for pattern in args.files for path in glob.glob(pattern)})
if not paths:
    parser.error("No timing CSV files matched")
fields = ["skinning_ms", "gather_ms", "blas_update_ms", "tlas_update_ms",
          "as_update_ms", "main_ms", "total_ms", "reflection_trace_ms",
          "reflection_filter_ms", "reflection_temporal_ms", "prepass_ms", "ssao_ms", "blur_ms", "resolve_ms",
          "temporal_ms", "hiz_ms", "culling_ms", "shadow_ms"]
writer = csv.writer(sys.stdout, lineterminator="\n")
writer.writerow(["file", "samples"] + [f"{field}_{stat}" for field in fields
                                       for stat in ("mean", "median", "p95")])
for filename in paths:
    with Path(filename).open(encoding="utf-8") as source:
        expected = re.search(r" measured=(\d+)", source.readline())
        rows = list(csv.DictReader(source))
    if not expected or len(rows) != int(expected[1]) or len(rows) < 2:
        raise ValueError(f"Incomplete capture: {filename}")
    if any(int(row["frame"]) != index for index, row in enumerate(rows)):
        raise ValueError(f"Invalid frame sequence: {filename}")
    result = [filename, len(rows)]
    for field in fields:
        if field in {"prepass_ms", "ssao_ms", "blur_ms", "resolve_ms", "temporal_ms",
                     "hiz_ms", "culling_ms", "shadow_ms"} and field not in rows[0]:
            result.extend(["", "", ""])  # Earlier captures did not export every frame interval.
            continue
        values = sorted(float(row[field]) for row in rows)
        if any(not math.isfinite(value) or value < 0 for value in values):
            raise ValueError(f"Invalid duration in {filename}: {field}")
        result.extend(f"{value:.6f}" for value in (
            statistics.mean(values), statistics.median(values),
            values[math.ceil(.95 * len(values)) - 1]))
    writer.writerow(result)
