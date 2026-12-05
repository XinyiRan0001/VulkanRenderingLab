"""Validate the final.glb animated BLAS refit/rebuild comparison."""
import argparse
import json
import re
from pathlib import Path
from PIL import Image, ImageChops

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('directory', type=Path)
parser.add_argument('--frames', type=int, default=60)
args = parser.parse_args()
report = {}
for layout in ('combined', 'split'):
    sequences = []
    for operation in ('refit', 'rebuild'):
        prefix = args.directory / f'validate-{layout}-{operation}'
        log = prefix.with_suffix('.log').read_text(encoding='utf-8', errors='replace')
        assert not any(x in log for x in ('VUID-', 'SYNC-HAZARD', 'Validation Error', 'Application error')), prefix
        hashes = re.findall(r'\[Ray Geometry Motion\] positionHash=(\d+)', log)
        assert len(hashes) == args.frames, f'Missing completed geometry readbacks: {prefix}'
        assert len(set(hashes)) >= 10, f'Character geometry did not animate: {prefix}'
        assert log.count(f'blasOperation={operation} tlasOperation=update') == args.frames, prefix
        assert log.count('[Skinning Verify]') == args.frames, prefix
        assert log.count('[Ray Query Verify]') >= args.frames, prefix
        sequences.append(hashes)
    assert sequences[0] == sequences[1], f'Unmatched animated geometry inputs: {layout}'
    with Image.open(args.directory / f'validate-{layout}-refit.png') as a, Image.open(args.directory / f'validate-{layout}-rebuild.png') as b:
        assert a.size == b.size
        delta = ImageChops.difference(a.convert('RGB'), b.convert('RGB'))
        maximum = max(high for low, high in delta.getextrema())
        changed = sum(pixel != (0, 0, 0) for pixel in delta.getdata())
        assert maximum <= 1, f'Refit/rebuild image mismatch: {layout}: {maximum}'
    report[layout] = {'completed_frames_per_mode': args.frames,
                      'distinct_geometry_states': len(set(sequences[0])),
                      'geometry_sequences_identical': True,
                      'image_max_channel_difference': maximum, 'changed_pixels': changed}
encoded = json.dumps(report, indent=2)
(args.directory / 'validation.json').write_text(encoded + '\n', encoding='utf-8')
print(encoded)
