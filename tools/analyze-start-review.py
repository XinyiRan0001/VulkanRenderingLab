"""Check rendered short-tap, full first-step and turned restart traces."""
import csv
import json
import re
import sys
from pathlib import Path

root = Path(sys.argv[1])
mode = sys.argv[2] if len(sys.argv)>2 else "Start"
rows = list(csv.DictReader((root / "frame.motion.csv").open()))
count=408 if mode == "Turn" else 432
assert [int(r["frame"]) for r in rows] == list(range(count)), "Incomplete capture"
ground = float(re.search(r"ground=([-\d.]+)", (root / "renderer.log").read_text()).group(1))
penetration = max(0, max(ground - float(r[f"{side}_y"]) for r in rows for side in ("left", "right")))
assert penetration < .0005, "Sole penetrated floor"
if mode == "Turn":
    for end in (251,407):
        assert int(rows[end]["stop_stage"]) == 4 and float(rows[end]["speed"]) == 0 and float(rows[end]["yaw_rate"]) == 0, "Turn-stop did not settle"
    acceleration=max(abs(float(b["yaw_rate"])-float(a["yaw_rate"]))*60 for a,b in zip(rows,rows[1:]))
    assert acceleration < 3.61, "Turn angular speed jumped"
    assert float(rows[132]["yaw_rate"]) > .5, "Rotation stopped abruptly on release"
    report=dict(frames=count,fps=60,seconds=count/60,max_sole_penetration=penetration,max_angular_acceleration=acceleration,completed_stops=2)
    (root / "report.json").write_text(json.dumps(report,indent=2)+"\n")
    print(json.dumps(report,indent=2))
    sys.exit(0)
for begin, end in ((96, 168), (258, 330)):
    active = rows[begin:end]
    assert {0, 1, 2} <= {int(r["start_stage"]) for r in active}, "Missing first-step/handoff/walking stages"
    assert float(active[-1]["speed"]) > 1, "Cruise speed not reached"
for end in (95, 257, 431):
    assert int(rows[end]["stop_stage"]) == 4 and float(rows[end]["speed"]) == 0 and float(rows[end]["blend"]) == 0, "Stop failed to settle"
first = next(r for r in rows[1:8] if int(r["start_stage"]) == 1)
assert int(rows[8]["start_stage"]) == 0 and int(rows[8]["stop_swing"]) == int(first["start_swing"]), "Short tap changed landing foot"
report = dict(frames=432, fps=60, seconds=7.2, max_sole_penetration=penetration,
    completed_stops=3, completed_full_starts=2, short_tap_same_landing_foot=True,
    first_swing_sides=sorted({int(r["start_swing"]) for r in rows if int(r["start_stage"]) == 1}))
(root / "report.json").write_text(json.dumps(report, indent=2) + "\n")
print(json.dumps(report, indent=2))
