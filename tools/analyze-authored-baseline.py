"""Check native clip timing and unadapted movement; CPU tests compare every joint."""
import csv
import json
import sys
from pathlib import Path

root=Path(sys.argv[1])
report={}
for name,count in (("original-clip",150),("authored-movement",360)):
    rows=list(csv.DictReader((root/name/"frame.motion.csv").open()))
    assert [int(r["frame"]) for r in rows]==list(range(count)), "Incomplete capture"
    assert all(int(r["start_stage"])==0 and int(r["stop_stage"])==0 for r in rows), "Procedural gait planner entered the authored baseline"
    assert all(float(r["left_weight"])==0 and float(r["right_weight"])==0 for r in rows), "Foot locking entered the authored baseline"
    if name=="original-clip":
        assert all(int(r["source_preview"])==1 for r in rows), "Original clip mode changed"
        assert all(abs(float(r[k]))<1e-7 for r in rows for k in ("body_x","body_y","body_z","speed")), "Original clip moved actor"
        duration=1.875
        error=max(abs(float(r["clip_time"])-min(int(r["frame"])/60,duration)) for r in rows)
        assert error<.0001, "Original clip timing changed or endpoint wrapped"
        report[name]=dict(frames=count,fps=60,seconds=count/60,clip_seconds=duration,timing_error=error,holds_authored_endpoint=True)
    else:
        assert all(int(r["source_preview"])==0 for r in rows), "Movement remained in preview"
        assert float(rows[-1]["speed"])==0 and float(rows[-1]["blend"])==0, "Authored movement failed to settle"
        # Native full-input pace after the controller acceleration interval.
        advanced=sum((float(b["clip_time"])-float(a["clip_time"]))%(1.875-10/24) for a,b in zip(rows[60:239],rows[61:240]))
        assert abs(advanced-179/60)<.0002, "Authored cruise changed native clip playback speed"
        report[name]=dict(frames=count,fps=60,seconds=count/60,root_travel=float(rows[-1]["body_x"]),procedural_adaptation=False)
(root/"report.json").write_text(json.dumps(report,indent=2)+"\n")
print(json.dumps(report,indent=2))
