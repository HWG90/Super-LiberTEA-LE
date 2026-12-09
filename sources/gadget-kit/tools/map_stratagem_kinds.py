"""Map the kit's stratagem kinds by name, not by number (released.10).

A stratagem's kind is its index in the game's stratagem enum name table; 8.0.0 (build 26926980) inserted new
stratagems, so the 26251122 kinds the kit carried shifted (Hover Pack 57 -> 60; 57 is now Gas Mortar Sentry).
Each row's stable id names its enum through the 26251122 descriptor capture (tools/fixtures/stratagems-26251122.csv);
the enum names its kind through the build's name table, read from the game.dll image.

  python3 -I tools/map_stratagem_kinds.py GAME_DLL_IMAGE TABLE_RVA
writes tools/fixtures/stratagem-names-<build>.txt (index<TAB>enum, the captured table) and rewrites kind= in
src/spawner/stratagems.lua and src/loadout_catalogue.lua, adding enum= to every row. Exit 1 on any row it cannot map.
"""
import csv, re, struct, sys, hashlib
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
BUILD, BASE = '26926980', 0x180000000
image, table = Path(sys.argv[1]).read_bytes(), int(sys.argv[2], 16)
names = []
while True:
    p = struct.unpack_from('<Q', image, table + 8 * len(names))[0]
    r = p - BASE; end = image.index(b'\0', r); name = image[r:end].decode('ascii')
    names.append(name)
    if name == 'Count': break
assert names[0] == 'None' and len(set(names)) == len(names), 'name table shape'
out = ROOT / ('tools/fixtures/stratagem-names-%s.txt' % BUILD)
out.write_text('# game.dll %s stratagem enum names at +0x%X (sha256 of image %s); index = stratagem kind\n'
               % (BUILD, table, hashlib.sha256(image).hexdigest()[:16]) + ''.join('%d\t%s\n' % (i, n) for i, n in enumerate(names)))
kind_of = {n: i for i, n in enumerate(names)}
enum_of = {int(r['id']): r['enum'] for r in csv.DictReader((ROOT / 'tools/fixtures/stratagems-26251122.csv').open(newline=''))}
bad, changed = [], 0
def remap(path, pattern, lo=1, hi=None):
    global changed
    lines = (ROOT / path).read_text().split('\n')
    for i, line in enumerate(lines):
        if not (lo <= i + 1 <= (hi or len(lines))): continue
        m = re.search(pattern, line)
        if not m: continue
        ident = int(m['id']); enum = enum_of.get(ident)
        if enum is None or enum not in kind_of: bad.append('%s:%d id %d' % (path, i + 1, ident)); continue
        new = kind_of[enum]
        line = line[:m.start('kind')] + str(new) + line[m.end('kind'):]
        line = re.sub(r',enum="[^"]*"|, enum="[^"]*"', '', line)
        line = re.sub(r'(id=\d+)', r'\1%senum="%s"' % (', ' if ', id=' in line else ',', enum), line, count=1)
        changed += new != int(m['kind']); lines[i] = line
    (ROOT / path).write_text('\n'.join(lines))
remap('src/spawner/stratagems.lua', r'\{name="[^"]+",kind=(?P<kind>\d+),id=(?P<id>\d+)')
text = (ROOT / 'src/loadout_catalogue.lua').read_text().split('\n')
lo = next(i for i, l in enumerate(text) if l.startswith('local stratagems = {')) + 1
hi = next(i for i in range(lo, len(text)) if text[i].startswith('}')) + 1
remap('src/loadout_catalogue.lua', r'\{kind=(?P<kind>\d+), id=(?P<id>\d+)', lo, hi)
print('%d kinds in the %s table; %d rows changed kind; unmapped: %s' % (len(names) - 2, BUILD, changed, bad or 'none'))
sys.exit(1 if bad else 0)
