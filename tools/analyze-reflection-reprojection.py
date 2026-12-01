"""Compare linear HDR estimates against matching 256 spp frames; no extra packages."""
from array import array
import json
from pathlib import Path
import sys

root = Path(sys.argv[1])


def read(prefix, suffix):
    values = array('f')
    values.frombytes((root / (prefix + '.' + suffix + '.f32')).read_bytes())
    if sys.byteorder != 'little':
        values.byteswap()
    return values


report = {}
for name in ('static', 'animated', 'camera', 'combined'):
    reference = read(name + '-reference', 'raw')
    estimates = {kind: read(name + '-motion', kind) for kind in ('raw', 'temporal', 'filtered')}
    metadata = json.loads((root / (name + '-motion.json')).read_text())
    reference_metadata = json.loads((root / (name + '-reference.json')).read_text())
    assert metadata['inverseProjection'] == reference_metadata['inverseProjection']
    assert metadata['inverseView'] == reference_metadata['inverseView']
    assert metadata['temporal_reprojection'] and metadata['temporal_previous'] == 23
    assert all(len(value) == len(reference) for value in estimates.values())
    bands = {}
    for roughness in (.27, .55):
        indices = [i for i in range(0, len(reference), 4)
                   if abs(abs(reference[i + 3]) - roughness) < .001]
        assert indices, 'Missing rough receiver band'
        errors = {}
        for kind, values in estimates.items():
            assert all(abs(abs(values[i + 3]) - roughness) < .001 for i in indices)
            errors[kind] = sum((values[i + k] - reference[i + k]) ** 2
                               for i in indices for k in range(3)) / (3 * len(indices))
        errors['temporal_to_raw_mse'] = errors['temporal'] / errors['raw']
        errors['pixels'] = len(indices)
        bands[str(roughness)] = errors
    report[name] = bands
    print(name, ' / '.join(f"roughness {band}: temporal/raw MSE {v['temporal_to_raw_mse']:.3f}"
                           for band, v in bands.items()))
# Moving cases report quality rather than imposing a universal improvement claim.
assert all(v['temporal_to_raw_mse'] < 1 for v in report['static'].values()), 'Static accumulation regressed'
(root / 'quality.json').write_text(json.dumps(report, indent=2) + '\n')
