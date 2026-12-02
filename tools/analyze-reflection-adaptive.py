"""Compare fixed and adaptive GGX attempt budgets against matching pose references."""
import csv
import json
from pathlib import Path
import re
import sys
import numpy as np

root = Path(sys.argv[1])


def read(name, suffix):
    return np.fromfile(root / f'{name}.{suffix}.f32', dtype='<f4').reshape(-1, 4)


def meta(name):
    return json.loads((root / f'{name}.json').read_text())


report = {'quality': {}, 'timing': {}, 'verification': {}}
verified = 0
for path in root.glob('*.log'):
    if path.name.startswith('timing-'):
        continue
    log = path.read_text(errors='replace')
    assert not re.search(r'VUID-|SYNC-HAZARD|Validation Error|Application error', log), path
    rows = re.findall(r'\[Reflection Sampling Verify\] adaptive=(\d+) eligible=(\d+) samples=(\d+) maximum=(\d+) budget=OK', log)
    assert rows, path
    verified += len(rows)
    for attempts, excluded in re.findall(r'attempted=(\d+).*threshold_boundary=(\d+)', log):
        assert int(excluded) <= max(16, int(attempts) // 100), path
report['verification']['frames'] = verified
assert meta('heatmap')['adaptive_sampling'], 'Policy lost during resize'
for frame in (8, 16, 32):
    prefix = f'frame{frame}-'
    reference = read(prefix + 'reference', 'raw')
    hit = read(prefix + 'reference', 'hit')
    old_hit = read(prefix + 'reference', 'previous-hit')
    camera = meta(prefix + 'reference')
    rough = np.abs(reference[:, 3]) > .1
    masks = {'all_rough': rough, 'moving_hit': rough & (hit[:, 3] >= 2),
             'newly_revealed': rough & (hit[:, 3] < 2) & (old_hit[:, 3] >= 2)}
    result = {}
    for budget in (1, 2, 4):
        fixed_name = prefix + f'{budget}-off'
        adaptive_name = prefix + f'{budget}-on'
        for name in (fixed_name, adaptive_name):
            m = meta(name)
            assert m['samples'] == budget and m['adaptive_sampling'] == name.endswith('-on')
            for key in ('inverseProjection', 'inverseView', 'object_offset'):
                assert m[key] == camera[key], (name, key)
            assert m['phase'] == frame - 1
            sampling = read(name, 'sampling')
            assert np.array_equal(sampling[:, 2] > .5, rough)
            assert sampling[:, 0].sum(dtype=np.float64) == int(rough.sum()) * budget
            assert np.isfinite(sampling).all()
            assert np.equal(sampling[:, :2], np.floor(sampling[:, :2])).all()
            if m['adaptive_sampling']:
                assert ((sampling[:, 1] >= 0) & (sampling[:, 1] <= 16)).all()
                image = sampling.reshape(m['height'], m['width'], 4)
                for y in range(0, m['height'], 8):
                    for x in range(0, m['width'], 8):
                        tile = np.zeros((8, 8, 4), dtype=np.int64)
                        block = image[y:y+8, x:x+8]
                        tile[:block.shape[0], :block.shape[1]] = block.astype(np.int64)
                        lanes = tile.reshape(64, 4)
                        order = sorted(range(64), key=lambda lane: (lane + m['phase']) % 64)
                        weights = lanes[order, 1]
                        total = max(int(weights.sum()), 1)
                        extra = int(lanes[:, 2].sum()) * (budget - 1)
                        boundaries = np.concatenate(([0], np.cumsum(weights)))
                        expected = (lanes[order, 2] > 0) * (1 + np.diff(extra * boundaries // total))
                        assert np.array_equal(lanes[order, 0], expected), (name, x, y)
        if budget == 1:
            for suffix in ('raw', 'temporal', 'filtered'):
                assert (root / f'{fixed_name}.{suffix}.f32').read_bytes() == (root / f'{adaptive_name}.{suffix}.f32').read_bytes(), '1 spp control changed'
        measurement = {}
        for region, mask in masks.items():
            assert mask.any(), (frame, region)
            measurement[region] = {'pixels': int(mask.sum())}
            for output in ('raw', 'temporal', 'filtered'):
                errors = {}
                for mode in ('off', 'on'):
                    values = read(prefix + f'{budget}-{mode}', output)
                    assert np.isfinite(values).all()
                    difference = values[mask, :3].astype(np.float64) - reference[mask, :3]
                    errors[mode] = float(np.mean(difference ** 2))
                measurement[region][output] = {'fixed_mse': errors['off'], 'adaptive_mse': errors['on'],
                                               'ratio': errors['on'] / errors['off']}
        counts = read(adaptive_name, 'sampling')[rough, 0]
        unique, frequencies = np.unique(counts, return_counts=True)
        measurement['histogram'] = {str(int(n)): int(c) for n, c in zip(unique, frequencies)}
        result[str(budget)] = measurement
        print(frame, budget, 'moving filtered ratio', measurement['moving_hit']['filtered']['ratio'])
    report['quality'][str(frame)] = result

for budget, mode in ((1, 'off'), (2, 'off'), (4, 'off'), (2, 'on'), (4, 'on')):
    runs = []
    pooled = []
    for path in sorted(root.glob(f'timing-*-{budget}-{mode}.csv')):
        with path.open(newline='') as handle:
            rows = list(csv.DictReader(handle))[32:]
        assert len(rows) >= 120, path
        values = np.array([[float(row[k]) for k in ('trace_ms', 'temporal_ms', 'spatial_ms', 'total_ms')] for row in rows])
        assert np.isfinite(values).all() and (values >= 0).all()
        pooled.append(values)
        runs.append({'file': path.name, 'trace_median_ms': float(np.median(values[:, 0]))})
    assert len(runs) == 2
    values = np.concatenate(pooled)
    result = {'samples': len(values), 'runs': runs}
    for i, key in enumerate(('trace_ms', 'temporal_ms', 'spatial_ms', 'total_ms')):
        result[key] = {'median': float(np.median(values[:, i])), 'p95': float(np.quantile(values[:, i], .95))}
    report['timing'][f'{budget}-{mode}'] = result
    print('GPU', budget, mode, result)
(root / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
