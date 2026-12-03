"""Independent CPU reconstruction of TAA captures and finite-reference quality probes."""
import json
import sys
from pathlib import Path
import numpy as np

root = Path(sys.argv[1])
report = {'status': 'passed', 'runs': {}}


def read(meta_path, suffix, h, w):
    return np.fromfile(str(meta_path)[:-5] + f'.{suffix}.f32', dtype='<f4').reshape(h, w, 4)


for name in ('static', 'moving', 'cut', 'cycle', 'reset', 'ray', 'motion-check', 'opaque', 'reference'):
    paths = sorted(root.glob(name + '.generation0.frame*.json'), key=lambda p: int(p.stem.rsplit('frame', 1)[1]))
    assert paths, name
    previous_color = previous_geometry = None
    raw_frames = []
    result_frames = []
    reused = excluded_total = 0
    for path in paths:
        meta = json.loads(path.read_text())
        h, w = meta['height'], meta['width']
        raw, result, status, geometry, motion = [read(path, s, h, w) for s in ('raw', 'result', 'status', 'geometry', 'motion')]
        assert all(np.isfinite(v).all() for v in (raw, result, status, geometry, motion)), path
        assert (geometry[..., 0] >= 0).all() and (geometry[..., 0] <= 1).all()
        current = raw[..., :3].astype(np.float64)
        expected = current.copy()
        encoded_identifier = abs(motion[..., 3])
        identifier = np.floor(encoded_identifier)
        covered = geometry[..., 2] > 0
        reactive = covered & ((encoded_identifier - identifier) > .125) & bool(meta['reactive_materials'])
        assert np.array_equal(status[..., 3], identifier), (path, 'decoded status identity')
        assert np.array_equal(geometry[..., 1], identifier), (path, 'decoded geometry identity')
        reason = np.where(~covered, 0, np.where(reactive, 5, 1))
        age = np.ones((h, w), dtype=np.float64)
        weight = np.zeros((h, w), dtype=np.float64)
        excluded = np.zeros((h, w), dtype=bool)
        if meta['history_valid']:
            assert previous_color is not None
            yy, xx = np.mgrid[:h, :w]
            uv = (np.stack((xx, yy), -1).astype(np.float32) + np.float32(.5)) / np.array((w, h), dtype=np.float32) + motion[..., :2]
            uv += (np.array(meta['jitter'], dtype=np.float32) - np.array(meta['previous_jitter'], dtype=np.float32)) / np.array((w, h), dtype=np.float32)
            candidate = covered & ~reactive
            edge = np.minimum(abs(uv * (w, h)), abs((1 - uv) * (w, h)))
            excluded |= candidate & (np.min(edge, axis=-1) < 2e-4)
            reason[candidate] = 2
            projected = candidate & (motion[..., 3] > 0) & (uv[..., 0] >= 0) & (uv[..., 0] < 1) & (uv[..., 1] >= 0) & (uv[..., 1] < 1)
            reason[projected] = 3
            expected_depth = motion[..., 2]
            tolerance = np.maximum(np.float32(2e-5), np.float32(.005) * (1 - expected_depth))
            location = uv * (w, h) - .5
            base = np.floor(location).astype(np.int64)
            support = np.zeros((h, w)); ages = support.copy(); total = np.zeros_like(current)
            for dy in range(2):
                for dx in range(2):
                    q = base + (dx, dy)
                    inside = (q[..., 0] >= 0) & (q[..., 0] < w) & (q[..., 1] >= 0) & (q[..., 1] < h)
                    x, y = np.clip(q[..., 0], 0, w - 1), np.clip(q[..., 1], 0, h - 1)
                    old = previous_geometry[y, x]
                    difference = abs(old[..., 0] - expected_depth)
                    good = projected & inside & (old[..., 3] > 0) & (old[..., 1] == identifier) & (difference <= tolerance)
                    cutoff_margin = 2e-8
                    excluded |= projected & inside & (old[..., 3] > 0) & (old[..., 1] == identifier) & (abs(difference - tolerance) < cutoff_margin)
                    kernel = np.maximum(0, 1 - abs(location - q))
                    tap = kernel[..., 0] * kernel[..., 1] * good
                    support += tap
                    ages += old[..., 3] * tap
                    total += previous_color[y, x, :3] * tap[..., None]
            accepted = projected & (support > .01)
            support_margin = 4 * np.finfo(np.float32).eps * max(w, h)
            excluded |= projected & (abs(support - .01) < support_margin)
            reason[accepted] = 4
            age[accepted] = np.minimum(1 + ages[accepted], 8)
            speed = np.linalg.norm(motion[..., :2] * (w, h), axis=-1)
            weight[accepted] = (1 - 1 / age[accepted]) * np.clip(1 - speed[accepted] / 32, .25, 1)
            padded = np.pad(current, ((1, 1), (1, 1), (0, 0)), mode='edge')
            low, high = current.copy(), current.copy()
            for dy in range(3):
                for dx in range(3):
                    values = padded[dy:dy+h, dx:dx+w]
                    low = np.minimum(low, values); high = np.maximum(high, values)
            history = total / np.maximum(support[..., None], 1e-20)
            clipped = np.clip(history, low, high)
            expected[accepted] = (current * (1 - weight[..., None]) + clipped * weight[..., None])[accepted]
        mask = ~excluded
        assert int(excluded.sum()) <= max(16, h * w // 100), (path, 'excess cutoff exclusions')
        assert np.array_equal(status[..., 0][mask], reason[mask]), (path, 'rejection reason')
        assert np.max(abs(status[..., 1][mask] - weight[mask])) < 2e-4, (path, 'blend weight')
        assert np.max(abs(status[..., 2][mask] - age[mask])) < 2e-3, (path, 'age')
        assert np.max(abs(result[..., :3][mask] - expected[mask])) < 2e-4, (path, 'color')
        assert np.array_equal(result[..., :3][status[..., 0] != 4], raw[..., :3][status[..., 0] != 4])
        reused += int((status[..., 0] == 4).sum()); excluded_total += int(excluded.sum())
        previous_color, previous_geometry = result, geometry
        if name == 'static':
            raw_frames.append(current); result_frames.append(result[..., :3].astype(np.float64))
    report['runs'][name] = {'frames': len(paths), 'reused_pixels': reused, 'cutoff_exclusions': excluded_total}
    if name in ('static', 'moving', 'motion-check', 'opaque'):
        assert reused > 0
    if name == 'cycle':
        for frame in range(5, 10):
            path = next(p for p in paths if p.stem.endswith(f'frame{frame}'))
            assert not json.loads(path.read_text())['history_valid']
    if name == 'reset':
        assert not json.loads(next(p for p in paths if p.stem.endswith('frame7')).read_text())['history_valid']
    if name == 'ray':
        assert (status[..., 0] == 5).any(), 'Static ray receiver protection absent'
        assert reused > 0, 'Primary geometry in the ray scene must still accumulate'
    if name == 'cut':
        assert all(not json.loads(p.read_text())['history_valid'] for p in paths), 'Large camera cuts must reset history'
    if name == 'static':
        static_raw, static_result = np.stack(raw_frames), np.stack(result_frames)
    if name == 'reference':
        reference = current.reshape(h//4, 4, w//4, 4, 3).mean(axis=(1, 3))

# Runtime disable must survive a swapchain/context rebuild.
resize_paths = sorted(root.glob('cycle-resize.generation1.frame*.json'), key=lambda p: int(p.stem.rsplit('frame', 1)[1]))
assert len(resize_paths) >= 3, 'Missing resize/disable regression captures'
for path in resize_paths[:3]:
    meta = json.loads(path.read_text());h,w = meta['height'],meta['width']
    assert not meta['history_valid'] and meta['jitter'] == [0, 0], 'Resize re-enabled TAA'
    raw,result,status = [read(path,s,h,w) for s in ('raw','result','status')]
    assert np.array_equal(raw, result) and not (status[...,0] == 4).any()
report['runs']['cycle-resize'] = {'disabled_after_resize_frames': 3, 'preserved_disabled': True}

# Use the late frames after the eight-frame startup window.
raw_error = float(np.mean((static_raw[8:] - reference) ** 2))
taa_error = float(np.mean((static_result[8:] - reference) ** 2))
raw_change = float(np.mean(np.diff(static_raw[8:], axis=0) ** 2))
taa_change = float(np.mean(np.diff(static_result[8:], axis=0) ** 2))
report['static_quality'] = {'raw_reference_mse': raw_error, 'taa_reference_mse': taa_error,
                          'raw_frame_difference_mse': raw_change, 'taa_frame_difference_mse': taa_change,
                          'reference_ratio': taa_error / raw_error, 'temporal_difference_ratio': taa_change / raw_change}
from PIL import Image
off_rgb = np.asarray(Image.open(root / 'off.png').convert('RGB'), dtype=np.float64) / 255
off_linear = np.where(off_rgb <= .04045, off_rgb / 12.92, ((off_rgb + .055) / 1.055) ** 2.4)
off_error = float(np.mean((off_linear - reference) ** 2))
report['static_quality']['off_reference_mse'] = off_error
report['static_quality']['taa_over_off_reference_ratio'] = taa_error / off_error

import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
covered = read(next(root.glob('static.generation0.frame32.json')), 'geometry', *static_raw.shape[1:3])[..., 2] > 0
ys, xs = np.nonzero(covered)
cx, cy = int(np.median(xs)), int(np.median(ys))
crop = (slice(max(0, cy-30), min(covered.shape[0], cy+30)), slice(max(0, cx-45), min(covered.shape[1], cx+45)))
figure, axes = plt.subplots(1, 3, figsize=(12, 4))
for ax, values, title in zip(axes, (off_linear, static_result[-1], reference), ('TAA off', 'TAA / frame 32', '4x linear-resolution reference')):
    display = np.where(values <= .0031308, values * 12.92, 1.055 * np.maximum(values, 0) ** (1/2.4) - .055)
    ax.imshow(np.clip(display[crop], 0, 1), interpolation='nearest');ax.set_title(title);ax.axis('off')
figure.suptitle('Static scene detail (nearest display zoom; finite 16-sample reference)')
figure.tight_layout();figure.savefig(root / 'static-comparison.png', dpi=150);plt.close(figure)
(root / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
print(json.dumps(report, indent=2))
