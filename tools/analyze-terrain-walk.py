"""Check the native --review-terrain-walk capture, including planted contact."""
import argparse
import csv
import json
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("prefix", type=Path)
parser.add_argument("--output", type=Path)
parser.add_argument("--descent-stop", action="store_true", help="Also require a settled mid-descent stop and uninterrupted entry")
parser.add_argument("--frames", type=int, default=1800)
parser.add_argument("--authored-walking", action="store_true", help="Check the shared source clock; report arm-position lead without overriding authored timing")
parser.add_argument("--all-frames", action="store_true", help="Validate a full-frame recording rather than 16 selected stills")
args = parser.parse_args()
rows = list(csv.DictReader(Path(str(args.prefix) + ".motion.csv").open()))
assert len(rows) == args.frames, "Incomplete terrain review"
assert [int(row["frame"]) for row in rows] == list(range(args.frames)), "Missing frames"
steps = [r for r in rows if r["stair_travel_stage"] == "3"]
assert steps and all(r["manual_stairs"] == "1" for r in steps)
assert any(r["left_tread"] == r["right_tread"] == "4" for r in steps), "Never reached platform"
last = rows[-1]
assert last["stair_travel_stage"] == "0" and last["left_tread"] == last["right_tread"] == "0", "Did not return to ground"
assert float(last["body_x"]) < 0 and float(last["speed"]) == 0, "Route did not settle"
clearance = min(float(r[s + "_stair_clearance"]) for r in steps for s in ("left", "right"))
error = max(float(r[s + "_stair_error"]) for r in steps for s in ("left", "right"))
gap = max(float(r[s + "_support_gap"]) for r in steps for i, s in enumerate(("left", "right"))
          if r["stair_active"] == "0" or int(r["stair_side"]) != i)
dominant = [r for r in steps if r["stair_kind"] == "0" and abs(float(r["leg_lead"])) > .15]
opposite = sum(float(r["leg_lead"]) * float(r["opposite_arm_lead"]) > 0 for r in dominant)
assert len(dominant) > 100, "Missing dominant leg motion"
if args.authored_walking:
    assert len({round(float(r["clip_time"]), 3) for r in steps}) > 40, "Terrain did not advance its shared walking source clock"
else:
    assert opposite >= .98 * len(dominant), "Arm/leg phase lost contralateral lead"
assert clearance > -.0002, f"Shoe penetrated course: {clearance}"
assert error < .01, f"Unreachable ankle: {error}"
assert gap < .005, f"Supporting shoe hovered: {gap}"
stop_frames = []
if args.descent_stop:
    entry = next(i for i, r in enumerate(rows) if int(r["stair_entries"]) > 0)
    entering = [r for r in rows[entry:] if int(r["stair_steps"]) < 3]
    assert entering and min(float(r["speed"]) for r in entering) > .05, "Entry stopped before continuing the stride"
    assert min(float(b["body_x"]) - float(a["body_x"]) for a, b in zip(rows[entry:entry + 45], rows[entry + 1:entry + 46])) > -.001, "Entry pulled the body backward"
    stop_frames = [r for r in steps if r["move_requested"] == "0" and r["stair_active"] == "0"
                   and r["left_tread"] == r["right_tread"] and r["left_tread"] in ("1", "2", "3")]
    assert len(stop_frames) >= 45, "No sustained gathered stop on an intermediate tread"
log = Path(str(args.prefix) + ".log").read_text(encoding="utf-8", errors="replace")
assert log.count("[Skinning Verify]") == args.frames, "Missing GPU skinning verification"
assert not any(s in log for s in ("VUID-", "SYNC-HAZARD", "Validation Error", "Application error")), "Renderer validation error"
images = list(args.prefix.parent.glob(args.prefix.name + ".frame*.png"))
assert len(images) == (args.frames if args.all_frames else 16), "Missing capture frames"
result = {"frames": len(rows), "max_planted_gap": gap,
          "min_complete_shoe_clearance": clearance, "max_ankle_error": error,
          "contralateral_samples": opposite, "dominant_leg_samples": len(dominant),
          "gpu_skinning_verified_frames": args.frames, "selected_frames": len(images),
          "authored_full_body_timing": args.authored_walking}
if args.descent_stop:
    result["settled_mid_descent_frames"] = len(stop_frames)
encoded = json.dumps(result, indent=2)
if args.output:
    args.output.write_text(encoded + "\n", encoding="utf-8")
print(encoded)
