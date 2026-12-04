"""Validate native continuous-stair traces and create an inspection index."""
import csv
import json
import re
import sys
from pathlib import Path
from PIL import Image, ImageDraw

root = Path(sys.argv[1] if len(sys.argv) > 1 else 'build/continuous-stairs-final')
summary = {}
reference = None
fields = ['body_x', 'body_y', 'body_z', 'yaw', 'stair_travel_stage', 'stair_entries', 'stair_exits']
for view in ('side', 'front'):
    rows = list(csv.DictReader((root / f'{view}.motion.csv').open(encoding='utf-8')))
    assert len(rows) == 1800
    assert rows[-1]['stair_entries'] == rows[-1]['stair_exits'] == '1'
    assert rows[-1]['stair_travel_stage'] == '0' and rows[-1]['stop_stage'] == '4'
    assert float(rows[-1]['speed']) == 0
    assert {int(row['stair_travel_stage']) for row in rows} == set(range(7 if 'platform' in rows[0] else 5))
    delta = 0 if reference is None else max(abs(float(a[key])-float(b[key])) for a, b in zip(reference, rows) for key in fields)
    assert delta < .00001, 'Camera changed physical route'
    reference = rows
    log = (root / f'{view}.log').read_text(encoding='utf-8', errors='replace')
    assert not re.search(r'VUID-|SYNC-HAZARD|Validation Error|Application error', log)
    verified = log.count('[Skinning Verify]')
    assert verified == len(rows)
    steps = [row for row in rows if row['stair_travel_stage'] == '3']
    clearance = min(float(row[f'{side}_stair_clearance']) for row in steps for side in ('left', 'right'))
    assert clearance > -.0002
    stages = {}
    for stage, name in enumerate(('Ground', 'Approach', 'Entry', 'Steps', 'Exit', 'Platform', 'DescentApproach')):
        frames = [int(row['frame']) for row in rows if int(row['stair_travel_stage']) == stage]
        if not frames: continue
        stages[name] = {'first_frame': min(frames), 'last_frame': max(frames), 'frame_count': len(frames)}
    summary[view] = {'frames': len(rows), 'gpu_skinning_frames': verified, 'entries': 1, 'exits': 1,
                     'minimum_stair_triangle_clearance': clearance, 'camera_motion_delta': delta, 'stages': stages}

frames = (0, 240, 360, 1140, 1260)
sheet = Image.new('RGB', (1000, 366*len(frames)), '#101820')
draw = ImageDraw.Draw(sheet)
for column, view in enumerate(('side', 'front')):
    for row, frame in enumerate(frames):
        picture = Image.open(root / f'{view}.frame{frame}.png').convert('RGB')
        picture = picture.crop((232, 94, 980, 606)).resize((500, 342))
        x, y = column*500, row*366
        sheet.paste(picture, (x, y))
        draw.text((x+8, y+346), f'{view} / frame {frame} / {frame/60:.2f}s', fill='white')
sheet.save(root / 'inspection-index.png')
(root / 'acceptance.json').write_text(json.dumps(summary, indent=2), encoding='utf-8')
print(json.dumps(summary, indent=2))
