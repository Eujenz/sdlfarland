#!/usr/bin/env python3
"""Builds the manual verification kit (original vs port side by side, scenes that need the mouse).

  python tools/make_manual_kit.py --kit "C:/.../manual_verify" --port-dist dist/farland [--work SCRATCHDIR] [--stage saves|all]

Layout produced under --kit (never committed, it holds game data copies):
  saves/fs1, saves/fs2      scenario saves in the ORIGINAL save format (SAVE00..  = list row 1..)
  original/                 private copy of the owner's DOSBox folder (exe, conf, c.img) + FS1.conf / FS2.conf
  port/                     farland.exe + DLLs, FS/ FS2/ data copies (saves inside FS/SAVE, FS2/SAVE)
  原版1代驗證.bat 原版2代驗證.bat 重構版1代驗證.bat 重構版2代驗證.bat, 驗證清單.md

Sources (read only): <base>/Win95 on DOSBox/DOSBox, <base>/extracted/TGL/FS|FS2, private/verify/saves (FS1 battle
saves written by the port), FS2 battle / hub saves generated here by running the port headless
(FARLAND_STOP_AT_BATTLE, FS2_TEST_SAVE).  Scenario edits only touch save bytes (positions, flags, MP, spells, items);
no gameplay code is involved.  See docs/manual-kit.md.
"""
import argparse
import glob
import os
import shutil
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import parse_event  # noqa: E402
import szdd  # noqa: E402

