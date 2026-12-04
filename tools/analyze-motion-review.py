"""Summarize rendered motion traces; positional checks do not certify naturalness."""
import csv
import json
import re
import sys
from pathlib import Path
from PIL import Image, ImageChops


def read_case(root, name):
    directory = root / name
    rows = list(csv.DictReader((directory / "frame.motion.csv").open(encoding="utf-8")))
    ground = float(re.search(r"ground=([-\d.]+)", (directory / "renderer.log").read_text()).group(1))
    expected = 330 if name == "stairs" else 360
    if len(rows) != expected or [int(r["frame"]) for r in rows] != list(range(expected)):
        raise ValueError(f"Missing review frames: {name}")
    # The review camera is fixed; this off-path sky patch must not move.
    with Image.open(directory / "frame.frame0.png") as frame:
        sky = frame.convert("RGB").crop((238, 100, 288, 150))
    for index in sorted(set([expected-1, *range(60, expected, 60)])):
        with Image.open(directory / f"frame.frame{index}.png") as frame:
            probe = frame.convert("RGB").crop((238, 100, 288, 150))
        if ImageChops.difference(sky, probe).getbbox():
            raise ValueError(f"Review camera/background changed in {name} at frame {index}")
    full = [float(r[f"{side}_error"]) for r in rows for side in ("left", "right")
            if float(r[f"{side}_weight"]) > .999]
    result = {
        "fixed_camera_sky_check": True, "frames": len(rows), "video_fps": 60, "seconds": len(rows) / 60,
        "body_travel_x": float(rows[-1]["body_x"]) - float(rows[0]["body_x"]),
        "max_sole_penetration": max(0., max(ground - float(r[f"{side}_y"])
                                              for r in rows for side in ("left", "right"))),
        "fully_weighted_samples": len(full),
        "max_fully_weighted_contact_target_error": max(full) if full else None,
    }
    if name == "stairs":
        result["max_base_plane_penetration_only"] = result.pop("max_sole_penetration")
        result["max_pelvis_down_speed"] = max(0., max((float(a["body_y"])-float(b["body_y"]))*60 for a,b in zip(rows,rows[1:])))
        if result["max_pelvis_down_speed"] > .5:
            raise ValueError("Stair review contains an abrupt pelvis descent")
    if name != "stairs":
        stopped = next(r for r in rows if float(r["time"]) >= 4 and float(r["speed"]) < .001)
        idle = next(r for r in rows if float(r["time"]) >= 4 and float(r["blend"]) == 0)
        result.update(body_stopped_at=float(stopped["time"]), idle_blend_finished_at=float(idle["time"]))
    return rows, result


root = Path(sys.argv[1])
cases = {name: read_case(root, name) for name in ("walk-source", "walk-grounded", "stairs")}
source, grounded = cases["walk-source"][0], cases["walk-grounded"][0]
path_error = max(abs(float(a[key]) - float(b[key])) for a, b in zip(source, grounded) if float(a["time"]) < 4
                 for key in ("body_x", "body_y", "body_z"))
if path_error > 1e-6:
    raise ValueError("Contact correction changed requested walking travel")
if cases["walk-grounded"][1]["max_sole_penetration"] > .0005:
    raise ValueError("Grounded walk exceeded sampled sole tolerance")
before_path = root / "stairs-before-liftoff-fix.csv"
before_down = None
if before_path.exists():
    before = list(csv.DictReader(before_path.open(encoding="utf-8")))
    before_down = max(0., max((float(a["body_y"])-float(b["body_y"]))*60 for a,b in zip(before,before[1:])))
report = {"stairs_before_fix_max_down_speed": before_down, "units": "model units", "root_path_difference": path_error,
          "cases": {name: result for name, (_, result) in cases.items()},
          "finding": "Requested walking travel matches source playback. Grounded mode uses a separate phase-aware stopping distance and gathers each foot before blending to Idle. Whole-motion naturalness still requires visual review."}
(root / "report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
print(json.dumps(report, indent=2))
