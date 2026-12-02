"""Compare valid bilinear hit history with nearest history at identical poses."""
from array import array
import csv
import json
import re
from pathlib import Path
import statistics
import sys

root = Path(sys.argv[1])


def read(name, suffix):
    values = array('f')
    values.frombytes((root / f'{name}.{suffix}.f32').read_bytes())
    if sys.byteorder != 'little':
        values.byteswap()
    return values


report = {'quality': {}, 'timing': {}}
boundaries = []
for path in root.glob('*.log'):
    if path.name.startswith('timing-'):
        continue
    for line in path.read_text(errors='replace').splitlines():
        if '[Reflection Hit Motion Verify]' not in line:
            continue
        match = re.search(r'attempted=(\d+).*threshold_boundary=(\d+)', line)
        assert match, 'Missing numerical verification coverage: ' + str(path)
        attempts, excluded = map(int, match.groups())
        assert excluded <= max(16, attempts // 100), 'Excess validity-cutoff exclusions: ' + str(path)
        boundaries.append(excluded)
assert boundaries
report['verification'] = {'frames': len(boundaries), 'threshold_max': max(boundaries), 'threshold_total': sum(boundaries)}
for frame in (8, 16, 24, 32):
    prefix = f'frame{frame}-'
    reference = read(prefix + 'reference', 'raw')
    hit = read(prefix + 'reference', 'hit')
    old_hit = read(prefix + 'reference', 'previous-hit')
    metadata = {name: json.loads((root / f'{prefix}{name}.json').read_text())
                for name in ('nearest', 'bilinear', 'reference')}
    assert metadata['bilinear']['history_sampling'] == 'bilinear'
    assert metadata['nearest']['history_sampling'] == 'nearest'
    assert metadata['reference']['samples'] == 256 and not metadata['reference']['temporal_enabled']
    for key in ('inverseProjection', 'inverseView', 'object_offset'):
        assert metadata['nearest'][key] == metadata['bilinear'][key] == metadata['reference'][key], key
    assert (root / f'{prefix}nearest.raw.f32').read_bytes() == (root / f'{prefix}bilinear.raw.f32').read_bytes()
    rough = [i for i in range(0, len(reference), 4) if abs(reference[i + 3]) > .1]
    regions = {'all_rough': rough,
               'moving_hit': [i for i in rough if hit[i + 3] >= 2],
               'newly_revealed': [i for i in rough if old_hit[i + 3] >= 2 and hit[i + 3] < 2]}
    result = {}
    for region, indices in regions.items():
        assert indices
        result[region] = {'pixels': len(indices)}
        for output in ('temporal', 'filtered'):
            metrics = {}
            for name in ('nearest', 'bilinear'):
                values = read(prefix + name, output)
                assert len(values) == len(reference)
                errors = [values[i + k] - reference[i + k] for i in indices for k in range(3)]
                metrics[name + '_mse'] = statistics.fmean(e * e for e in errors)
                metrics[name + '_mae'] = statistics.fmean(abs(e) for e in errors)
            metrics['bilinear_to_nearest_mse'] = metrics['bilinear_mse'] / metrics['nearest_mse']
            result[region][output] = metrics
            print(frame, region, output, f"MSE ratio={metrics['bilinear_to_nearest_mse']:.4f}")
    report['quality'][str(frame)] = result
for suffix in ('raw', 'temporal', 'filtered'):
    assert (root / f'inactive-nearest.{suffix}.f32').read_bytes() == (root / f'inactive-bilinear.{suffix}.f32').read_bytes(), 'Inactive sampler changed output'
assert (root / 'frame32-nearest.temporal.f32').read_bytes() != (root / 'frame32-bilinear.temporal.f32').read_bytes(), 'Bilinear branch had no effect'
for mode in ('nearest', 'bilinear'):
    pooled = []
    runs = []
    for path in sorted(root.glob(f'timing-*-{mode}.csv')):
        with path.open(newline='') as stream:
            rows = [row for row in csv.DictReader(stream) if int(row['frame']) >= 32]
        assert len(rows) >= 120
        pooled.extend(rows)
        runs.append({'file': path.name, 'temporal_median_ms': statistics.median(float(row['temporal_ms']) for row in rows),
                     'total_median_ms': statistics.median(float(row['total_ms']) for row in rows)})
    assert len(pooled) >= 240
    metrics = {'samples': len(pooled), 'runs': runs}
    for key in ('trace_ms', 'temporal_ms', 'spatial_ms', 'total_ms'):
        values = sorted(float(row[key]) for row in pooled)
        assert all(value > 0 for value in values)
        metrics[key] = {'median': statistics.median(values), 'p95': values[int(.95 * (len(values) - 1))]}
    report['timing'][mode] = metrics
    print('GPU', mode, json.dumps(metrics))
# All image pixels remain in quality metrics, including numerical verification boundaries.
(root / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
