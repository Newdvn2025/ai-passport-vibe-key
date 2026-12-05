#!/usr/bin/env python3
"""Check actual generated font cmaps against the application's device UI strings."""
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
source = '\n'.join((ROOT / p).read_text() for p in ['main/vibe_app.c', 'main/vibe_ui.c'])
strings = ''.join(re.findall(r'"([^"\n]*)"', source))
for path in sorted((ROOT / 'assets/fonts').glob('vibe_key_font_*.c')):
    font = path.read_text()
    covered = set()
    for cmap in re.finditer(r'\.range_start\s*=\s*(\d+),\s*\.range_length\s*=\s*(\d+).*?\.unicode_list\s*=\s*(\w+)', font, re.S):
        start, length, name = int(cmap[1]), int(cmap[2]), cmap[3]
        if name == 'NULL':
            covered.update(range(start, start + length))
        else:
            match = re.search(r'static const uint16_t ' + name + r'\[\] = \{(.*?)\};', font, re.S)
            covered.update(start + int(x, 0) for x in re.findall(r'0x[0-9a-fA-F]+|\b\d+\b', match[1]))
    required = {ord(c) for c in strings if ord(c) > 127} | set(range(32, 127))
    missing = [chr(c) for c in sorted(required - covered)]
    if missing:
        raise SystemExit(f'{path.name}: Missing device glyphs: ' + ''.join(missing))
    print(f'{path.name}: PASS ({len(covered)} glyphs)')
