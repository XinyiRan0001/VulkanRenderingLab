"""Validate native free navigation and summarize the actual shared-scene path."""
import csv
import json
import re
import sys
from pathlib import Path
from PIL import Image, ImageDraw
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.patches import Rectangle

root = Path(sys.argv[1] if len(sys.argv) > 1 else 'build/free-stairs-final')
summary = {}
reference = None
fields = ('body_x', 'body_y', 'body_z', 'yaw', 'stair_travel_stage', 'navigation_waypoint', 'stair_entries')
for view in ('side', 'rear-oblique'):
    rows = list(csv.DictReader((root / f'{view}.motion.csv').open(encoding='utf-8')))
    expected_frames = 3300 if 'platform' in rows[0] else 2700
    assert len(rows) == expected_frames
    last = rows[-1]
    assert last['stair_entries'] == '1' and last['stair_exits'] == '0'
    assert last['navigation_waypoint'] == '5' and last['stair_travel_stage'] == '3'
    assert last['left_tread'] == last['right_tread'] == '1' and last['stair_active'] == '0'
    assert all(row['stair_entries'] == '0' for row in rows if int(row['navigation_waypoint']) < 5)
    delta = 0 if reference is None else max(abs(float(a[key])-float(b[key])) for a, b in zip(reference, rows) for key in fields)
    assert delta < .00001, 'Camera affected navigation'
    reference = rows
    log = (root / f'{view}.log').read_text(encoding='utf-8', errors='replace')
    assert not re.search(r'VUID-|SYNC-HAZARD|Validation Error|Application error', log)
    assert log.count('[Skinning Verify]') == expected_frames
    summary[view] = {'frames': len(rows), 'gpu_skinning_frames': expected_frames, 'entries': 1,
                     'entries_during_bypass': 0, 'final_tread': 1, 'camera_path_difference': delta,
                     'x_range': [min(float(r['body_x']) for r in rows), max(float(r['body_x']) for r in rows)],
                     'z_range': [min(float(r['body_z']) for r in rows), max(float(r['body_z']) for r in rows)]}

fig, ax = plt.subplots(figsize=(9, 7), constrained_layout=True)
ax.set_facecolor('#f2f5f7')
ax.add_patch(Rectangle((.45, -1.2), 5.24 if 'platform' in reference[0] else 3.44, 2.4, color='#466a7d', alpha=.7, label='Staircase'))
for x in (.45, 1.01, 1.57, 2.13):
    ax.plot([x, x], [-1.2, 1.2], color='white', linewidth=1)
ax.add_patch(Rectangle((-1.2, -.55), .9, 1.1, fill=False, edgecolor='#26854c', linewidth=2, label='Bottom entrance'))
for stage, name, color in ((0, 'Free ground movement', '#287ec2'), (1, 'Approach', '#d18b16'), (2, 'Transfer', '#9c4abc'), (3, 'Stair placement', '#26854c')):
    points = [r for r in reference if int(r['stair_travel_stage']) == stage]
    if points:
        ax.plot([float(r['body_x']) for r in points], [float(r['body_z']) for r in points], color=color, linewidth=2, label=name)
ax.scatter([-1.8], [0], color='#287ec2', s=45)
ax.annotate('Start', (-1.8, 0), xytext=(-2.8, .3), arrowprops={'arrowstyle': '->'})
ax.scatter([float(last['body_x'])], [float(last['body_z'])], color='#26854c', s=45)
ax.set(xlabel='World X (model units)', ylabel='World Z (model units)', title='Free movement around the staircase, then automatic entry')
ax.set_aspect('equal'); ax.grid(alpha=.2); ax.legend(loc='upper left', fontsize=9)
fig.savefig(root / 'route.png', dpi=160)
plt.close(fig)

frames = (240, 720, 1260, 1800, expected_frames-1)
sheet = Image.new('RGB', (1000, 366*len(frames)), '#101820')
draw = ImageDraw.Draw(sheet)
for column, view in enumerate(('side', 'rear-oblique')):
    for row, frame in enumerate(frames):
        picture = Image.open(root / f'{view}.frame{frame}.png').convert('RGB')
        picture = picture.crop((232, 94, 980, 606)).resize((500, 342))
        x, y = column*500, row*366
        sheet.paste(picture, (x, y))
        draw.text((x+8, y+346), f'{view} / frame {frame} / {frame/60:.2f}s', fill='white')
sheet.save(root / 'inspection-index.png')
(root / 'acceptance.json').write_text(json.dumps(summary, indent=2), encoding='utf-8')
print(json.dumps(summary, indent=2))
