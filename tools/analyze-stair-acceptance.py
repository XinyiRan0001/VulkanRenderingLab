"""Summarize the deterministic stair acceptance path and its inspection images."""
import csv
import json
import math
import re
import sys
from pathlib import Path
from PIL import Image, ImageDraw

root = Path(sys.argv[1] if len(sys.argv) > 1 else "build/stair-acceptance-final")
cases = list(csv.DictReader((root / "interruptions.csv").open()))
assert len(cases) == 16
assert all(float(r["min_triangle_clearance"]) > -.0002 for r in cases)
assert all(r["final_left"] == r["final_right"] for r in cases)
summary = {"interruption_cases": len(cases),
           "worst_interruption_triangle_clearance": min(float(r["min_triangle_clearance"]) for r in cases),
           "max_foot_displacement_per_60hz_frame": max(float(r["max_foot_frame_delta"]) for r in cases),
           "max_body_displacement_per_60hz_frame": max(float(r["max_body_frame_delta"]) for r in cases), "views": {}}
reference = None
fields = ["body_x", "body_y", "body_z", "left_x", "left_y", "left_z", "right_x", "right_y", "right_z", "stair_heading", "left_tread", "right_tread"]
for view in ("side", "front", "rear-oblique"):
    directory = root / view
    rows = list(csv.DictReader((directory / "frame.motion.csv").open()))
    assert len(rows) == 1200 and rows[-1]["left_tread"] == rows[-1]["right_tread"] == "0"
    assert rows[-1]["stair_active"] == "0"
    error = 0 if reference is None else max(abs(float(a[k])-float(b[k])) for a, b in zip(reference, rows) for k in fields)
    assert error < .00001, "camera changed physical motion"
    if reference is None:
        reference = rows
    clearance = min(float(r[f"{side}_stair_clearance"]) for r in rows for side in ("left", "right"))
    assert clearance > -.0002
    log = (directory / "renderer.log").read_text(errors="replace")
    assert not re.search(r"VUID-|SYNC-HAZARD|Validation Error|Application error", log)
    summary["views"][view] = {"frames": len(rows), "inspection_images": len(list(directory.glob("*.png"))),
                             "worst_triangle_clearance": clearance, "max_pose_delta_from_side_view": error,
                             "verified_gpu_skinning_frames": log.count("[Skinning Verify]")}

# A compact visual index; the source PNGs retain the full resolution.
frames = (380, 790, 850, 1050)
sheet = Image.new("RGB", (1500, 4*366), "#101820")
draw = ImageDraw.Draw(sheet)
for column, view in enumerate(("side", "front", "rear-oblique")):
    for row, frame in enumerate(frames):
        picture = Image.open(root / view / f"frame.frame{frame}.png").convert("RGB")
        picture = picture.crop((232, 94, 980, 606)).resize((500, 342))
        x, y = column*500, row*366
        sheet.paste(picture, (x, y))
        draw.text((x+8, y+346), f"{view} / frame {frame} / {frame/60:.2f}s", fill="white")
sheet.save(root / "inspection-index.png")
(root / "acceptance.json").write_text(json.dumps(summary, indent=2))
print(json.dumps(summary, indent=2))