BASE = os.environ.get('FS_BASE', os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")))
REC = 0x7c
DIRS = ((0, 1), (1, 0), (-1, 0), (0, -1))   # facing 0 south(+y) 1 east(+x) 2 west(-x) 3 north(-y)

FIELDS = {'id': (0, 'H'), 'race': (2, 'H'), 'level': (4, 'H'), 'facing': (6, 'H'), 'x': (8, 'i'), 'y': (0xc, 'i'),
          'state': (0x10, 'H'), 'mode': (0x12, 'H'), 'maxhp': (0x24, 'H'), 'hp': (0x26, 'H'), 'maxmp': (0x28, 'H'),
          'mp': (0x2a, 'H'), 'moved': (0x5c, 'i'), 'acted': (0x60, 'i'), 'charged': (0x64, 'i')}


def big5(s):
    return s.encode('cp950')


# ----------------------------------------------------------------------------------------------------------------------
class Sav:
    def __init__(self, data):
        self.d = bytearray(data)
        self.hdr = struct.unpack_from('<I', self.d, 0)[0]
        self.fs2 = self.hdr >= 0x1d4
        self.inv = 0x70 if self.fs2 else 0x50

    @classmethod
    def load(cls, path):
        return cls(open(path, 'rb').read())

    def copy(self):
        return Sav(bytes(self.d))

    def uo(self, i):
        return self.hdr + REC * i

    def get(self, i, f):
        off, fmt = FIELDS[f]
        return struct.unpack_from('<' + fmt, self.d, self.uo(i) + off)[0]

    def set(self, i, f, v):
        off, fmt = FIELDS[f]
        struct.pack_into('<' + fmt, self.d, self.uo(i) + off, v)

    def used(self, i):
        return self.get(i, 'id') != 0

    def by_id(self, uid):
        for i in range(10):
            if self.used(i) and self.get(i, 'id') == uid:
                return i
        return None

    def party(self):
        return [i for i in range(10) if self.used(i)]

    def hostile(self):
        return [i for i in range(10, 50) if self.used(i) and self.get(i, 'mode') not in (1, 7)]

    def set_spells(self, i, spells):
        for k in range(10):
            struct.pack_into('<H', self.d, self.uo(i) + 0x38 + 2 * k, spells[k] if k < len(spells) else 0)

    def spells(self, i):
        return [v for v in struct.unpack_from('<10H', self.d, self.uo(i) + 0x38) if v]

    def set_pack(self, i, items):
        for k in range(4):
            struct.pack_into('<H', self.d, self.uo(i) + 0x1c + 2 * k, items[k] if k < len(items) else 0)

    def event(self):
        return struct.unpack_from('<H', self.d, 4)[0]

    def set_turn(self, t):
        if self.fs2:
            struct.pack_into('<h', self.d, 0x26, t)
            struct.pack_into('<H', self.d, 0x1b0, t)
        else:
            struct.pack_into('<H', self.d, 6, t)

    def set_gold(self, g):
        struct.pack_into('<i', self.d, self.inv - 4, g)

    def set_inventory(self, items):
        for k in range(80):
            it, n = items[k] if k < len(items) else (0, 0)
            struct.pack_into('<hh', self.d, self.inv + 4 * k, it, n)

    def set_title(self, text):          # FS2 only (header +6, 0x1f bytes Big5)
        b = big5(text)[:0x1e]
        self.d[6:6 + 0x1f] = b + bytes(0x1f - len(b))

    def town(self):
        return len(self.d) - 180

    def clone_hostile(self, src, x, y, facing=None):
        for i in range(10, 50):
            if not self.used(i):
                o = self.uo(i)
                self.d[o:o + REC] = self.d[self.uo(src):self.uo(src) + REC]
                self.set(i, 'x', x)
                self.set(i, 'y', y)
                self.set(i, 'moved', 0)
                self.set(i, 'acted', 0)
                if facing is not None:
                    self.set(i, 'facing', facing)
                return i
        raise RuntimeError('no free unit slot')

    def remove(self, i):
        o = self.uo(i)
        self.d[o:o + REC] = bytes(REC)

    def tiles(self):
        return {(self.get(i, 'x'), self.get(i, 'y')) for i in range(50) if self.used(i)}


# ----------------------------------------------------------------------------------------------------------------------
class MapGrid:
    """MAP/STAGEnn.MAP cells keyed by tile (x, y) = (diagonal row a, b) as in src/map.c."""

    def __init__(self, path):
        d = open(path, 'rb').read()
        if d[:4] == b'SZDD':
            d = szdd.decompress(d)
        if d[:4] != b'FM2\0':
            raise ValueError('not FM2')
        W, H, ns = struct.unpack_from('<iii', d, 4)
        self.w, self.h, self.n = W, H, W + H - 1
        tbl = 0x40 + 16 * ns
        self.cell = {}
        c = 0
        for a in range(W + H - 1):
            blo = max(W - 1 - a, a - (W - 1))
            bhi = min(a + W - 1, W + 2 * H - 3 - a)
            for b in range(blo, bhi + 1):
                off = struct.unpack_from('<I', d, tbl + 4 * c)[0]
                height, a0, a1, terr, np_ = struct.unpack_from('<hBBBB', d, off)
                if 0 <= b < self.n:
                    self.cell[(a, b)] = (height, a0, a1, terr, np_)
                c += 1

    def ok(self, x, y):
        c = self.cell.get((x, y))
        return c is not None and c[1] == 0 and c[2] == 0 and c[4] > 0

    def height(self, x, y):
        return self.cell[(x, y)][0]


def event_maps(gdir, event):
    for n in ('EVENT%02d.DAT' % event, 'event%02d.dat' % event):
        p = os.path.join(gdir, 'DATA', n)
        if os.path.exists(p):
            r = parse_event.parse(open(p, 'rb').read())
            seen = []
            for c in r['commands']:
                if c['name'] == 'LOAD_MAP' and isinstance(c['args'][0], int) and c['args'][0] > 0 and c['args'][0] not in seen:
                    seen.append(c['args'][0])
            return seen
    return []


def find_map(gdir, sav):
    """The battle map of a save = the candidate whose passable tiles hold the most units."""
    best = None
    for m in event_maps(gdir, sav.event()):
        p = os.path.join(gdir, 'MAP', 'STAGE%02d.MAP' % m)
        if not os.path.exists(p):
            continue
        try:
            g = MapGrid(p)
        except (struct.error, ValueError, IndexError):
            continue
        score = sum(1 for (x, y) in sav.tiles() if g.ok(x, y))
        if best is None or score > best[0]:
            best = (score, m, g)
    if best is None:
        raise RuntimeError('no map for event %d' % sav.event())
    return best[1], best[2], best[0]


def free_tile(grid, occ, ax, ay, dist, prefer=(0, 1, 2, 3), flat_from=None):
    """A passable unoccupied tile at Manhattan distance `dist` in a straight line from (ax, ay); falls back to a bent offset."""
    cands = [(ax + DIRS[k][0] * dist, ay + DIRS[k][1] * dist) for k in prefer]
    for k in range(1, dist):
        cands += [(ax + sx * k, ay + sy * (dist - k)) for sx in (1, -1) for sy in (1, -1)]
    for x, y in cands:
        if grid.ok(x, y) and (x, y) not in occ:
            return x, y
    raise RuntimeError('no free tile near %d,%d' % (ax, ay))


def line_site(grid, occ, length=5):
    """All (x, y, dir) where `length` consecutive tiles in `dir` are passable, free and flat (dash attack: run 3, hit the 4th)."""
    out = []
    for (x, y) in grid.cell:
        for k, (dx, dy) in enumerate(DIRS):
            ok = True
            h0 = None
            for s in range(length):
                tx, ty = x + dx * s, y + dy * s
                if not grid.ok(tx, ty) or (tx, ty) in occ or (h0 is not None and grid.height(tx, ty) != h0):
                    ok = False
                    break
                h0 = grid.height(tx, ty)
            if ok:
                out.append((x, y, k))
    return out


# ----------------------------------------------------------------------------------------------------------------------
# Scenario builders.  Each returns (Sav, extra) ; extra = dict(files={name: bytes} to patch the game data)
def fs1_base(ev):
    s = Sav.load(os.path.join(REPO, 'private', 'verify', 'saves', 'SAVE%02d.DAT' % ev))
    s.set_turn(0)
    return s


def mk_party_state(s):
    """Clean battle start: nobody has moved or acted."""
    for i in s.party():
        s.set(i, 'moved', 0)
        s.set(i, 'acted', 0)
        s.set(i, 'state', 0)
        s.set(i, 'hp', s.get(i, 'maxhp'))
        s.set(i, 'mp', s.get(i, 'maxmp'))


def place_hostile_near(s, grid, anchor, dist, src=None, which=None):
    """Move (which) or clone (src) a hostile unit so it stands `dist` tiles from the unit `anchor`."""
    occ = s.tiles()
    ax, ay = s.get(anchor, 'x'), s.get(anchor, 'y')
    x, y = free_tile(grid, occ, ax, ay, dist)
    if which is not None:
        s.set(which, 'x', x)
        s.set(which, 'y', y)
        return which, x, y
    return s.clone_hostile(src, x, y), x, y


def generic_enemy(s):
    for i in s.hostile():
        if s.get(i, 'id') in (10, 8):
            return i
    return s.hostile()[0]


def named_enemy(s, game):
    lo = 30 if game == 1 else 8
    for i in s.hostile():
        uid = s.get(i, 'id')
        if (game == 1 and uid not in (10,) and uid < 30) or (game == 2 and uid > 8 and uid < 40):
            return i
    return None


def clear_to_party(s, keep_generic=3):
    """Drop all hostile units except `keep_generic` generic ones (a quiet field for a UI scenario)."""
    gen = [i for i in s.hostile() if s.get(i, 'id') in (10, 8)]
    for i in s.hostile():
        if i not in gen[:keep_generic]:
            s.remove(i)


ITEMS_MIXED_1 = [(1, 9), (2, 3), (3, 5), (5, 4), (6, 2), (7, 2), (8, 1), (181, 3)]
ITEMS_MIXED_2 = [(1, 9), (2, 3), (3, 5), (5, 4), (6, 2), (7, 2), (8, 1), (161, 3)]


def build_fs1(gdir):
    out = []   # (slot, key, Sav, extra)

    def add(key, s, extra=None):
        out.append((key, s, extra or {}))

    # 0: event 1 natural start
    s = fs1_base(1)
    mk_party_state(s)
    add('fs1_start', s)

    # 1: event 1, moved / acted
    s = fs1_base(1)
    mk_party_state(s)
    a, b = s.by_id(1), s.by_id(2)
    s.set(a, 'moved', 1)
    s.set(b, 'moved', 1)
    s.set(b, 'acted', 1)
    add('fs1_moved', s)

    # 2: event 2, named enemy (id 9) close to the party leader
    s = fs1_base(2)
    mk_party_state(s)
    m, g, _ = find_map(gdir, s)
    ne = named_enemy(s, 1)
    place_hostile_near(s, g, s.by_id(1), 3, which=ne)
    ge = generic_enemy(s)
    place_hostile_near(s, g, s.by_id(2), 4, which=ge)
    add('fs1_named', s)

    # 3 / 4: spells 29 shine (id 5) and 35 ripple (id 9), event 18
    for key, uid, sp in (('fs1_spell29', 5, 29), ('fs1_spell35', 9, 35)):
        s = fs1_base(18)
        mk_party_state(s)
        m, g, _ = find_map(gdir, s)
        c = s.by_id(uid)
        s.set(c, 'maxmp', 99)
        s.set(c, 'mp', 99)
        gen = generic_enemy(s)
        clear_to_party(s, 0)
        gen_src = None
        # re-read a generic record from the base (clear_to_party removed them all)
        base = fs1_base(18)
        src = [i for i in base.hostile() if base.get(i, 'id') == 10][0]
        s.d[s.uo(src):s.uo(src) + REC] = base.d[base.uo(src):base.uo(src) + REC]
        s.set(src, 'moved', 0)
        s.set(src, 'acted', 0)
        place_hostile_near(s, g, c, 3, which=src)
        place_hostile_near(s, g, c, 5, src=src)
        add(key, s)

    # 5: item use, event 5: low HP + poisoned ally next to each other, inventory filled
    s = fs1_base(5)
    mk_party_state(s)
    m, g, _ = find_map(gdir, s)
    a, b = s.by_id(1), s.by_id(2)
    s.set(a, 'hp', max(1, s.get(a, 'maxhp') // 4))
    s.set(b, 'state', 2)
    s.set(b, 'mp', 0)
    ax, ay = s.get(a, 'x'), s.get(a, 'y')
    occ = s.tiles()
    x, y = free_tile(g, occ, ax, ay, 1)
    s.set(b, 'x', x)
    s.set(b, 'y', y)
    s.set_inventory(ITEMS_MIXED_1)
    s.set_gold(5000)
    add('fs1_item', s)

    # 6: dash (run-up, straight 3 tiles + hit): ids 1, 2, 4 with a flat straight lane each, event 1
    s = fs1_base(1)
    mk_party_state(s)
    m, g, _ = find_map(gdir, s)
    src = generic_enemy(s)
    srcrec = bytes(s.d[s.uo(src):s.uo(src) + REC])
    for i in s.hostile():
        s.remove(i)
    lanes = []
    occ = set(s.tiles())
    for uid in (1, 2, 4):
        u = s.by_id(uid)
        ux, uy = s.get(u, 'x'), s.get(u, 'y')
        sites = [t for t in line_site(g, occ, 5)]
        sites.sort(key=lambda t: abs(t[0] - ux) + abs(t[1] - uy))
        x, y, k = sites[0]
        dx, dy = DIRS[k]
        s.set(u, 'x', x)
        s.set(u, 'y', y)
        s.set(u, 'facing', k)
        for st in range(5):
            occ.add((x + dx * st, y + dy * st))
        for j in range(10, 50):      # the lane's target: a tough generic enemy right behind the 4th tile
            if not s.used(j):
                s.d[s.uo(j):s.uo(j) + REC] = srcrec
                s.set(j, 'x', x + dx * 4)
                s.set(j, 'y', y + dy * 4)
                s.set(j, 'facing', (3, 2, 1, 0)[k])
                s.set(j, 'hp', 999)
                s.set(j, 'maxhp', 999)
                break
        lanes.append((uid, x, y, k))
    add('fs1_dash', s, {'lanes': lanes})

    # 7: shop (event 3 begin); the event file's `restart` label is re-pointed to `begin`
    s = fs1_base(3)
    mk_party_state(s)
    s.set_gold(3000)
    add('fs1_shop', s, {'patch_event': 3})

    # 8: roster tabs: event 8, all party, items + gold
    s = fs1_base(8)
    mk_party_state(s)
    s.set_inventory(ITEMS_MIXED_1)
    s.set_gold(12345)
    for i, uid in enumerate((1, 2, 4)):
        u = s.by_id(uid)
        s.set_pack(u, [2, 3, 1])
    add('fs1_roster', s)

    # 9: the biggest battle map among events 1-25: F3 map, drag / Shift scrolling, F8
    best = None
    for ev in range(1, 26):
        s = fs1_base(ev)
        try:
            m, g, sc = find_map(gdir, s)
        except RuntimeError:
            continue
        area = g.n * g.n
        if best is None or area > best[0]:
            best = (area, ev, m)
    s = fs1_base(best[1])
    mk_party_state(s)
    add('fs1_bigmap', s, {'bigmap': best})

    # 10: named boss, event 9 (id 15) next to the party
    s = fs1_base(9)
    mk_party_state(s)
    m, g, _ = find_map(gdir, s)
    ne = named_enemy(s, 1)
    place_hostile_near(s, g, s.by_id(1), 3, which=ne)
    add('fs1_named2', s)
    return out


def build_fs2(gdir, work):
    out = []

    def add(key, s, extra=None):
        out.append((key, s, extra or {}))

    def hub(ev):
        s = Sav.load(os.path.join(work, 'hub%d' % ev, 'SAVE00.DAT'))
        return s

    def bat(ev):
        s = Sav.load(os.path.join(work, 'b%d' % ev, 'SAVE30.DAT'))
        s.set_turn(0)
        return s

    s = hub(3)
    s.set_gold(3000)
    add('fs2_hub3', s)
    s = hub(7)
    b7 = bat(7)                      # the hub of a direct start has only 2 members: take the 5 of the event 7 battle
    for i in range(10):
        s.d[s.uo(i):s.uo(i) + REC] = b7.d[b7.uo(i):b7.uo(i) + REC]
    for i in s.party():
        s.set(i, 'moved', 1)
        s.set(i, 'acted', 1)
    s.set_gold(9000)
    s.set_inventory(ITEMS_MIXED_2)
    add('fs2_hub7', s)

    s = bat(1)
    mk_party_state(s)
    add('fs2_start', s)

    s = bat(1)
    mk_party_state(s)
    a, b = s.by_id(1), s.by_id(2)
    s.set(a, 'moved', 1)
    s.set(b, 'moved', 1)
    s.set(b, 'acted', 1)
    add('fs2_moved', s)

    s = bat(4)
    mk_party_state(s)
    m, g, _ = find_map(gdir, s)
    ne = named_enemy(s, 2)
    place_hostile_near(s, g, s.by_id(1), 3, which=ne)
    ge = generic_enemy(s)
    place_hostile_near(s, g, s.by_id(3), 4, which=ge)
    add('fs2_named', s)

    # spells + items on event 10 (7 members with spells)
    s = bat(10)
    mk_party_state(s)
    m, g, _ = find_map(gdir, s)
    c = s.by_id(5)
    s.set(c, 'maxmp', 99)
    s.set(c, 'mp', 99)
    base = bat(10)
    src = [i for i in base.hostile() if base.get(i, 'id') == 8][0]
    clear_to_party(s, 0)
    s.d[s.uo(src):s.uo(src) + REC] = base.d[base.uo(src):base.uo(src) + REC]
    s.set(src, 'moved', 0)
    s.set(src, 'acted', 0)
    place_hostile_near(s, g, c, 3, which=src)
    place_hostile_near(s, g, c, 5, src=src)
    add('fs2_spell', s)

    s = bat(10)
    mk_party_state(s)
    m, g, _ = find_map(gdir, s)
    a, b = s.by_id(1), s.by_id(2)
    s.set(a, 'hp', max(1, s.get(a, 'maxhp') // 4))
    s.set(b, 'state', 2)
    x, y = free_tile(g, s.tiles(), s.get(a, 'x'), s.get(a, 'y'), 1)
    s.set(b, 'x', x)
    s.set(b, 'y', y)
    s.set_inventory(ITEMS_MIXED_2)
    s.set_gold(5000)
    add('fs2_item', s)

    s = bat(16)
    mk_party_state(s)
    m, g, _ = find_map(gdir, s)
    ne = named_enemy(s, 2)
    place_hostile_near(s, g, s.by_id(1), 3, which=ne)
    add('fs2_named2', s)
    return out


def gen_fs2_bases(farland, fs2dir, work):
    """Run the port headless: battle-start saves of events 1,4,10,16 and hub saves of events 3 and 7."""
    env = dict(os.environ, SDL_VIDEODRIVER='offscreen', SDL_AUDIODRIVER='dummy',
               PATH='C:/msys64/ucrt64/bin;' + os.environ['PATH'])
    procs = []
    for ev in (1, 4, 7, 10, 16):
        d = os.path.join(work, 'b%d' % ev)
        os.makedirs(d, exist_ok=True)
        e = dict(env, FARLAND_SAVE_DIR=d, FARLAND_STOP_AT_BATTLE='1')
        procs.append(subprocess.Popen([farland, fs2dir, '--fs2', '--event', str(ev), '--autoplay', '--autobattle', '--turbo',
                                       '--max-ms', '900000'], env=e, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
    for ev in (3, 7):
        d = os.path.join(work, 'hub%d' % ev)
        os.makedirs(d, exist_ok=True)
        e = dict(env, FARLAND_SAVE_DIR=d, FS2_TEST_SAVE='0', FS2_TEST_CLICKS='1', FS2_TEST_QUIT='1')
        procs.append(subprocess.Popen([farland, fs2dir, '--fs2', '--event', str(ev), '--autoplay', '--autobattle', '--turbo',
                                       '--max-ms', '900000'], env=e, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
    for p in procs:
        p.wait(timeout=600)


# ----------------------------------------------------------------------------------------------------------------------
def patch_restart_to_begin(src, dst):
    """Original EVENTnn.DAT with the `restart` label re-pointed to `begin` (tools/origtrace/mkinject.py): a load runs the story."""
    d = bytearray(open(src, 'rb').read())
    p, labels = 0, {}
    while d[p] != 0xFF:
        e = d.index(0, p)
        labels[bytes(d[p:e]).decode('latin-1').lower()] = e + 1
        p = e + 5
    struct.pack_into('<I', d, labels['restart'], struct.unpack_from('<I', d, labels['begin'])[0])
    open(dst, 'wb').write(d)




# ----------------------------------------------------------------------------------------------------------------------
# Checklist text (Traditional Chinese): key -> (title, [steps], [compare])
SLOT_TEXT = {
    'fs1_start': ('第1關開場（Lv1，1/2/4 號三人）',
                  ['左鍵點自己的單位（未行動）：應直接進入移動/攻擊模式，沒有選單；按右鍵退回。',
                   '在未行動單位上按右鍵：彈出單位選單（<名字>的行動 / 使用道具 / 地圖…），記下選單出現的位置（滑鼠處？）。',
                   '左鍵點任一敵人（一般敵兵）：跳出「身份」視窗；注意滑鼠是否被自動移到「關閉」鈕。',
                   '按 F8：記下單位選單出現在哪（滑鼠處或固定位置）。',
                   '地圖拖曳：在空地按住左鍵拖；再按住 Shift 左鍵拖（游標變手形）。',
                   'F3 整體地圖：在地圖不同位置點一下（視野跳到該處），任意鍵離開；注意游標形狀。',
                   'F2 角色一覽：切換 能力 / 裝備 / 特技 / 道具 四頁，按「移動」「關閉」。',
                   'F10 結束回合對話框（是/否）。'],
                  ['選單/視窗位置（像素）與項目文字、灰階項目', '游標形狀（箭頭/手形/X/十字）', '拖曳與 F3 點選後的視野位置']),
    'fs1_moved': ('第1關：已移動/已行動單位的右鍵選單',
                  ['1 號：已移動、未行動。在他身上按右鍵：「<名字>的行動」標題應為灰色，魔法/道具視狀況。',
                   '2 號：已移動且已行動。右鍵：行動、魔法、道具全灰。',
                   '4 號：未行動，右鍵作為對照。',
                   '左鍵點 1 號：已移動但還能攻擊時應直接進入攻擊模式；點 2 號（已行動）應跳出選單。'],
                  ['標題灰色與否、各項灰階', '左鍵點已行動單位時是否出現選單']),
    'fs1_named': ('第2關：具名敵人（9 號）與一般敵人的「身份」視窗',
                  ['左鍵點具名敵人（離主角 3 格，id 9）：身份視窗（有頭像版，視窗 145）。',
                   '左鍵點一般敵人（離 2 號 4 格）：身份視窗（小視窗 144，有種族說明）。',
                   '兩個視窗都按 Esc 關閉；也試 Enter 與「關閉」鈕。'],
                  ['視窗大小/位置、頭像、各欄數值格式（HP/MP/五項能力/等級/經驗值）、屬性圖示、狀態字', '種族說明文字']),
    'fs1_spell29': ('第18關：施魔法確認選單（守護天使．梅喜雅，魔法 29）',
                    ['5 號（MP 99）按右鍵 > <名字>的魔法/特技 > 守護天使．梅喜雅。',
                     '畫面出現可施放範圍；左鍵點「有敵人」的格子（距離 3 與 5 各一）：出現「您確定要在這裡施魔法嗎？」與 施魔法/不施魔法 選單。',
                     '選「不施魔法」，再選一次魔法，左鍵點「沒有敵人」的範圍內空格：選單應為「沒有施魔法的對象」(灰) / 不施魔法。',
                     '最後選「施魔法」看施放動畫（變色/波紋），結束後觀察經驗值對話框。'],
                    ['確認選單位置/項目/灰階', '施放動畫、調色盤變化、傷害數字位置', '施放後的等待時間與 EXP 對話框']),
    'fs1_spell35': ('第18關：施魔法確認選單（地震，魔法 35「波紋」）',
                    ['9 號（MP 99）右鍵 > 魔法/特技 > 地震。流程同上一欄（有目標 / 無目標 / 施放）。'],
                    ['同上，另比對震動/波紋動畫']),
    'fs1_item': ('第5關：使用道具',
                 ['1 號 HP 剩 1/4，2 號中毒且與他相鄰。道具欄：藥草、解毒…共 8 種。',
                  '1 號右鍵 > 使用道具 > 藥草，左鍵點自己（或相鄰的 2 號）：應直接執行，不會有確認選單。',
                  '2 號再用 解毒；觀察道具個數 (%3d個) 是否減少。',
                  '選道具後按右鍵可取消回到單位選單？（記錄兩邊行為）。'],
                 ['道具子選單的格式、個數', '使用動畫與 HP/狀態變化']),
    'fs1_dash': ('第1關：助跑攻擊（1/2/4 號，跳躍/衝刺攻擊）',
                 ['三個直線跑道，各有一個敵人（HP 999）站在第 4 格：出生時單位已面向跑道。',
                  '左鍵點單位進入移動模式，點「直線第 3 格」（走 3 步、方向不變）後選攻擊目標（相鄰那隻敵人）。',
                  '觀察攻擊動畫：衝刺攻擊的跳躍/殘影、必殺（傷害約為普通 180%）。三位角色各做一次。',
                  '對照：同一單位改走 2 步或轉彎再攻擊，應為普通攻擊。'],
                 ['動畫畫面（跳躍高度、位置）', '傷害數字、是否必殺字樣', '攻擊後等待時間']),
    'fs1_shop': ('第3關：商店畫面（劇情一開始的商店）',
                 ['讀檔後會從第3關劇情開頭播放（本欄的 EVENT03 已改成從頭播）；按左鍵快轉對話，直到跳出商店。',
                  '商店畫面：點各列看說明；購買 > 選購買者 / 輸入數量；持有金；雙擊列 = 購買；「走出商店」確認框。',
                  '購買一件武器（要選人）與一件道具（要輸入數量）。'],
                 ['視窗版面、列高、價錢欄、說明文字', '購買對話框（請問是誰要買呢？/要買幾個呢？）', '持有金變化']),
    'fs1_roster': ('第8關：角色一覽 裝備 / 特技 / 道具 頁',
                   ['F2 開角色一覽：選不同角色，依序看 能力 / 裝備 / 特技 / 道具。',
                    '裝備頁：雙擊或右鍵持有物 > 裝備 / 販賣 / 交給；雙擊或右鍵已裝備欄 > 解開。',
                    '特技頁：魔法清單與 MP。道具頁：單擊列 > 販賣 / 雙擊（賣出數量對話框），持有金 12345。'],
                   ['各頁版面與文字', '右鍵選單項目（是否灰階、價格 = 原價/2）', '賣出數量對話框']),
    'fs1_bigmap': ('最大戰鬥地圖（第%d關）：F3 / 拖曳 / F8',
                   ['F3 整體地圖：藍點=我方、紅點=敵人、十字=目前視野中心；在地圖各處點擊。',
                    '用拖曳和 Shift+拖曳把視野移到地圖四個角落，看捲動是否受限。',
                    '連續按 F8 十次：每次視野跳到下一個單位並彈出選單；記錄順序與選單位置。'],
                   ['F3 點擊後視野中心位置', '捲動邊界', 'F8 的單位順序與選單位置']),
    'fs1_named2': ('第9關：具名敵人（15 號）身份視窗',
                   ['左鍵點具名敵人（離主角 3 格）：身份視窗；與一般敵人比較。'],
                   ['同第2關']),
    'fs2_hub3': ('第3天 城鎮（旅館/公會/武器店/雜貨店 已開放，持有金 3000）',
                 ['游標移到各地點：變成手形、顯示地點名稱；左鍵進入。',
                  '右鍵點城鎮：右鍵選單 移動 / 顯示可去的場所 / 人物一覽 / 全畫面顯示 / 系統（讀取 儲存）/ 環境設定 / 結束遊戲。',
                  '進武器店、雜貨店：商店畫面（購買、選購買者、數量）。',
                  'F2 人物一覽（僅 2 人）。'],
                 ['地點熱區範圍、名稱氣球位置', '右鍵選單位置與項目', '商店畫面']),
    'fs2_hub7': ('第7天 城鎮（5 人隊伍，持有金 9000，8 種道具）',
                 ['F2 人物一覽：看 裝備 / 特技 / 道具 頁（道具頁有 8 種）。',
                  '進雜貨店 > 販賣：賣出道具；武器店購買裝備後在人物一覽的裝備頁裝備。',
                  '右鍵選單 > 移動 > 各地點。'],
                 ['人物一覽各頁', '賣出價（原價）與數量對話框']),
    'fs2_start': ('第1章 戰鬥開場（2 人）',
                  ['同 1 代第 1 列：右鍵未行動單位、左鍵點敵人（一般敵人 id 8）、F8 選單位置、拖曳/Shift 捲動、F3 整體地圖、F2 角色一覽。'],
                  ['同 1 代第 1 列']),
    'fs2_moved': ('第1章：已移動/已行動單位選單',
                  ['1 號已移動未行動、2 號已移動且已行動：右鍵看標題灰階；左鍵點兩人看反應。'],
                  ['標題灰色、各項灰階']),
    'fs2_named': ('第4章：具名敵人（id 20）身份視窗',
                  ['左鍵點具名敵人（離 1 號 3 格）與一般敵人（離 3 號 4 格）。'],
                  ['身份視窗版面（2 代）']),
    'fs2_spell': ('第10章：施魔法確認選單（5 號 MP 99）',
                  ['5 號右鍵 > 魔法/特技 > 任選一個攻擊魔法；左鍵點有敵人格（距離 3、5）與空格；選 施魔法 / 不施魔法。'],
                  ['確認選單、無目標變體、施放動畫']),
    'fs2_item': ('第10章：使用道具',
                 ['1 號 HP 剩 1/4、2 號中毒且相鄰。1 號右鍵 > 使用道具 > 薄荷草 / 解毒草…對自己或 2 號使用。'],
                 ['道具子選單格式、使用動畫']),
    'fs2_named2': ('第16章：具名敵人（id 25）身份視窗',
                   ['左鍵點具名敵人（離 1 號 3 格）。原版畫面上此敵人是一個大型的有翼人像（Boss）。',
                    '已知：重構版讀檔時會印出 apd: bad or missing SPRITE/CHAR_72A.APD，Boss 可能沒畫出來，請特別看這一點。'],
                   ['Boss 是否顯示', '身份視窗']),
}


def write_text(path, text, crlf=True, enc='utf-8'):
    if crlf:
        text = text.replace('\r\n', '\n').replace('\n', '\r\n')
    with open(path, 'wb') as f:
        f.write(text.encode(enc))


def build_checklist(rows):
    L = ['# 驗證清單（滑鼠操作的場景：原版與重構版並排比對）', '',
         '## 怎麼用', '',
         '1. 原版：雙擊「原版1代驗證.bat」（2 代用「原版2代驗證.bat」）。DOSBox 開 Win95（約 1 分鐘），在桌面開啟遊戲（%s），進入後在存檔清單（或標題畫面的「讀取」）點下表「列」那一格，按讀取。' % DESKTOP_HINT,
         '2. 重構版：雙擊「重構版1代驗證.bat」（或 2 代），標題畫面選讀取，同樣點下表的列。兩邊讀同一份存檔。',
         '3. 兩邊視窗並排，照「做什麼」操作，比對「比對什麼」，把差異寫在每欄的「記錄」行（直接編輯本檔）。',
         '4. 每次啟動原版 bat，都會把本套存檔（含 0 位元組的空欄位，共 32 檔）複製到原版副本的存檔夾，蓋掉同編號的檔（副本裡自己另存的檔也會被蓋掉；你原本的安裝不受影響）。原版的 Win95 副本在 `original\\c.img`，不是你原本的安裝；CD 音樂指向你原本的 ISO 資料夾（唯讀使用）。',
         '5. 對話快轉：原版按住 Ctrl；戰鬥讀檔後都是我方第一回合。', '',
         '存檔為原版格式，列 N = `SAVE(N-1).DAT`。1 代的存檔清單文字是遊戲內建的關卡名（無法自訂），2 代標題已改為「驗證NN …」。', '']
    for game in (1, 2):
        L += ['## %d 代' % game, '', '| 列 | 存檔 | 內容 |', '|---|---|---|']
        for r in rows[game]:
            L.append('| %d | SAVE%02d.DAT | %s |' % (r['slot'] + 1, r['slot'], r['title']))
        L.append('')
        for r in rows[game]:
            _t, steps, cmp_ = SLOT_TEXT[r['key']]
            L += ['### %d 代 第 %d 列（SAVE%02d）%s' % (game, r['slot'] + 1, r['slot'], r['title']), '', '做什麼：']
            L += ['%d. %s' % (i + 1, x) for i, x in enumerate(steps)]
            if r.get('note'):
                L += ['', '備註：' + r['note']]
            L += ['', '比對什麼：' + '；'.join(cmp_), '', '記錄（原版）：', '', '記錄（重構版）：', '', '差異：', '']
    return '\n'.join(L)


DESKTOP_HINT = '雙擊桌面圖示「神奇傳說」= 1 代、「神奇傳說2~時空道標」= 2 代，啟動器直接按確定'


def autoexec(game, saves_rel, host_cd, event_patch, imgpath='.\\c.img'):
    g = 'fs2' if game == 2 else 'fs'
    cue = 'FS2_Music.cue' if game == 2 else 'FS_Music.cue'
    lines = ['[autoexec]',
             'imgmount c %s -t hdd -ide 1m' % imgpath,
             'imgmount d "%s\\%s" -t cdrom -ide 2m' % (host_cd, cue),
             'mount e "%s"' % saves_rel,
             r'copy e:\save??.dat c:\tgl\%s\save\ ' % g]
    if event_patch:
        lines.append(r'copy e:\event%02d.dat c:\tgl\%s\data\ ' % (event_patch, g))
    lines += ['mount -u e', 'boot -l c']
    return '\r\n'.join(lines) + '\r\n'


def make_conf(src_conf, dst, game, event_patch):
    """The owner's conf with only the [autoexec] section replaced (mount the kit saves, copy them into the c.img copy)."""
    t = open(src_conf, 'rb').read().decode('latin-1').replace('\r\n', '\n')
    i = t.index('[autoexec]')
    ae = autoexec(game, r'..\saves\fs%d' % game, r'..\..\Win95 on DOSBox\DOSBox\ISO', event_patch).replace('\r\n', '\n')
    open(dst, 'wb').write((t[:i] + ae).replace('\n', '\r\n').encode('latin-1'))


def copy_data(src, dst):
    """Game data copy without the shipped SAVE folder content."""
    shutil.copytree(src, dst, ignore=lambda d, names: [n for n in names if n.upper() == 'SAVE' and os.path.basename(d).upper() in ('FS', 'FS2')])
    os.makedirs(os.path.join(dst, 'SAVE'), exist_ok=True)


def build_launchers(kit, rows, a):
    win95 = os.path.join(BASE, 'Win95 on DOSBox', 'DOSBox')
    orig = os.path.join(kit, 'original')
    os.makedirs(orig, exist_ok=True)
    for f in ('DOSBox-Daum.exe', 'README.TXT'):
        shutil.copyfile(os.path.join(win95, f), os.path.join(orig, f))
    if not (os.path.exists(os.path.join(orig, 'c.img')) and os.path.getsize(os.path.join(orig, 'c.img')) == os.path.getsize(os.path.join(win95, 'c.img'))):
        shutil.copyfile(os.path.join(win95, 'c.img'), os.path.join(orig, 'c.img'))
    patches = {g: [r['patch'] for r in rows[g] if r.get('patch')] for g in (1, 2)}
    for g, conf in ((1, 'FS.conf'), (2, 'FS2.conf')):
        make_conf(os.path.join(win95, conf), os.path.join(orig, 'FS%d.conf' % g), g, patches[g][0] if patches[g] else 0)
        write_text(os.path.join(kit, '原版%d代驗證.bat' % g),
                   '@echo off\r\nrem Original Farland Saga %d in DOSBox (private copy of the Win95 image, see original\\FS%d.conf)\r\n'
                   'cd /d "%%~dp0original"\r\nstart "" DOSBox-Daum.exe -conf FS%d.conf\r\n' % (g, g, g), enc='ascii')
    # port
    pt = os.path.join(kit, 'port')
    os.makedirs(pt, exist_ok=True)
    for f in os.listdir(os.path.abspath(a.port_dist)):
        if f.lower().endswith(('.exe', '.dll', '.txt', '.md', '.example')):
            shutil.copyfile(os.path.join(os.path.abspath(a.port_dist), f), os.path.join(pt, f))
    for g, name in ((1, 'FS'), (2, 'FS2')):
        dst = os.path.join(pt, name)
        if os.path.isdir(dst):
            shutil.rmtree(dst)
        copy_data(os.path.join(BASE, 'extracted', 'TGL', name), dst)
        for f in os.listdir(os.path.join(kit, 'saves', 'fs%d' % g)):
            src = os.path.join(kit, 'saves', 'fs%d' % g, f)
            if f.upper().startswith('SAVE'):
                shutil.copyfile(src, os.path.join(dst, 'SAVE', f))
            else:
                shutil.copyfile(src, os.path.join(dst, 'DATA', f))
        extra = ' --fs2' if g == 2 else ''
        write_text(os.path.join(kit, '重構版%d代驗證.bat' % g),
                   '@echo off\r\nrem Farland Saga %d port (game data copy in port\\%s, saves in port\\%s\\SAVE)\r\n'
                   'cd /d "%%~dp0port"\r\nfarland.exe "%%~dp0port\\%s"%s --cd "%%~dp0..\\Win95 on DOSBox\\DOSBox\\ISO\\%s"\r\n'
                   'if errorlevel 1 pause\r\n' % (g, name, name, name, extra, 'FS2_Music.CUE' if g == 2 else 'FS_Music.CUE'), enc='ascii')
    for r in rows[1] + rows[2]:
        r['title'] = SLOT_TEXT[r['key']][0] % r['arg'] if '%d' in SLOT_TEXT[r['key']][0] else SLOT_TEXT[r['key']][0]
    write_text(os.path.join(kit, '驗證清單.md'), build_checklist(rows))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--kit', required=True)
    ap.add_argument('--port-dist', default=os.path.join(REPO, 'dist', 'farland'))
    ap.add_argument('--work', default=None, help='scratch dir for the FS2 base saves (default <kit>/_work, delete afterwards)')
    ap.add_argument('--stage', default='all', choices=('saves', 'all'))
    a = ap.parse_args()
    kit = os.path.abspath(a.kit)
    work = os.path.abspath(a.work) if a.work else os.path.join(kit, '_work')
    os.makedirs(work, exist_ok=True)
    gd1 = os.path.join(BASE, 'extracted', 'TGL', 'FS')
    gd2 = os.path.join(BASE, 'extracted', 'TGL', 'FS2')
    farland = os.path.join(os.path.abspath(a.port_dist), 'farland.exe')
    if not os.path.exists(os.path.join(work, 'b1', 'SAVE30.DAT')):
        gen_fs2_bases(farland, gd2, work)

    rows = {1: [], 2: []}
    for game, built, sd in ((1, build_fs1(gd1), 'fs1'), (2, build_fs2(gd2, work), 'fs2')):
        d = os.path.join(kit, 'saves', sd)
        os.makedirs(d, exist_ok=True)
        for f in glob.glob(os.path.join(d, '*')):
            os.remove(f)
        for slot, (key, s, extra) in enumerate(built):
            if game == 2:
                s.set_title('驗證%02d %s' % (slot + 1, SLOT_TEXT[key][0].split('（')[0].split('：')[0][:8]))
            open(os.path.join(d, 'SAVE%02d.DAT' % slot), 'wb').write(s.d)
            row = dict(slot=slot, key=key, event=s.event(), arg=extra.get('bigmap', (0, 0))[1])
            if 'patch_event' in extra:
                patch_restart_to_begin(os.path.join(gd1, 'DATA', 'EVENT%02d.DAT' % extra['patch_event']),
                                       os.path.join(d, 'EVENT%02d.DAT' % extra['patch_event']))
                row['patch'] = extra['patch_event']
                row['note'] = '本列把 EVENT%02d 的讀檔入口改為劇情開頭（`saves\\fs1\\EVENT%02d.DAT`，兩邊都套用），所以讀檔後先看到劇情。' % (
                    extra['patch_event'], extra['patch_event'])
            rows[game].append(row)
        for slot in range(len(built), 32):   # the original lists every slot file: the shipped ones are 0-byte placeholders
            open(os.path.join(d, 'SAVE%02d.DAT' % slot), 'wb').close()
    if a.stage == 'saves':
        return
    build_launchers(kit, rows, a)


if __name__ == '__main__':
    main()
