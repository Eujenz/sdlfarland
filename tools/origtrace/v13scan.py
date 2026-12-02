"""v13scan.py INST ACTOR_SLOT SPELL: for every tile of the spell's range map, try ENTER and record whether the guest accepts it (the cast popup opens ->
memory unreadable; refused -> UI 3 stays) together with the tile's map-cell bytes (debug aid for the 0x4013f8 acceptance rule)."""
import json
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from v3lib import Orig  # noqa: E402
from v3drive import wait_ui  # noqa: E402
from v13drive import Grid, range_map, units_at  # noqa: E402

o = Orig(int(sys.argv[1]), 2)
o.hook_install()
slot, spell = int(sys.argv[2]), int(sys.argv[3])
lim = 999
explicit = [tuple(map(int, a.split(','))) for a in sys.argv[4:]]
res = []


def enter_mode():
    t = time.time()
    while not (o.m.u16(0x47020c) and o.ui() == 0):
        if time.time() - t > 40:
            raise SystemExit('not idle')
        time.sleep(0.5)
    time.sleep(1.0)
    o.restore()
    b = o.unit(slot)
    ax, ay = struct.unpack_from('<2i', b, 8)
    o.cursor(ax, ay)
    o.keys('ENTER')
    wait_ui(o, 1)
    o.post_cmd(5000 + spell)
    time.sleep(1.5)
    return ax, ay


ax, ay = enter_mode()
grid = Grid(o)
rm = range_map(o)
occ = units_at(o)
tiles = sorted(k for k, v in rm.items() if v[1]) if not explicit else [(x - ax, y - ay) for x, y in explicit]
print('flagged', len(tiles), 'caster', ax, ay)
done = 0
for (dx, dy) in tiles:
    if done >= lim:
        break
    x, y = ax + dx, ay + dy
    c = grid.cell(x, y)
    rm.setdefault((dx, dy), (0, 0))
    if c is None:
        res.append((x, y, dx, dy, 'nocell'))
        continue
    raw = o.m.read(grid.base + o.m.u32(grid.tab + (o.m.u16(grid.idxt + (y * grid.stride + x) * 2) - 1) * 4), 8).hex()
    o.cursor(x, y)
    o.keys('ENTER')
    time.sleep(1.6)
    rd = bool(o.m.u16(0x47020c))
    acc = not rd
    r = dict(x=x, y=y, dx=dx, dy=dy, raw=raw, flag=rm[(dx, dy)], occ=[k for k, v in occ.items() if v == (x, y)], accepted=acc)
    print(json.dumps(r))
    sys.stdout.flush()
    res.append(r)
    done += 1
    if acc:
        o.keys('A')
        time.sleep(2.0)
        ax, ay = enter_mode()
json.dump(res, open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'out', 'v13', 'scan.json'), 'w'))
