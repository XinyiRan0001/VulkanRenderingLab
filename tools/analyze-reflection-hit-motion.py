"""Finite-reference quality, disocclusion proxy and uninstrumented GPU timings."""
from array import array
import csv
import json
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


def quality(prefix):
    reference = read(prefix + 'reference', 'raw')
    hit = read(prefix + 'reference', 'hit')
    previous = read(prefix + 'reference', 'previous-hit')
    assert len(reference) == len(hit) == len(previous)
    assert (root / (prefix + 'baseline.raw.f32')).read_bytes() == (root / (prefix + 'hit.raw.f32')).read_bytes(), 'A/B raw samples differ'
    metadata = [json.loads((root / (prefix + name + '.json')).read_text()) for name in ('baseline', 'hit', 'reference')]
    assert metadata[1]['hit_reprojection'] and not metadata[0]['hit_reprojection']
    for key in ('inverseProjection', 'inverseView', 'object_offset'):
        assert metadata[0][key] == metadata[1][key] == metadata[2][key], 'Mismatched pose/camera: ' + key
    rough = [i for i in range(0, len(reference), 4) if abs(reference[i + 3]) > .1]
    regions = {
        'all_rough': rough,
        'moving_ideal_hit': [i for i in rough if hit[i + 3] >= 2],
        'newly_revealed': [i for i in rough if previous[i + 3] >= 2 and hit[i + 3] < 2],
    }
    result = {}
    for region, indices in regions.items():
        assert indices, 'Empty quality region: ' + region
        result[region] = {'pixels': len(indices)}
        for output in ('temporal', 'filtered'):
            estimates = {name: read(prefix + name, output) for name in ('baseline', 'hit')}
            metrics = {}
            for name, values in estimates.items():
                assert len(values) == len(reference)
                errors = [values[i + k] - reference[i + k] for i in indices for k in range(3)]
                metrics[name + '_mse'] = statistics.fmean(error * error for error in errors)
                metrics[name + '_mae'] = statistics.fmean(abs(error) for error in errors)
            metrics['hit_to_baseline_mse'] = metrics['hit_mse'] / metrics['baseline_mse']
            result[region][output] = metrics
            print(prefix or 'frame32-', region, output, json.dumps(metrics))
    return result


for suffix in ('raw', 'temporal', 'filtered'):
    assert (root / f'zero-baseline.{suffix}.f32').read_bytes() == (root / f'zero-hit.{suffix}.f32').read_bytes(), 'Stationary invariance failed: ' + suffix
report = {'quality': quality(''), 'sequence': {}, 'timing': {}}
if len(sys.argv) > 2 and sys.argv[2] == 'sequence':
    for frame in (8, 16, 24):
        report['sequence'][str(frame)] = quality(f'frame{frame}-')
report['sequence']['32'] = report['quality']
for mode in ('off', 'on'):
    samples = []
    for file in sorted(root.glob(f'timing-*-{mode}.csv')):
        with file.open(newline='') as stream:
            rows = [row for row in csv.DictReader(stream) if int(row['frame']) >= 32]
        assert len(rows) >= 120, 'Incomplete post-warmup timings: ' + str(file)
        samples.extend(rows)
    assert len(samples) >= 240
    report['timing'][mode] = {'samples': len(samples)}
    for column in ('trace_ms', 'temporal_ms', 'spatial_ms', 'total_ms'):
        values = sorted(float(row[column]) for row in samples)
        assert all(value > 0 for value in values)
        report['timing'][mode][column] = {'median': statistics.median(values), 'p95': values[int(.95 * (len(values) - 1))]}
    print('GPU timing', mode, json.dumps(report['timing'][mode]))
# Report the measured tradeoff, including regressions; do not encode an assumed win.
(root / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
