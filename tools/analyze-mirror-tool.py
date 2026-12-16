"""Check per-receiver edits and preset roundtrips in the curated mirror tool."""
import argparse
import json
from pathlib import Path
from PIL import Image, ImageChops
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('prefix',type=Path)
args=parser.parse_args()
images={}
for frame in (3,7,11,15,19,25,29,33,37,41,45,49):
    with Image.open(f'{args.prefix}.mirror-frame{frame}.png') as im:
        images[frame]=im.convert('RGB').crop((232,94,im.width-300,im.height-194))
def maximum(a,b):
    return max(hi for lo,hi in ImageChops.difference(images[a],images[b]).getextrema())
assert maximum(11,19)<=1,'Saving/loading did not restore the same appearance'
assert maximum(29,33)<=1,'Zero strength differs from PBR master baseline'
for a,b in ((3,7),(7,11),(11,15)):
    assert ImageChops.difference(images[a],images[b]).getbbox() is not None,'Editing produced no visible change'
w,h=images[3].size
body=(int(.495*w),int(.32*h),int(.513*w),int(.36*h))
body_error=max(hi for lo,hi in ImageChops.difference(images[3].crop(body),images[11].crop(body)).getextrema())
assert body_error<=1,'Mirror styling changed the source character material'
assert maximum(25,41)<=1,'Failed load changed the post-reconstruction appearance'
# AO resolution intentionally changes at reconstruction. This metallic floor
# region isolates the custom receiver, rather than testing AO pixel identity.
floor=(int(.43*w),int(.66*h),int(.58*w),int(.98*h))
restored=max(hi for lo,hi in ImageChops.difference(images[19].crop(floor),images[25].crop(floor)).getextrema())
assert restored<=1,'Reconstruction lost the custom floor profile'
log=Path(f'{args.prefix}.log').read_text(encoding='utf-8',errors='replace')
assert not any(x in log for x in ('VUID-','SYNC-HAZARD','Validation Error','Application error'))
assert log.count('[Mirror Tool]')==12,'Mirror tool checks incomplete'
report={'save_load_max_difference':maximum(11,19),'zero_strength_pbr_max_difference':maximum(29,33),
        'source_material_max_difference':body_error,'restored_floor_max_difference':restored,
        'failed_load_max_difference':maximum(25,41),'checkpoints':12}
Path(f'{args.prefix}.tool.json').write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
print(json.dumps(report,indent=2))
