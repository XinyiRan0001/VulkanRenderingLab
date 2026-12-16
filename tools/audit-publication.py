"""Check the prospective source tree without staging files or changing Git."""
from pathlib import Path
import re
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
names = subprocess.check_output(
    ['git', 'ls-files', '-z', '--cached', '--others', '--exclude-standard'], cwd=root
).decode('utf-8').split('\0')
errors = []
for name in sorted(set(filter(None, names))):
    path = root / name
    if not path.is_file():
        continue
    if name.startswith('integrations/'):
        errors.append(f'{name}: Unity must live outside this repository')
    if path.suffix.lower() != '.md' or name.startswith('third_party/'):
        continue
    if 'walkthrough' in name.lower() or re.search(r'\.zh[.-]|[\u3400-\u9fff]', name):
        errors.append(f'{name}: local course/Chinese document is publishable')
    text = path.read_text(encoding='utf-8-sig')
    if re.search(r'[\u3400-\u9fff]', text):
        errors.append(f'{name}: Chinese text in public documentation')
    if re.search(r'\]\([^)]*(?:\.zh[.-]|walkthrough)', text):
        errors.append(f'{name}: link to excluded documentation')
if errors:
    print('\n'.join(errors))
    sys.exit(1)
print('Publication audit passed: no course/Chinese Markdown or Unity integration in prospective source tree.')
