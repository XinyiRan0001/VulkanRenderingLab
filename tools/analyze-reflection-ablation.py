"""Factorial quality attribution and constant-input stationary feedback probes."""
from array import array
import csv
import json
import math
import re
from pathlib import Path
import statistics
import sys

root = Path(sys.argv[1])
modes = ('nearest', 'interpolation', 'support', 'combined')


def read(name, suffix):
    values = array('f')
    values.frombytes((root / f'{name}.{suffix}.f32').read_bytes())
    if sys.byteorder != 'little':
        values.byteswap()
    return values


def metadata(name):
    return json.loads((root / f'{name}.json').read_text())


def mse(a, b, indices):
    return sum((a[i + k] - b[i + k]) ** 2 for i in indices for k in range(3)) / (3 * len(indices))


report = {'moving': {}, 'stationary': {}, 'timing': {}}
boundaries = []
for path in root.glob('*.log'):
    if path.name.startswith('timing-'):
        continue
    for line in path.read_text(errors='replace').splitlines():
        if '[Reflection Hit Motion Verify]' in line:
            match = re.search(r'attempted=(\d+).*threshold_boundary=(\d+)', line)
            assert match, 'Missing verification coverage: ' + str(path)
            attempts, excluded = map(int, match.groups())
            assert excluded <= max(16, attempts // 100), 'Excess numerical exclusions: ' + str(path)
            boundaries.append(excluded)
assert boundaries
report['verification'] = {'frames': len(boundaries), 'threshold_max': max(boundaries), 'threshold_total': sum(boundaries)}
for frame in (8, 16, 24, 32):
    prefix = f'frame{frame}-'
    ref = read(prefix + 'reference', 'raw')
    hit = read(prefix + 'reference', 'hit')
    old_hit = read(prefix + 'reference', 'previous-hit')
    raw = (root / f'{prefix}nearest.raw.f32').read_bytes()
    camera = metadata(prefix + 'reference')
    for mode in modes:
        meta = metadata(prefix + mode)
        assert meta['support_enabled'] == (mode in ('support', 'combined'))
        assert (meta['history_sampling'] == 'bilinear') == (mode in ('interpolation', 'combined'))
        assert (root / f'{prefix}{mode}.raw.f32').read_bytes() == raw
        for key in ('inverseProjection', 'inverseView', 'object_offset'):
            assert meta[key] == camera[key], key
    rough = [i for i in range(0, len(ref), 4) if abs(ref[i + 3]) > .1]
    masks = {'all_rough': rough, 'moving_hit': [i for i in rough if hit[i + 3] >= 2],
             'newly_revealed': [i for i in rough if hit[i + 3] < 2 and old_hit[i + 3] >= 2]}
    result = {}
    for region, indices in masks.items():
        assert indices
        result[region] = {'pixels': len(indices)}
        for output in ('temporal', 'filtered'):
            errors = {mode: mse(read(prefix + mode, output), ref, indices) for mode in modes}
            effects = {'interpolation_support_off': errors['interpolation'] / errors['nearest'],
                       'interpolation_support_on': errors['combined'] / errors['support'],
                       'support_interpolation_off': errors['support'] / errors['nearest'],
                       'support_interpolation_on': errors['combined'] / errors['interpolation'],
                       'interaction': errors['combined'] * errors['nearest'] / (errors['interpolation'] * errors['support'])}
            result[region][output] = {'mse': errors, 'ratios': effects}
            print(frame, region, output, json.dumps(errors))
    report['moving'][str(frame)] = result

# The stationary reference uses 32 independent 256-spp phases, with static exact
# accumulation. Its first raw input must equal every frozen-input experiment.
ref = read('stationary-reference.frame32', 'temporal')
ref_meta = metadata('stationary-reference.frame32')
assert ref_meta['samples'] == 256 and ref_meta['history_phase'] == 31 and ref_meta['temporal_previous'] == 31 and not ref_meta['fixed_phase']
hit = read('stationary-reference.frame32', 'hit')
indices = [i for i in range(0, len(ref), 4) if hit[i + 3] >= 2 and abs(ref[i + 3]) > .1]
assert indices
width = ref_meta['width']
pixel_set = set(indices)
pairs = [(i, i + offset) for i in indices for offset in (4, width * 4)
         if i + offset in pixel_set and (offset != 4 or i // (width * 4) == (i + offset) // (width * 4))]


def luma(values, i):
    return values[i] * .2126 + values[i + 1] * .7152 + values[i + 2] * .0722


def centroid(values):
    energy = sum(max(0, luma(values, i)) for i in indices)
    return [sum(max(0, luma(values, i)) * ((i // 4) % width) for i in indices) / energy,
            sum(max(0, luma(values, i)) * ((i // 4) // width) for i in indices) / energy]


reference_gradients = [(a, b, luma(ref, a) - luma(ref, b)) for a, b in pairs]
# A finite-image detail proxy: response to the strongest reference gradients.
cutoff = sorted(abs(g) for _, _, g in reference_gradients)[int(.9 * (len(reference_gradients) - 1))]
edges = [(a, b, g) for a, b, g in reference_gradients if abs(g) >= cutoff]
denominator = sum(g * g for _, _, g in edges)
assert denominator > 0
for mode in modes:
    base_name = f'stationary-{mode}.frame1'
    raw_bytes = (root / f'{base_name}.raw.f32').read_bytes()
    assert raw_bytes == (root / 'stationary-reference.frame1.raw.f32').read_bytes()
    raw_input = read(base_name, 'raw')
    base_centroid = centroid(raw_input)
    result = {}
    previous = None
    for frame in (1, 64, 256, 512):
        name = f'stationary-{mode}.frame{frame}'
        meta = metadata(name)
        assert meta['phase'] == 0 and meta['history_phase'] == frame - 1 and meta['fixed_phase']
        assert meta['object_offset'] == 0
        assert (root / f'{name}.raw.f32').read_bytes() == raw_bytes, 'Stationary input changed'
        values = read(name, 'temporal')
        if frame == 1:
            assert (root / f'{name}.temporal.f32').read_bytes() == raw_bytes
        location = centroid(values)
        metrics = {'reference_mse': mse(values, ref, indices), 'feedback_mse': mse(values, raw_input, indices),
                   'centroid_shift_pixels': [location[k] - base_centroid[k] for k in range(2)],
                   'reference_edge_gain': sum((luma(values, a) - luma(values, b)) * g for a, b, g in edges) / denominator}
        if mode in ('nearest', 'support'):
            assert metrics['feedback_mse'] < 1e-12, 'Nearest-color control changed a fixed input'
        if previous is not None:
            metrics['change_from_previous_checkpoint_mae'] = sum(abs(values[i + k] - previous[i + k]) for i in indices for k in range(3)) / (3 * len(indices))
        result[str(frame)] = metrics
        previous = values
    report['stationary'][mode] = result
    print('Stationary', mode, json.dumps(result['512']))
for mode in modes:
    rows = []
    runs = []
    for path in sorted(root.glob(f'timing-*-{mode}.csv')):
        with path.open(newline='') as stream:
            samples = [row for row in csv.DictReader(stream) if int(row['frame']) >= 32]
        assert len(samples) >= 120
        rows.extend(samples)
        runs.append({'file': path.name, 'temporal_median_ms': statistics.median(float(row['temporal_ms']) for row in samples)})
    assert len(rows) >= 240
    stats = {'samples': len(rows), 'runs': runs}
    for column in ('trace_ms', 'temporal_ms', 'spatial_ms', 'total_ms'):
        values = sorted(float(row[column]) for row in rows)
        assert all(math.isfinite(v) and v > 0 for v in values)
        stats[column] = {'median': statistics.median(values), 'p95': values[int(.95 * (len(values) - 1))]}
    report['timing'][mode] = stats
    print('GPU', mode, json.dumps(stats))
(root / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
