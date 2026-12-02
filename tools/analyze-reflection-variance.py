"""Matched fixed/spatial/temporal budget study and moment/disocclusion controls."""
import csv
import json
from pathlib import Path
import re
import sys
import numpy as np

root = Path(sys.argv[1])
methods = ('fixed', 'spatial', 'temporal')


def read(name, suffix):
    return np.fromfile(root / f'{name}.{suffix}.f32', dtype='<f4').reshape(-1, 4)


def meta(name):
    return json.loads((root / f'{name}.json').read_text())


report = {'quality': {}, 'timing': {}, 'controls': {}}
frames = 0
for path in root.glob('*.log'):
    if path.name.startswith('timing-'):
        continue
    text = path.read_text(errors='replace')
    assert not re.search(r'VUID-|SYNC-HAZARD|Validation Error|Application error', text), path
    rows = re.findall(r'\[Reflection Moments Verify\] reused=(\d+) reset=(\d+) recurrence=OK geometry=OK', text)
    assert rows, path
    frames += len(rows)
    for attempts, excluded in re.findall(r'attempted=(\d+).*threshold_boundary=(\d+)', text):
        assert int(excluded) <= max(16, int(attempts) // 100), path
report['controls']['verified_frames'] = frames

for frame in (8, 16, 32):
    prefix = f'frame{frame}-'
    ref = read(prefix + 'reference', 'raw')
    hit = read(prefix + 'reference', 'hit')
    previous_hit = read(prefix + 'reference', 'previous-hit')
    camera = meta(prefix + 'reference')
    rough = abs(ref[:, 3]) > .1
    masks = {'all_rough': rough, 'moving_hit': rough & (hit[:, 3] >= 2),
             'newly_revealed': rough & (hit[:, 3] < 2) & (previous_hit[:, 3] >= 2)}
    result = {}
    for budget in (2, 4):
        measurement = {}
        for method in methods:
            name = prefix + f'{budget}-{method}'
            m = meta(name)
            assert m['samples'] == budget and m['adaptive_sampling'] == (method != 'fixed')
            assert m['adaptive_score'] == ('spatial' if method == 'spatial' else 'temporal')
            for key in ('inverseProjection', 'inverseView', 'object_offset'):
                assert m[key] == camera[key], (name, key)
            samples = read(name, 'sampling')
            assert np.array_equal(samples[:, 2] > .5, rough)
            assert samples[:, 0].sum(dtype=np.float64) == int(rough.sum()) * budget
            assert np.isfinite(samples).all()
            moments = read(name, 'moments')
            assert np.isfinite(moments).all()
            if method == 'temporal':
                assert (moments[rough, 2] >= 1).all() and moments[:, 2].max() <= 32
                assert moments[:, 2].max() > 1
            else:
                assert (moments == 0).all()
        for region, mask in masks.items():
            assert mask.any(), (frame, region)
            measurement[region] = {'pixels': int(mask.sum())}
            for output in ('raw', 'temporal', 'filtered'):
                errors = {}
                for method in methods:
                    values = read(prefix + f'{budget}-{method}', output)
                    assert np.isfinite(values).all()
                    errors[method] = float(np.mean((values[mask, :3].astype(np.float64) - ref[mask, :3]) ** 2))
                measurement[region][output] = {'mse': errors,
                    'temporal_over_fixed': errors['temporal'] / errors['fixed'],
                    'temporal_over_spatial': errors['temporal'] / errors['spatial']}
        result[str(budget)] = measurement
        print(frame, budget, 'moving filtered', measurement['moving_hit']['filtered'])
    report['quality'][str(frame)] = result

for output in ('raw', 'temporal', 'filtered'):
    assert len({(root / f'control-{method}.{output}.f32').read_bytes() for method in methods}) == 1, '1-spp control changed'
assert meta('rebuild')['adaptive_score'] == 'temporal' and meta('rebuild')['adaptive_sampling']
assert (read('disabled', 'moments')[read('disabled', 'sampling')[:, 2] > .5, 2] == 1).all()

before = read('step-temporal.frame4', 'hit')
after = read('step-temporal.frame5', 'hit')
rough = abs(read('step-temporal.frame5', 'raw')[:, 3]) > .1
revealed = rough & (before[:, 3] >= 2) & (after[:, 3] < 2)
assert revealed.any()
moments = read('step-temporal.frame5', 'moments')
samples = read('step-temporal.frame5', 'sampling')
assert (moments[revealed, 2] == 1).all() and (moments[revealed, 3] == 0).all()
assert (samples[revealed, 1] == 16).all(), 'Newly revealed pixels did not get immediate invalid-history priority'
report['controls']['step_newly_revealed'] = int(revealed.sum())

stationary = []
for frame in (1, 32, 64):
    name = f'stationary.frame{frame}'
    m = read(name, 'moments')
    mask = read(name, 'sampling')[:, 2] > .5
    assert np.isfinite(m).all()
    # Constant per-pixel input: no spatial-detail term should create temporal variance.
    variance = np.maximum(0, m[mask, 1].astype(np.float64) - m[mask, 0].astype(np.float64) ** 2)
    relative = variance / np.maximum(1e-8, m[mask, 0].astype(np.float64) ** 2)
    assert float(relative.max()) < 1e-4, 'Fixed-input temporal variance did not settle near rounding error'
    stationary.append({'frame': frame, 'max_age': float(m[:, 2].max()), 'maximum_relative_variance': float(relative.max())})
    if frame > 1:
        assert (root / f'{name}.raw.f32').read_bytes() == (root / 'stationary.frame1.raw.f32').read_bytes(), 'Fixed input changed'
assert stationary[-1]['max_age'] == 32
report['controls']['stationary'] = stationary

for budget in (2, 4):
    for method in methods:
        runs = []
        pooled = []
        for path in sorted(root.glob(f'timing-*-{budget}-{method}.csv')):
            with path.open(newline='') as handle:
                rows = list(csv.DictReader(handle))[32:]
            assert len(rows) >= 120
            values = np.array([[float(row[k]) for k in ('trace_ms', 'temporal_ms', 'spatial_ms', 'total_ms')] for row in rows])
            assert np.isfinite(values).all() and (values >= 0).all()
            pooled.append(values)
            runs.append({'file': path.name, 'trace_median_ms': float(np.median(values[:, 0]))})
        assert len(runs) == 2
        values = np.concatenate(pooled)
        result = {'samples': len(values), 'runs': runs}
        for i, key in enumerate(('trace_ms', 'temporal_ms', 'spatial_ms', 'total_ms')):
            result[key] = {'median': float(np.median(values[:, i])), 'p95': float(np.quantile(values[:, i], .95))}
        report['timing'][f'{budget}-{method}'] = result
        print('GPU', budget, method, result)
(root / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
