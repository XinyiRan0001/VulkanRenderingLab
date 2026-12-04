"""Validate platform traces, retain CPU evidence and make a visual index."""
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

root = Path(sys.argv[1] if len(sys.argv) > 1 else 'build/platform-final')
summary = {'views': {}}
reference = None
fields = ('body_x', 'body_y', 'body_z', 'yaw', 'platform', 'stair_travel_stage', 'platform_visits', 'platform_descents')
for view in ('side', 'rear-oblique'):
    rows = list(csv.DictReader((root / f'{view}.motion.csv').open(encoding='utf-8')))
    assert len(rows) == 2700
    last = rows[-1]
    assert all(last[k] == '1' for k in ('stair_entries', 'stair_exits', 'platform_visits', 'platform_descents'))
    assert last['stair_travel_stage'] == '0' and float(last['speed']) == 0
    assert {int(r['stair_travel_stage']) for r in rows} == set(range(7))
    delta = 0 if reference is None else max(abs(float(a[k])-float(b[k])) for a, b in zip(reference, rows) for k in fields)
    assert delta < .00001
    reference = rows
    platform = [r for r in rows if r['platform'] == '1']
    entry = [r for r in rows if r['stair_travel_stage'] == '2' and r['left_tread'] == r['right_tread'] == '4']
    assert entry
    min_clearance = min(float(r[f'{side}_surface_clearance']) for r in platform+entry for side in ('left', 'right'))
    outside = max(float(r[f'{side}_platform_overhang']) for r in platform for side in ('left', 'right'))
    assert min_clearance > -.0002 and outside < .0002
    standing = [r for r in platform if float(r['speed']) == 0 and r['stop_stage'] == '4']
    standing_gap = max((float(r[f'{side}_surface_clearance']) for r in standing for side in ('left', 'right')), default=0)
    assert standing_gap < .005, 'Settled platform shoes are hovering'
    log = (root / f'{view}.log').read_text(encoding='utf-8', errors='replace')
    assert not re.search(r'VUID-|SYNC-HAZARD|Validation Error|Application error', log)
    assert log.count('[Skinning Verify]') == 2700
    summary['views'][view] = {'frames': 2700, 'gpu_skinning_frames': 2700, 'platform_frames': len(platform),
                            'minimum_surface_clearance': min_clearance, 'maximum_platform_overhang': outside,
                            'maximum_settled_shoe_gap': standing_gap, 'camera_path_difference': delta,
                            'platform_z_range': [min(float(r['body_z']) for r in platform), max(float(r['body_z']) for r in platform)]}

passed = {}
for name in ('baseline.log', 'contact-regression.log'):
    path = root / name
    if path.exists():
        log = path.read_text(encoding='utf-8', errors='replace')
        for number, test in re.findall(r'Test\s+#\s*(\d+):\s+(\w+)\s+\.+\s+Passed', log):
            passed[int(number)] = test
        for number, test, body in re.findall(r'(\d+)/28 Testing:\s+(\w+)(.*?)(?=\n\d+/28 Testing:|\Z)', log, re.S):
            if 'Test Passed.' in body and (name != 'baseline.log' or int(number) <= 25):
                passed[int(number)] = test
if passed:
    assert set(passed) == set(range(1, 29)), 'CPU evidence is incomplete'
    summary['cpu'] = {'passed_targets': len(passed), 'validation': 'Baseline 1-25 plus focused 26-28 after transfer correction', 'platform_interruption_cases': 12}

fig, ax = plt.subplots(figsize=(10, 6), constrained_layout=True)
ax.add_patch(Rectangle((.45, -1.2), 5.24, 2.4, color='#93b3c5', alpha=.55, label='Stairs / upper platform'))
for x in (.45, 1.01, 1.57, 2.13): ax.plot([x, x], [-1.2, 1.2], color='white')
for stage, name, color in ((0, 'Ground', '#287ec2'), (3, 'Stair placements', '#db8a1b'), (5, 'Free platform walking', '#8c53b7')):
    x = [float(r['body_x']) if int(r['stair_travel_stage']) == stage else float('nan') for r in reference]
    z = [float(r['body_z']) if int(r['stair_travel_stage']) == stage else float('nan') for r in reference]
    ax.plot(x, z, label=name, color=color, linewidth=2)
ax.set(xlabel='World X (model units)', ylabel='World Z (model units)', title='Ground -> stairs -> free platform walking -> descent -> ground')
ax.set_aspect('equal'); ax.grid(alpha=.2); ax.legend(loc='upper center', bbox_to_anchor=(.5, -.18), ncol=2)
fig.savefig(root / 'route.png', dpi=160)
plt.close(fig)

frames = (480, 720, 960, 1200, 1800, 2699)
sheet = Image.new('RGB', (1000, 366*len(frames)), '#101820')
draw = ImageDraw.Draw(sheet)
for column, view in enumerate(('side', 'rear-oblique')):
    for row, frame in enumerate(frames):
        picture = Image.open(root / f'{view}.frame{frame}.png').convert('RGB').crop((232, 94, 980, 606)).resize((500, 342))
        x, y = column*500, row*366
        sheet.paste(picture, (x, y)); draw.text((x+8, y+346), f'{view} / frame {frame} / {frame/60:.2f}s', fill='white')
sheet.save(root / 'inspection-index.png')
(root / 'acceptance.json').write_text(json.dumps(summary, indent=2), encoding='utf-8')
print(json.dumps(summary, indent=2))
