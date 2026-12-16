"""Matched spatial-boundary experiment; finite references, no speed claim."""
from array import array
import json
from pathlib import Path
import sys

root = Path(sys.argv[1])


def read(name, kind):
    values = array('f')
    values.frombytes((root / f'{name}.{kind}.f32').read_bytes())
    if sys.byteorder != 'little':
        values.byteswap()
    return values


report = {}
for sequence in ('animated', 'orbit'):
    for frame in (8, 16, 24):
        names = {mode: f'{sequence}-{mode}.frame{frame}'
                 for mode in ('baseline', 'tracked', 'guarded', 'reference')}
        meta = {mode: json.loads((root / f'{name}.json').read_text()) for mode, name in names.items()}
        for key in ('width', 'height', 'inverseProjection', 'inverseView'):
            assert all(meta[mode][key] == meta['reference'][key] for mode in names), key
        assert meta['guarded']['boundary_filter'] and not meta['tracked']['boundary_filter']
        for suffix in ('raw', 'temporal', 'status'):
            assert (root / f'{names["tracked"]}.{suffix}.f32').read_bytes() == (root / f'{names["guarded"]}.{suffix}.f32').read_bytes(), f'{suffix} changed in spatial-only experiment'
        reference = read(names['reference'], 'raw')
        hit = read(names['reference'], 'hit')
        previous = read(names['reference'], 'previous-hit')
        status = read(names['guarded'], 'status')
        rough = [i for i in range(0, len(reference), 4) if abs(reference[i+3]) > .1]
        regions = {
            'all_rough': rough,
            'character_ideal_hit': [i for i in rough if hit[i+3] >= 2],
            'newly_revealed_proxy': [i for i in rough if previous[i+3] >= 2 and hit[i+3] < 2],
            'history_discontinuity': [i for i in rough if status[i] in (5, 7)],
        }
        values = {mode: read(names[mode], 'filtered') for mode in ('baseline', 'tracked', 'guarded')}
        spatial = read(names['guarded'], 'spatial')
        width,height=meta['guarded']['width'],meta['guarded']['height']
        protected=[]
        for i in regions['history_discontinuity']:
            x,y=(i//4)%width,(i//4)//width
            nearby=any(hit[(min(height-1,max(0,y+dy*4))*width+min(width-1,max(0,x+dx*4)))*4+3]>=2
                       for dy in (-1,0,1) for dx in (-1,0,1))
            if nearby:
                assert values['guarded'][i:i+4] == spatial[i:i+4], 'Current-only fallback mismatch'
                protected.append(i)
        regions['protected_discontinuity']=protected
        result = {}
        for region, indices in regions.items():
            metrics = {'pixels': len(indices)}
            for mode, image in values.items():
                metrics[mode+'_mse'] = (sum((image[i+k]-reference[i+k])**2 for i in indices for k in range(3))/(3*len(indices)) if indices else None)
            for mode in ('baseline', 'tracked'):
                denominator = metrics[mode+'_mse']
                metrics['guarded_to_'+mode] = metrics['guarded_mse']/denominator if denominator else None
            result[region] = metrics
        report[f'{sequence}-{frame}'] = result
        print(f'{sequence} frame {frame}: guarded/tracked MSE all={result["all_rough"]["guarded_to_tracked"]}, '
              f'character={result["character_ideal_hit"]["guarded_to_tracked"]}, '
              f'revealed={result["newly_revealed_proxy"]["guarded_to_tracked"]}')
(root / 'boundary-quality.json').write_text(json.dumps(report, indent=2, allow_nan=False)+'\n')
