"""Check styled mirror lighting responses in --workbench-light-test captures."""
import argparse
import json
from pathlib import Path
from PIL import Image

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('prefix', type=Path)
args = parser.parse_args()
frames = (43, 47, 51, 55, 59, 63, 67, 71, 75)
images = {}
size = None
for frame in frames:
    with Image.open(f'{args.prefix}.light-frame{frame}.png') as im:
        im = im.convert('RGB')
        if size is None:
            size = im.size
        assert im.size == size, 'Capture dimensions changed during fixed-pose comparison'
        images[frame] = list(im.getdata())
width, height = size
# Fixed showcase camera, using the same viewport margins as Workbench.
vx, vy, vw, vh = 232, 94, width - 532, height - 288
report = {}
for name, bounds in {'toon_floor': (.43, .66, .58, .98),
                     'cool_warm_wall': (.58, .20, .66, .48)}.items():
    x0, y0, x1, y1 = bounds
    mask = [y * width + x
            for y in range(int(vy + y0 * vh), int(vy + y1 * vh))
            for x in range(int(vx + x0 * vw), int(vx + x1 * vw))
            if max(abs(a-b) for a, b in zip(images[71][y*width+x], images[75][y*width+x])) > 8]
    assert len(mask) > 100, f'No usable styled-mirror pixels: {name}'
    def mean(frame):
        return sum(sum(c*w for c, w in zip(images[frame][i], (.2126, .7152, .0722))) for i in mask) / len(mask)
    def difference(a, b):
        return max(abs(c-d) for i in mask for c, d in zip(images[a][i], images[b][i]))
    bright, dim, off, environment = (mean(f) for f in (43, 47, 51, 55))
    assert dim < bright * .95, f'Brightness did not reduce reflected lighting: {name}'
    assert off < bright * .25, f'Unlit mirror retained an independent style brightness floor: {name}'
    assert environment > off + 1, f'Environment-only fill did not contribute: {name}'
    assert difference(51, 59) <= 1, f'Light off differs from zero intensity: {name}'
    assert difference(51, 67) <= 1, f'Disabled direct light still depends on position: {name}'
    assert difference(43, 63) > 3, f'Moving the enabled light did not change the mirror: {name}'
    report[name] = {'masked_pixels': len(mask), 'bright_mean_luma_8bit': bright,
                    'dim_mean_luma_8bit': dim, 'off_mean_luma_8bit': off,
                    'environment_only_mean_luma_8bit': environment,
                    'off_zero_max_difference': difference(51, 59),
                    'disabled_position_max_difference': difference(51, 67),
                    'enabled_position_max_difference': difference(43, 63)}
log = Path(f'{args.prefix}.log').read_text(encoding='utf-8', errors='replace')
assert not any(x in log for x in ('VUID-', 'SYNC-HAZARD', 'Validation Error', 'Application error')), 'Renderer validation failed'
assert log.count('[Mirror Light Response]') == 9, 'Missing lighting comparison cases'
Path(f'{args.prefix}.lighting.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
print(json.dumps(report, indent=2))
