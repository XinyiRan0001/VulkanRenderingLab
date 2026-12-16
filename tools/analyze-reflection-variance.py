"""Fixed-ray-count variance reconstruction vs matched finite references."""
from array import array
import json
from pathlib import Path
import sys

root=Path(sys.argv[1])


def read(prefix,suffix):
    values=array('f')
    values.frombytes((root/f'{prefix}.{suffix}.f32').read_bytes())
    if sys.byteorder!='little': values.byteswap()
    return values


report={}
for sequence in ('animated','orbit'):
    for frame in (8,16,24):
        names={mode:f'{sequence}-{mode}.frame{frame}' for mode in ('tracked','variance','variance-legacy','reference')}
        meta={mode:json.loads((root/f'{name}.json').read_text()) for mode,name in names.items()}
        for key in ('width','height','inverseProjection','inverseView'):
            assert all(meta[mode][key]==meta['reference'][key] for mode in names),key
        assert meta['variance']['variance_filter'] and meta['variance']['samples']==meta['tracked']['samples']==1
        assert meta['variance']['variance_noise_aware'] and not meta['variance-legacy']['variance_noise_aware']
        for key in ('variance_strength','variance_floor'):
            assert meta['variance'][key]==meta['variance-legacy'][key],key
        for suffix in ('raw','temporal'):
            assert (root/f'{names["tracked"]}.{suffix}.f32').read_bytes()==(root/f'{names["variance"]}.{suffix}.f32').read_bytes(), f'{suffix} changed; reconstruction comparison is not isolated'
            assert (root/f'{names["variance-legacy"]}.{suffix}.f32').read_bytes()==(root/f'{names["variance"]}.{suffix}.f32').read_bytes(), f'{suffix} changed between variance variants'
        assert (root/f'{names["variance-legacy"]}.moments.f32').read_bytes()==(root/f'{names["variance"]}.moments.f32').read_bytes(), 'Moment inputs differ'
        reference=read(names['reference'],'raw')
        hit=read(names['reference'],'hit')
        previous=read(names['reference'],'previous-hit')
        rough=[i for i in range(0,len(reference),4) if abs(reference[i+3])>.1]
        regions={'all_rough':rough,'character_ideal_hit':[i for i in rough if hit[i+3]>=2],
                 'newly_revealed_proxy':[i for i in rough if previous[i+3]>=2 and hit[i+3]<2]}
        images={mode:read(names[mode],'filtered') for mode in ('tracked','variance','variance-legacy')}
        result={}
        for region,indices in regions.items():
            metrics={'pixels':len(indices)}
            for mode,image in images.items():
                metrics[mode+'_mse']=sum((image[i+k]-reference[i+k])**2 for i in indices for k in range(3))/(3*len(indices)) if indices else None
            metrics['variance_to_tracked']=metrics['variance_mse']/metrics['tracked_mse'] if metrics['tracked_mse'] else None
            metrics['variance_to_legacy']=metrics['variance_mse']/metrics['variance-legacy_mse'] if metrics['variance-legacy_mse'] else None
            result[region]=metrics
        report[f'{sequence}-{frame}']=result
        print(sequence,frame, {region:values['variance_to_tracked'] for region,values in result.items()})
(root/'variance-quality.json').write_text(json.dumps(report,indent=2,allow_nan=False)+'\n')
