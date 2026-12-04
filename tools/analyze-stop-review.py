"""Validate both rendered stop phases; ankle drift is checked by CPU stop tests."""
import csv
import json
import re
import sys
from pathlib import Path

root = Path(sys.argv[1])
report = {}
sides = set()
for release in (180, 224):
    directory = root / f"release-{release}"
    rows = list(csv.DictReader((directory / "frame.motion.csv").open()))
    assert [int(r["frame"]) for r in rows] == list(range(release + 100)), "Missing frames"
    ground = float(re.search(r"ground=([-\d.]+)", (directory / "renderer.log").read_text()).group(1))
    stop = rows[release:]
    assert {1, 2, 3, 4} <= {int(r["stop_stage"]) for r in stop}, "Incomplete stop stages"
    assert all(float(b["speed"]) <= float(a["speed"]) + 1e-6 for a, b in zip(stop, stop[1:])), "Body accelerated after release"
    assert float(stop[-1]["speed"]) == 0 and float(stop[-1]["blend"]) == 0, "Idle not reached"
    penetration = max(0, max(ground - float(r[f"{side}_y"]) for r in rows for side in ("left", "right")))
    assert penetration < .0005, "Sole penetrated the floor"
    settled = [r for r in stop if int(r["stop_stage"]) == 4]
    assert max(abs(float(r["body_x"]) - float(settled[0]["body_x"])) for r in settled) < 1e-6, "Standing root moved"
    swing = int(stop[0]["stop_swing"])
    sides.add(swing)
    report[f"release-{release}"] = dict(first_swing="left" if swing == 0 else "right", frames=len(rows), fps=60,
        stop_seconds=float(settled[0]["time"]) - release / 60, max_sole_penetration=penetration,
        stopping_distance=float(stop[-1]["body_x"]) - float(rows[release-1]["body_x"]))
assert sides == {0, 1}, "Videos missed one swing side"
(root / "report.json").write_text(json.dumps(report, indent=2) + "\n")
print(json.dumps(report, indent=2))
