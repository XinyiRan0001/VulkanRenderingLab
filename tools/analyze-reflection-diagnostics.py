"""Validate view invariance and diagnostic coverage from actual GPU readbacks."""
from array import array
from pathlib import Path
import json
import sys

root = Path(sys.argv[1])
for suffix in ('raw', 'temporal', 'filtered', 'status'):
    reference = (root / f'result.{suffix}.f32').read_bytes()
    for mode in ('history', 'rejection', 'split'):
        assert (root / f'{mode}.{suffix}.f32').read_bytes() == reference, (mode, suffix)
counts = {}
for name in ('result', 'history', 'rejection', 'split', 'disabled', 'static', 'resize', 'resolution'):
    values = array('f')
    values.frombytes((root / f'{name}.status.f32').read_bytes())
    if sys.byteorder != 'little':
        values.byteswap()
    counts[name] = {str(reason): sum(values[i] == reason for i in range(0, len(values), 4))
                    for reason in range(9)}
    meta = json.loads((root / f'{name}.json').read_text())
    assert len(values) == meta['width'] * meta['height'] * 4
assert counts['rejection']['8'] > 0 and counts['rejection']['7'] > 0, 'No reused/hit-rejected pixels'
assert counts['disabled']['2'] > 0 and counts['disabled']['8'] == 0
assert counts['static']['8'] > 0
assert (root / 'disabled.spatial.f32').read_bytes() == (root / 'disabled.filtered.f32').read_bytes()
assert (root / 'split.spatial.f32').read_bytes() != (root / 'split.filtered.f32').read_bytes()
(root / 'coverage.json').write_text(json.dumps(counts, indent=2) + '\n')
print('All four views preserve raw/temporal/filtered/status outputs exactly.')
print('Spatial-only matches temporal-disabled filtering and differs from active temporal filtering.')
print('Reason coverage:', counts['rejection'])
