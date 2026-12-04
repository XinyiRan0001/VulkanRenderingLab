"""Summarize identical-input control metrics and native handling recordings."""
import csv
import json
import re
import sys
from pathlib import Path
from PIL import Image, ImageDraw
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt

root = Path(sys.argv[1] if len(sys.argv) > 1 else 'build/handling-final')
metrics = {r['case']: r for r in csv.DictReader((root / 'metrics.csv').open(encoding='utf-8'))}
baseline_path = root / 'baseline.csv'
baseline = {r['case']: r for r in csv.DictReader(baseline_path.open(encoding='utf-8'))} if baseline_path.exists() else {}
summary = {'turns': {}, 'entrances': {}, 'platform_edges': {}, 'native': {}}
for angle in (90, 180):
    name = f'turn-{angle}'; row = metrics[name]
    current = {k: float(row[k]) for k in ('overshoot', 'heading_seconds', 'stop_distance')}
    assert current['overshoot'] < (.9 if angle == 90 else .6)
    assert current['heading_seconds'] < (1.1 if angle == 90 else 1.8)
    if name in baseline:
        before = {k: float(baseline[name][k]) for k in current}
        assert current['overshoot'] < before['overshoot']*.5
        assert current['heading_seconds'] < before['heading_seconds']*.75
        assert current['stop_distance'] < before['stop_distance']+.05
        summary['turns'][str(angle)] = {'before': before, 'after': current}
    else:
        summary['turns'][str(angle)] = {'after': current}
for name, row in metrics.items():
    assert float(row['clearance']) > -.0002
    if name.startswith('entry-') or name == 'blocked-alignment':
        elapsed = float(row['entry_seconds']); assert 0 < elapsed < (4 if name == 'blocked-alignment' else 3)
        summary['entrances'][name] = {'entry_seconds': elapsed, 'previously_entered': float(baseline[name]['entry_seconds']) > 0 if name in baseline else None}
    if name.startswith('platform-'):
        edge = {k: float(row[k]) for k in ('stationary_foot_travel', 'restarts', 'departure')}
        assert edge['stationary_foot_travel'] < .01 and edge['restarts'] == 0 and edge['departure'] > .3
        summary['platform_edges'][name] = edge

for scenario, count in (('turns', 1080), ('platform', 2700)):
    rows = list(csv.DictReader((root / f'{scenario}.motion.csv').open(encoding='utf-8')))
    assert len(rows) == count and float(rows[-1]['speed']) == 0 and rows[-1]['stop_stage'] == '4'
    log = (root / f'{scenario}.log').read_text(encoding='utf-8', errors='replace')
    assert log.count('[Skinning Verify]') == count
    assert not re.search(r'VUID-|SYNC-HAZARD|Validation Error|Application error', log)
    if scenario == 'turns': assert all(r['stair_entries'] == '0' for r in rows)
    else:
        assert rows[-1]['platform_visits'] == rows[-1]['platform_descents'] == rows[-1]['stair_exits'] == '1'
        platform = [r for r in rows if r['platform'] == '1']
        assert max(float(r[f'{s}_platform_overhang']) for r in platform for s in ('left', 'right')) < .0002
        assert min(float(r[f'{s}_surface_clearance']) for r in platform for s in ('left', 'right')) > -.0002
    summary['native'][scenario] = {'frames': count, 'gpu_skinning_frames': count, 'final_ground_stop': True}
regression = root / 'regression.log'
if regression.exists():
    assert '100% tests passed, 0 tests failed out of 29' in regression.read_text(encoding='utf-8', errors='replace')
    summary['passed_ctest_targets'] = 29

if baseline:
    fig, axes = plt.subplots(1, 2, figsize=(10, 4.5), constrained_layout=True)
    for ax, key, title, ylabel in zip(axes, ('overshoot', 'heading_seconds'), ('Travel in previous direction', 'Time to within 15 degrees of heading'), ('Model units', 'Seconds')):
        x = (0, 1)
        before = [summary['turns'][str(a)]['before'][key] for a in (90, 180)]
        after = [summary['turns'][str(a)]['after'][key] for a in (90, 180)]
        ax.bar([v-.18 for v in x], before, .36, color='#9aa7b4', label='Before')
        ax.bar([v+.18 for v in x], after, .36, color='#258f83', label='After')
        for i, (a, b) in enumerate(zip(before, after)):
            ax.text(i-.18, a, f'{a:.2f}', ha='center', va='bottom')
            ax.text(i+.18, b, f'{b:.2f}', ha='center', va='bottom')
        ax.set(xticks=x, xticklabels=('90-degree turn', '180-degree reversal'), ylabel=ylabel, title=title)
        ax.set_ylim(0, max(before)*1.2); ax.grid(axis='y', alpha=.2); ax.set_axisbelow(True)
    axes[0].legend(); fig.suptitle('Identical input at 60 Hz; authored animation keys unchanged')
    fig.savefig(root / 'comparison.png', dpi=160); plt.close(fig)

frames = {'turns': (30, 45, 60, 90, 240, 720), 'platform': (600, 720, 840, 960, 1200, 2699)}
sheet = Image.new('RGB', (1000, 366*6), '#101820'); draw = ImageDraw.Draw(sheet)
for column, scenario in enumerate(('turns', 'platform')):
    for row, frame in enumerate(frames[scenario]):
        picture = Image.open(root / f'{scenario}.frame{frame}.png').convert('RGB').crop((232, 94, 980, 606)).resize((500, 342))
        x, y = column*500, row*366; sheet.paste(picture, (x, y))
        draw.text((x+8, y+346), f'{scenario} / frame {frame} / {frame/60:.2f}s', fill='white')
sheet.save(root / 'inspection-index.png')
(root / 'acceptance.json').write_text(json.dumps(summary, indent=2), encoding='utf-8')
print(json.dumps(summary, indent=2))
