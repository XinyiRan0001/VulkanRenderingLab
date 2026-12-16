"""Matched finite-reference errors for the skinned planar-hit experiment.

This is not a perceptual flicker metric or a ground-truth transport reference.
"""
from array import array
import json
from pathlib import Path
import sys

root = Path(sys.argv[1])


def read(prefix, suffix):
    result = array('f')
    result.frombytes((root / f'{prefix}.{suffix}.f32').read_bytes())
    if sys.byteorder != 'little':
        result.byteswap()
    return result


report = {}
for sequence in ('animated', 'orbit'):
    for frame in (8, 16, 24):
        names = {mode: f'{sequence}-{mode}.frame{frame}'
                 for mode in ('baseline', 'tracked', 'reference')}
        metadata = {mode: json.loads((root / f'{name}.json').read_text())
                    for mode, name in names.items()}
        for key in ('width', 'height', 'inverseProjection', 'inverseView'):
            assert metadata['baseline'][key] == metadata['tracked'][key] == metadata['reference'][key], key
        assert metadata['tracked']['skinned_hit_reprojection']
        assert not metadata['baseline']['hit_reprojection']
        assert (root / f'{names["baseline"]}.raw.f32').read_bytes() == (root / f'{names["tracked"]}.raw.f32').read_bytes(), 'Different A/B samples'
        reference = read(names['reference'], 'raw')
        hit = read(names['reference'], 'hit')
        previous = read(names['reference'], 'previous-hit')
        rough = [i for i in range(0, len(reference), 4) if abs(reference[i+3]) > .1]
        regions = {
            'all_rough': rough,
            'character_ideal_hit': [i for i in rough if hit[i+3] >= 2],
            'newly_revealed_proxy': [i for i in rough if previous[i+3] >= 2 and hit[i+3] < 2],
        }
        result = {}
        for region, indices in regions.items():
            result[region] = {'pixels': len(indices)}
            for output in ('temporal', 'filtered'):
                metrics = {}
                for mode in ('baseline', 'tracked'):
                    values = read(names[mode], output)
                    assert len(values) == len(reference)
                    metrics[mode+'_mse'] = (sum((values[i+k]-reference[i+k])**2
                                               for i in indices for k in range(3)) / (len(indices)*3)
                                            if indices else None)
                baseline = metrics['baseline_mse']
                metrics['tracked_to_baseline'] = metrics['tracked_mse']/baseline if baseline else None
                result[region][output] = metrics
        report[f'{sequence}-{frame}'] = result
        moving = result['character_ideal_hit']
        print(f'{sequence} frame {frame}: character pixels={moving["pixels"]}, '
              f'temporal MSE ratio={moving["temporal"]["tracked_to_baseline"]}, '
              f'filtered MSE ratio={moving["filtered"]["tracked_to_baseline"]}')
(root / 'quality.json').write_text(json.dumps(report, indent=2, allow_nan=False)+'\n')
