"""Check native stop traces and make a labelled frame sheet for visual review."""
import csv
import json
import sys
from pathlib import Path
from PIL import Image, ImageDraw

root = Path(sys.argv[1] if len(sys.argv) > 1 else "build/phase-stop-final")
summary = {}
for release in (108, 144):
    directory = root / f"release-{release}"
    rows = list(csv.DictReader((directory / "frame.motion.csv").open()))
    assert len(rows) == 300, "incomplete capture"
    active = [r for r in rows if int(r["phase_stop"]) != 0]
    assert {1, 2, 3}.issubset({int(r["phase_stop"]) for r in active})
    assert all(int(r["stop_stage"]) == 0 and int(r["start_stage"]) == 0 for r in rows)
    assert all(int(r["source_preview"]) == 0 for r in rows)
    stop = [r for r in rows if int(r["frame"]) >= release]
    assert all(float(b["speed"]) <= float(a["speed"]) + 1e-5 for a, b in zip(stop, stop[1:]))
    standing = [r for r in rows if int(r["phase_stop"]) == 3]
    assert standing and float(standing[-1]["speed"]) == 0
    if "gather_planned" in rows[0]:
        generated = [r for r in rows if int(r["gather_planned"]) and int(r["phase_stop"]) != 4]
        assert {5, 6, 7}.issubset({int(r["phase_stop"]) for r in generated}), "missing gather stages"
        assert float(standing[-1]["stance_gap"]) < .10, "feet remain split fore/aft"
        assert min(float(r[f"{side}_clearance"]) for r in generated for side in ("left", "right")) > -.005, "gather shoe penetration"
        assert max(float(r[f"{side}_placement_error"]) for r in generated for side in ("left", "right")) < .01, "unreachable gather target"
    for key in ("body_x", "body_z", "left_x", "left_y", "left_z", "right_x", "right_y", "right_z"):
        assert max(float(r[key]) for r in standing) - min(float(r[key]) for r in standing) < 1e-5, key
    result = {"landing_side": int(active[0]["landing_side"]),
              "root_stopped_after_seconds": next(float(r["time"]) for r in stop if float(r["speed"]) == 0) - release / 60,
              "feet_stable_after_standing": True}
    if "gather_planned" in rows[0]:
        result["gather"] = {"side": int(generated[0]["gather_side"]), "final_fore_aft_gap": float(standing[-1]["stance_gap"]),
                             "peak_swing_clearance": max(float(r[("left" if int(r["gather_side"]) == 0 else "right") + "_clearance"]) for r in generated),
                             "max_placement_error": max(float(r[f"{side}_placement_error"]) for r in generated for side in ("left", "right"))}
    for side in ("left", "right"):
        ankle = max(float(r[f"{side}_ankle_correction"]) for r in active)
        joint = max(float(r[f"{side}_joint_correction"]) for r in active)
        assert ankle <= .0801 and joint <= 12.1, "correction budget exceeded"
        result[side] = {"max_ankle_correction": ankle, "max_joint_correction_degrees": joint,
                        "max_contact_residual": max(float(r[f"{side}_contact_residual"]) for r in active),
                        "standing_contact_residual": float(standing[-1][f"{side}_contact_residual"])}
    summary[f"release-{release}"] = result
    indices = [release - 1, release + 6, release + 15,
               int(next(r["frame"] for r in active if int(r["phase_stop"]) == 2)),
               int(standing[0]["frame"]), 299]
    if "gather_planned" in rows[0]:
        swing = [r for r in generated if int(r["phase_stop"]) == 6]
        indices = [release-1, int(generated[0]["frame"]), int(swing[len(swing)//2]["frame"]), int(swing[-1]["frame"]), int(standing[0]["frame"]), 299]
    sheet = Image.new("RGB", (1280, 3 * 420), "#101820")
    draw = ImageDraw.Draw(sheet)
    for index, frame in enumerate(indices):
        picture = Image.open(directory / f"frame.frame{frame}.png").convert("RGB").resize((640, 400))
        x, y = index % 2 * 640, index // 2 * 420
        sheet.paste(picture, (x, y))
        draw.text((x + 8, y + 402), f"frame {frame} / {frame/60:.3f}s / phase-stop {rows[frame]['phase_stop']}", fill="white")
    sheet.save(root / f"release-{release}-review.png")
assert len({r["landing_side"] for r in summary.values()}) == 2, "recordings did not cover both landing sides"
(root / "acceptance.json").write_text(json.dumps(summary, indent=2))
print(json.dumps(summary, indent=2))
