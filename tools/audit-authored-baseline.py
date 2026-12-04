"""Separate exported-pose fidelity, controller timing and Idle-blend differences."""
import csv
import hashlib
import json
import math
import sys
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from PIL import Image, ImageDraw, ImageFont

root=Path(sys.argv[1] if len(sys.argv)>1 else "build/authored-baseline")
def read(path):
    return list(csv.DictReader(path.open(encoding="utf-8")))
rows=read(root/"acceptance.csv")
rendered=read(root/"authored-movement/frame.motion.csv")
original=read(root/"original-clip/frame.motion.csv")
assert len(rows)==len(rendered)==360, "Acceptance fixture/capture incomplete"
for cpu,gpu in zip(rows,rendered):
    for a,b in (("root_x","body_x"),("clip_time","clip_time"),("blend","blend"),("speed","speed")):
        assert abs(float(cpu[a])-float(gpu[b]))<1e-5, "CPU fixture does not match recorded movement"
max_error=max(float(r["blend_matrix_error"]) for r in rows)
assert max_error<1e-4, "Unexpected joint-local modification"
parked=[r for r in rows if float(r["time"])>=4 and float(r["speed"])==0]
assert parked, "No stopped actor in fixture"
first,last=parked[0],rows[-1]
assert max(abs(float(r["root_x"])-float(first["root_x"])) for r in parked)<1e-6
assert max(abs(float(r["clip_time"])-float(first["clip_time"])) for r in parked)<1e-6
def point(row,side):
    return [float(row[f"{side}_{axis}"]) for axis in "xyz"]
report={
    "reference_asset":"assets/models/character/final.glb",
    "asset_sha256":hashlib.sha256(Path("assets/models/character/final.glb").read_bytes()).hexdigest(),
    "blender_project_compared":False,
    "reference_scope":"Exported GLB only; the original Blender project is unavailable.",
    "max_joint_local_matrix_error_to_expected_idle_walk_blend":max_error,
    "max_cruise_leg_deviation_from_pure_walking_degrees":max(float(r["leg_deviation_deg"]) for r in rows[60:240]),
    "body_stops_at_seconds":float(first["time"]),
    "idle_blend_weight_remaining_when_body_stops":float(first["blend"]),
    "idle_blend_finishes_at_seconds":next(float(r["time"]) for r in parked if float(r["blend"])==0),
    "frozen_clip_time_after_body_stop":float(first["clip_time"]),
    "ankle_displacement_after_body_stop":{side:math.dist(point(first,side),point(last,side)) for side in ("left","right")},
    "final_leg_deviation_from_frozen_walking_degrees":float(last["leg_deviation_deg"]),
    "draft_stride_proxy":read(root/"acceptance.csv.stride.csv"),
    "stride_proxy_limitation":"Draft support-window sole proxies, not measured ground contacts or a no-slip test.",
    "finding":"Cruise retains authored walking. Idle blending continues to move the legs after root travel and clip time stop. The author identifies walkingEntry/walkingIdle as ending poses; they are excluded from interactive locomotion."
}
(root/"acceptance.json").write_text(json.dumps(report,indent=2)+"\n",encoding="utf-8")

time=np.array([float(r["time"]) for r in rows])
fig,axes=plt.subplots(3,1,figsize=(10,8),sharex=True,layout="constrained")
axes[0].plot(time,[float(r["speed"]) for r in rows],label="Actor speed (model units/s)")
axes[0].plot(time,[float(r["blend"]) for r in rows],label="Walking blend weight")
axes[0].legend();axes[0].set_title("Authored movement: where the remaining difference comes from")
axes[1].plot(time,[float(r["leg_deviation_deg"]) for r in rows],color="tab:orange",label="Maximum leg-joint deviation from walking at the same clip time")
axes[1].set_ylabel("Degrees");axes[1].legend()
axes[2].plot(time,[abs(float(r["left_z"])-float(r["right_z"])) for r in rows],label="Blended ankle width")
axes[2].plot(time,[abs(float(r["source_left_z"])-float(r["source_right_z"])) for r in rows],label="Pure walking ankle width")
axes[2].set_ylabel("Model units");axes[2].set_xlabel("Recorded time (seconds)");axes[2].legend()
for ax in axes:
    ax.axvline(4,color="gray",linestyle=":",label="Input release")
    ax.axvline(float(first["time"]),color="black",linestyle="--",alpha=.6)
    ax.grid(alpha=.2)
fig.savefig(root/"transition-audit.png",dpi=150);plt.close(fig)

font_path=Path("C:/Windows/Fonts/arial.ttf")
font=ImageFont.truetype(str(font_path),17) if font_path.exists() else ImageFont.load_default()
small=ImageFont.truetype(str(font_path),13) if font_path.exists() else font
sheet=Image.new("RGB",(860,1130),(20,23,29));draw=ImageDraw.Draw(sheet)
draw.text((15,10),"Raw GLB vs movement - pelvis aligned, matched clip phase",font=font,fill="white")
draw.text((15,35),"Images use nearest 60 Hz source frames; numerical audit samples exact clip time.",font=small,fill="#bbc3cd")
def crop_actor(path):
    im=Image.open(path).convert("RGB");a=np.asarray(im)
    view=a[94:606,232:979]
    mask=(view[:,:,0]>210)&(view[:,:,1]>170)&(view[:,:,2]<70)
    yy,xx=np.where(mask)
    assert len(yy), "No skeleton marker for image alignment"
    top=int(yy.min());hip_x=int(np.median(xx[yy<top+5]))+232;hip_y=top+94
    return im.crop((hip_x-190,hip_y-150,hip_x+190,hip_y+180)).resize((430,350))
for row_index,frame in enumerate((90,264,359)):
    target=float(rows[frame]["clip_time"])
    source=min(original,key=lambda r:abs(float(r["clip_time"])-target))
    source_frame=int(source["frame"]);gap=abs(float(source["clip_time"])-target)
    y=65+row_index*355
    sheet.paste(crop_actor(root/"original-clip"/f"frame.frame{source_frame}.png"),(0,y))
    sheet.paste(crop_actor(root/"authored-movement"/f"frame.frame{frame}.png"),(430,y))
    draw.rectangle((0,y,860,y+37),fill=(20,23,29))
    draw.text((10,y+3),f"Raw clip {float(source['clip_time']):.3f}s (offset {gap*1000:.1f} ms)",font=small,fill="white")
    draw.text((440,y+3),f"Movement {frame/60:.2f}s | walk weight {float(rows[frame]['blend']):.3f}",font=small,fill="white")
sheet.save(root/"phase-comparison.png")
print(json.dumps(report,indent=2))
