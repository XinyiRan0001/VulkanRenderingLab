"""Verify sampled mirror penumbrae and hard-shadow fallback captures."""
import argparse
import json
from pathlib import Path
from PIL import Image, ImageChops

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('prefix', type=Path)
args = parser.parse_args()
frames = (79, 83, 87, 91, 95, 99, 103, 107, 111, 115, 119, 125)
images = {}
for frame in frames:
    with Image.open(f'{args.prefix}.shadow-frame{frame}.png') as im:
        im = im.convert('RGB')
        images[frame] = im.crop((232, 94, im.width-300, im.height-194))
size = images[79].size
assert all(im.size == size for im in images.values())
def maximum(a, b):
    return max(hi for lo, hi in ImageChops.difference(images[a], images[b]).getextrema())
assert maximum(79, 91) == 0, 'Zero radius did not recover the hard-shadow reference'
assert maximum(79, 95) == 0, 'One shadow sample did not recover the center-light reference'
assert maximum(115, 119) <= 1, 'Soft-shadow light off and zero intensity disagree'
data = {frame: list(im.getdata()) for frame, im in images.items()}
width, height = size
report = {'zero_radius_max_difference': maximum(79, 91),
          'one_sample_max_difference': maximum(79, 95),
          'off_zero_max_difference': maximum(115, 119)}
for name, bounds in {'toon_floor': (.43, .66, .58, .98),
                     'cool_warm_wall': (.58, .20, .66, .48)}.items():
    x0, y0, x1, y1 = bounds
    region = [y*width+x for y in range(int(y0*height), int(y1*height))
              for x in range(int(x0*width), int(x1*width))]
    hard = [i for i in region if data[79][i] in ((0,0,0), (255,255,255))]
    def partial(frame):
        return [i for i in hard if max(data[frame][i])-min(data[frame][i]) <= 1
                and 0 < min(data[frame][i]) and max(data[frame][i]) < 255]
    p8, p32, small = partial(83), partial(87), partial(99)
    assert len(p32) > 100, f'No real fractional visibility penumbra: {name}'
    levels8 = len({data[83][i][0] for i in p8})
    levels32 = len({data[87][i][0] for i in p32})
    assert levels32 > levels8, f'More samples did not resolve additional visibility levels: {name}'
    assert len(p32) > len(small), f'Larger source radius did not widen the penumbra: {name}'
    shaded_changed = sum(max(abs(a-b) for a,b in zip(data[107][i],data[111][i])) > 1 for i in region)
    assert shaded_changed > 100, f'Visibility was not applied to actual shading: {name}'
    restored = max(abs(a-b) for i in p32 for a,b in zip(data[87][i],data[125][i]))
    assert restored <= 1, f'Renderer reconstruction changed sampled visibility: {name}'
    report[name] = {'partial_pixels_8_samples': len(p8), 'partial_pixels_32_samples': len(p32),
                    'partial_pixels_small_radius': len(small), 'visibility_levels_8_samples': levels8,
                    'visibility_levels_32_samples': levels32, 'shaded_changed_pixels': shaded_changed,
                    'reconstruction_max_difference': restored}
log = Path(f'{args.prefix}.log').read_text(encoding='utf-8', errors='replace')
assert not any(x in log for x in ('VUID-', 'SYNC-HAZARD', 'Validation Error', 'Application error'))
assert '[Mirror Soft Shadow] frame=135' in log, 'Reset/showcase checks did not finish'
encoded = json.dumps(report, indent=2)
Path(f'{args.prefix}.shadows.json').write_text(encoded+'\n', encoding='utf-8')
print(encoded)
