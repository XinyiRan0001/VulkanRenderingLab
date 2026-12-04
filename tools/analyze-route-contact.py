"""Summarize paired route measurements; contact-target precision is distinct from sole clearance."""
import csv
import json
import math
import sys
from pathlib import Path


def summarize(rows):
    if len(rows) != 1560:
        raise ValueError("Expected 780 paired left/right route samples")
    numeric = ("time", "phase", "weight", "target_error", "source_error",
               "locked_min_y", "baseline_min_y", "ground", "pelvis")
    for row in rows:
        if not all(math.isfinite(float(row[key])) for key in numeric):
            raise ValueError("Nonfinite contact measurement")
    report = {"units": "model units", "fps": 60, "sides": {}}
    for side, name in enumerate(("left", "right")):
        samples = [r for r in rows if int(r["side"]) == side]
        if [int(r["frame"]) for r in samples] != list(range(780)):
            raise ValueError("Missing or duplicate route frame")
        full = [r for r in samples if float(r["weight"]) > .999 and int(r["clamped"]) == 0]
        if not full:
            raise ValueError("Route never exercised full reachable locking")
        penetration = lambda r, key: max(0., float(r["ground"]) - float(r[key]))
        report["sides"][name] = {
            "fully_locked_samples": len(full),
            "max_target_error": max(float(r["target_error"]) for r in full),
            "max_sole_penetration_while_fully_locked": max(penetration(r, "locked_min_y") for r in full),
            "max_sole_penetration_route": max(penetration(r, "locked_min_y") for r in samples),
            "max_baseline_sole_penetration_route": max(penetration(r, "baseline_min_y") for r in samples),
        }
    report["interpretation"] = "Contact target preserves horizontal anchoring and follows the authored sole envelope vertically. Vertical plane protection also runs during release and swing without horizontal anchoring. Keep opt-in until contact and source motion are calibrated."
    return report


if __name__ == "__main__":
    with open(sys.argv[1], newline="", encoding="utf-8") as source:
        result = summarize(list(csv.DictReader(source)))
    Path(sys.argv[2]).write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(result, indent=2))
