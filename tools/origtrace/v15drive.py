"""V15: run the self-centred-spell and item steps of v15scen.py in the ORIGINAL (served instance loaded from the injected layout save).

  python v15drive.py --game 2 --inst 61 --steps out/v15/l2_steps.json --layout out/v15/l2_SAVE30.DAT --out out/v15/o2 [--only 1,3]

Reuses v13drive.py (skip-if-zero command stub, map grid, park tiles, settle, buff snapshot), v3drive.py (SEQ lines) and v3lib.py.  Differences:
  * kind 'c' (spell of shape 3 / 4 / 5, nothing to choose): the caster is selected with the cursor words + ENTER, dummies / sets / RNG are poked
    BEFORE the injected WM_COMMAND (the guest memory reads as zeros while the cast popup runs), then `C` answers the cast question.
  * kind 'i' (item): WM_COMMAND 6000 + item opens target mode (UI 4); the target tile is chosen with the cursor words + ENTER (an item runs at once).
  * FS1 / FS2 addresses (map grid, inventory, "memory readable" word) per game; v13drive's module constants are patched for FS1.
Output: <out>.log with the same SEQ lines as the port ("SEQ n slot ..", "SEQ n buff slot ..", "SEQ n stats slot ..", plus V15's "SEQ n x slot .." for
max HP / MP, base stats, moved / acted / charged / persist words and "SEQ n inv idx .." for the inventory), `PLAN n {json}` per step."""
import argparse
import json
import os
import struct
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v13drive as V      # noqa: E402
from v13drive import settle, snapb, units_at, park_tiles  # noqa: E402
from v3drive import seq_lines, wait_ui  # noqa: E402

G = {1: dict(modew=0x45de6c, inv=0x462c98, grid=(0x45cf80, 0x45cf84, 0x45ccdc, 0x45cfa4, 0x45cfa8),
             res=0x450120, nres=0x450990, rstate=0x45099c, rtotal=0x4509ac, ractor=0x4509a4),
     2: dict(modew=0x47020c, inv=0x4752c0, grid=(0x46f178, 0x46f17c, 0x46f120, 0x46f1a8, 0x46f1ac),
             res=0x462078, nres=0x4628e8, rstate=0x4628f4, rtotal=0x462904, ractor=0x4628fc, phase=(0x46f1d8, 0x46e314, 0x45e7ec))}
DX = (0, 1, -1, 0)      # facing 0 +y, 1 +x, 2 -x, 3 -y
DY = (1, 0, 0, -1)
FLD = dict(hp=(0x26, '<h'), mp=(0x2a, '<h'), exp=(0x2c, '<h'), lv=(0x04, '<H'), st=(0x10, '<H'), x=(0x08, '<i'), y=(0x0c, '<i'),
           mhp=(0x24, '<h'), mmp=(0x28, '<h'), bst=(0x4c, '<h'), bdf=(0x4e, '<h'), bwi=(0x50, '<h'), bmg=(0x52, '<h'), bag=(0x54, '<h'),
           per=(0x68, '<i'), fac=(0x06, '<H'), wp=(0x14, '<H'), chg=(0x64, '<i'))   # wp: weapon item (V37 bow steps), chg: charged flag (V37 ATTACK6 steps); the port's seq has the same fields


class Grid(V.Grid):
    def __init__(self, o, game):
        A = G[game]['grid']
        self.o = o
        self.a, self.b = o.m.u32(A[0]), o.m.u32(A[1])
        self.stride = self.a + self.b - 1
        self.tab, self.base, self.idxt = o.m.u32(A[2]), o.m.u32(A[3]), o.m.u32(A[4])
        self.cache = {}


def xsnap(o):
    """fields the V3 snapshot lacks: max HP / MP, base stats, moved / acted / charged / persist (same order as battle.c seq_snapx)"""
    out = {}
    for k in range(50):
        b = o.unit(k)
        if not struct.unpack_from('<H', b, 0)[0]:
            continue
        mhp, = struct.unpack_from('<h', b, 0x24)
        mmp, = struct.unpack_from('<h', b, 0x28)
        out[k] = (mhp, mmp) + struct.unpack_from('<5h', b, 0x2e) + struct.unpack_from('<4i', b, 0x5c)
    return out


class PalTrace(threading.Thread):
    """--palwatch (V18): spin on the palette effect buffer of spells 29 / 35 (FS1 0x45d040: 91 RGBQUADs, tick counter 0x45d440, clock 0x45d4cc, rotation
    clock 0x45d4d8) and log every change with the wall time (the same clock as the `# key` lines).  Reads return zeros while a popup runs: skipped."""
    BUF, CNT, CLK = 0x45d040, 0x45d440, 0x45d4cc

    def __init__(self, o, game):
        super().__init__(daemon=True)
        self.o, self.stop_ev, self.rows = o, threading.Event(), []
        self.modew = G[game]['modew']

    def run(self):
        last = None
        while not self.stop_ev.is_set():
            try:
                if not self.o.m.u16(self.modew):
                    time.sleep(0.002)
                    continue
                t = time.time()
                v = (self.o.m.u32(self.CNT), self.o.m.read(self.BUF, 0x16c))
                if v != last:
                    self.rows.append((t, v[0], self.o.m.u32(self.CLK), v[1].hex()))
                    last = v
            except Exception:
                pass
            time.sleep(0.001)


class ResTrace(threading.Thread):
    """--memdump: poll the result-phase globals (actor pointer, result count, phase state, EXP total) while a step runs and log every change"""
    def __init__(self, o, game):
        super().__init__(daemon=True)
        self.o, self.A, self.stop_ev, self.rows = o, G[game], threading.Event(), []

    def run(self):
        last, t0 = None, time.time()
        while not self.stop_ev.is_set():
            try:
                A = self.A
                v = (self.o.m.u32(A['ractor']), self.o.m.u32(A['nres']), self.o.m.u32(A['rstate']), self.o.m.u32(A['rtotal'])) +                     tuple(self.o.m.u32(x) for x in A.get('phase', ())) + (self.o.m.u16(A['modew']), self.o.ui())
                if v != last:
                    self.rows.append((round(time.time() - t0, 2),) + v)
                    last = v
            except Exception as e:
                if last != 'err':
                    self.rows.append((round(time.time() - t0, 2), 'ERR', repr(e)[:60]))
                    last = 'err'
            time.sleep(0.04)


def res_dump(o, game):
    """the result list (28-byte entries: target pointer, x, y, ..., +0x14 value) as the original leaves it after the action"""
    A = G[game]
    n = o.m.u32(A['nres'])
    out = ['state %d count %d total %d' % (o.m.u32(A['rstate']), n, o.m.u32(A['rtotal']))]
    for i in range(min(n, 20)):
        e = struct.unpack('<7i', o.m.read(A['res'] + 0x1c * i, 0x1c))
        out.append('e%d %s' % (i, ' '.join('%x' % (x & 0xffffffff) for x in e)))
    return out


def inv_read(o, game):
    b = o.m.read(G[game]['inv'], 320)
    return [struct.unpack_from('<hh', b, 4 * k) for k in range(80)]


def apply_sets(o, sets):
    for s_ in sets:
        sl, rest = s_.split(':')
        fld, val = rest.split('=')
        off, fmt = FLD[fld]
        o.uw(int(sl), off, int(val), fmt)


def resolve_sets(st, who_map, sets):
    out = []
    for s_ in sets:
        who, rest = s_.split(':')
        if who in who_map:
            for sl in who_map[who]:
                out.append('%d:%s' % (sl, rest))
        else:
            out.append(s_)
    return out


def find_tile(grid, ax, ay, d, how, facing, taken, k=0):
    """a free tile (attr0 == attr1 == 0) at Manhattan distance d from (ax, ay); how: any / front / back / side / hi / lo"""
    h0 = (grid.cell(ax, ay) or (0,))[0]
    f = facing if facing in (0, 1, 2, 3) else 0
    if how in ('front', 'back', 'side'):
        if how == 'front':
            cand = [(ax + DX[f] * d, ay + DY[f] * d)]
        elif how == 'back':
            cand = [(ax - DX[f] * d, ay - DY[f] * d)]
        else:
            px, py = DY[f], DX[f]
            cand = [(ax + px * d, ay + py * d), (ax - px * d, ay - py * d)]
        for c in cand:
            if grid.free(*c) and c not in taken:
                return c
        return None
    cand = []
    for dx in range(-d, d + 1):
        r = d - abs(dx)
        for dy in {r, -r}:
            c = (ax + dx, ay + dy)
            if grid.free(*c) and c not in taken:
                cand.append((dx, dy, c))
    if not cand:
        return None
    if how in ('hi', 'lo'):
        def dh(e):
            return abs((grid.cell(*e[2]) or (0,))[0] - h0)
        if how == 'hi':
            cand.sort(key=lambda e: -dh(e))
        else:
            cand = [e for e in cand if 1 <= dh(e) <= 4] or cand
            cand.sort(key=lambda e: dh(e))
        return cand[0][2]
    cand.sort(key=lambda e: ((e[0] * 7 + e[1] * 3 + k * 5) % 11, e[0], e[1]))
    return cand[0][2]


def escape_target(o, ax, ay):
    """V18: leave item target mode after a refused target (FS1 ignores ESC there).  Consumables accept the user itself (range 0..1), but equipment
    used as an item (FS1) has the weapon's range and refuses the user too; the range map is built when the mode starts, so moving a friend does
    not help.  What does: a second injected item command (item 1, a potion that must be in the inventory) restarts the target mode with
    range 0..1, then ENTER on the user.  Returns True when done (the step's own lines are not printed, only its refusal)."""
    o.post_cmd(6001, 4)
    time.sleep(1.5)
    if o.ui() != 4:
        return False
    o.cursor(ax, ay)
    o.keys('ENTER')
    return True


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--game', type=int, required=True)
    ap.add_argument('--inst', type=int, required=True)
    ap.add_argument('--steps', required=True)
    ap.add_argument('--layout', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--only')
    ap.add_argument('--probe', action='store_true')
    ap.add_argument('--shots', type=float, default=0, help='with --memdump: press the DOSBox capture key every N seconds during a step')
    ap.add_argument('--palwatch', action='store_true', help='V18: log the palette effect buffer of spells 29 / 35 (PAL file next to the log)')
    ap.add_argument('--memdump', action='store_true', help='log the result-phase globals during a step and the result list after it (MEM lines)')
    a = ap.parse_args()
    game = a.game
    V.MODEW = G[game]['modew']
    MODEW = V.MODEW
    steps = json.load(open(a.steps))
    only = set()
    if a.only:
        for part in a.only.split(','):
            if '-' in part:
                lo, hi = part.split('-')
                only |= set(range(int(lo), int(hi) + 1))
            else:
                only.add(int(part))
    o = V.Orig(a.inst, game, out=a.out + '.jsonl')
    o.hook_install()
    fails = []

    def wr(va, data):
        """write + read back (a poke can fail silently while the host trims the guest's pages; V15 saw hp / inventory pokes lost)"""
        for _ in range(8):
            o.m.write(va, data)
            if o.m.read(va, len(data)) == bytes(data):
                return True
            time.sleep(0.05)
        fails.append(va)
        return False

    def uw_checked(slot, off, v, fmt='<h'):
        wr(o.a['units'] + 0x7c * slot + off, struct.pack(fmt, v))
    o.uw = uw_checked
    d = open(a.layout, 'rb').read()
    hdr = struct.unpack_from('<I', d, 0)[0]
    o.exp0, o.base0 = {}, {}
    for k in range(50):
        b = bytearray(d[hdr + 0x7c * k: hdr + 0x7c * (k + 1)])
        if not struct.unpack_from('<H', b, 0)[0]:
            continue
        if k in steps[0]['pool']:
            struct.pack_into('<h', b, 0x34, steps[0]['pool_mgr'])
        o.exp0[k] = struct.unpack_from('<h', b, 0x2c)[0]
        o.base0[k] = bytes(b[4:6]) + bytes(b[0x24:0x26]) + bytes(b[0x28:0x2a]) + bytes(b[0x2e:0x38])
    inv0 = [(it, 9) for it in steps[0]['inv']] + [(0, 0)] * (80 - len(steps[0]['inv']))
    log = open(a.out + '.log', 'a')

    def L(s):
        print(s)
        sys.stdout.flush()
        log.write(s + '\n')
        log.flush()
    t0 = time.time()
    for _ in range(40):
        s = o.last.get('s')
        if s and s['mode'] == 'script':
            o.keys('ENTER')
            time.sleep(1.2)
        elif o.idle():
            break
        else:
            time.sleep(0.5)
    if not o.wait_idle(40, 1.5):
        L('battle never became idle')
        o.close()
        return
    grid = Grid(o, game)
    base = {int(k): tuple(v) for k, v in steps[0]['base'].items()}
    pool = steps[0]['pool']
    parkf = a.out + '_park.json'
    if os.path.exists(parkf):
        park = [tuple(p) for p in json.load(open(parkf))]
    else:
        park = park_tiles(o, grid, base, len(pool))
        json.dump(park, open(parkf, 'w'))
    L('# park %s stride %d' % (park, grid.stride))
    party_slots = sorted(base)
    for n, st in enumerate(steps, 1):
        if only and n not in only:
            continue
        if not settle(o, 60, 2.0):
            L('step %d: not idle, aborting' % n)
            break
        o.step = 0
        o.restore()
        for k in range(50):
            if k in o.exp0:
                o.m.write(o.a['units'] + 0x7c * k + 0x64, bytes(8))        # charged, persist
                # v3lib.Orig.restore refills HP / MP from the OLD maximum (after a +5 max HP / MP item it left hp > max): refill from the layout's
                mhp, = struct.unpack_from('<h', o.base0[k], 2)
                mmp, = struct.unpack_from('<h', o.base0[k], 4)
                o.uw(k, 0x26, mhp)
                o.uw(k, 0x2a, mmp)
        for k, (x, y) in base.items():
            o.uw(k, 8, x, '<i')
            o.uw(k, 0xc, y, '<i')
        for sl, (x, y) in zip(pool, park):
            o.uw(sl, 8, x, '<i')
            o.uw(sl, 0xc, y, '<i')
        for k, (it, c) in enumerate(inv0):
            wr(G[game]['inv'] + 4 * k, struct.pack('<hh', it, c))
        if fails:
            L('# note: %d pokes failed to stick: %s' % (len(fails), [hex(x) for x in fails[:6]]))
            del fails[:]
        time.sleep(0.3)
        ai = st['actor']
        ax, ay = base[ai]
        place = {}
        who = {'C': [ai], 'U': [ai], 'F': party_slots, 'E': []}
        taken = set(base.values())
        fc = struct.unpack_from('<H', o.unit(ai), 6)[0]
        tile = (ax, ay)
        if st['kind'] == 'c':
            for i, p in enumerate(st['place']):
                t = find_tile(grid, ax, ay, p['d'], p['dir'], fc, taken, i)
                if t is None:
                    L('# step %d: no free tile for %s' % (n, p))
                    continue
                taken.add(t)
                place[pool[i]] = t
                who['D%d' % i] = [pool[i]]
            who['E'] = list(place)
            if st['shape'] == 5 and pool[0] in place:
                tile = place[pool[0]]          # the tile chosen in target mode
        else:
            tk = st['tkind']
            if tk == 'self':
                who['T'] = [ai]
            else:
                tgt = pool[0] if tk == 'dummy' else st.get('target_slot', [k for k in party_slots if k != ai][(n * 3) % (len(party_slots) - 1)])
                adj = None
                td = st.get('tdist', 1)        # V18: items with a range beyond 1 (equipment used as an item) get a target at that distance
                if td == 1:
                    h0 = (grid.cell(ax, ay) or (0,))[0]
                    for dx, dy in ((0, 1), (1, 0), (-1, 0), (0, -1)):
                        c = (ax + dx, ay + dy)
                        # V37: a weapon cannot strike across a height step > 4 (rules.c / FS.EXE): the w2 steps of slots 2 - 6 were refused on both sides
                        if st.get('kind') == 'w' and abs((grid.cell(*c) or (0,))[0] - h0) > 4:
                            continue
                        if grid.free(*c) and c not in taken:
                            adj = c
                            break
                else:
                    adj = find_tile(grid, ax, ay, td, 'any', fc, taken, n)
                if adj is None:
                    L('step %d %s: no free tile next to the user' % (n, st['name']))
                    continue
                place[tgt] = adj
                who['T'] = [tgt]
                tile = adj
        sets = resolve_sets(st, who, st['sets'])
        for _try in range(3):
            o.cursor(ax, ay)
            o.keys('ENTER')
            wait_ui(o, 1, 12.0)
            if o.ui() == 1:
                break
            L('# unit not selected (ui %d), again' % o.ui())
            time.sleep(2.0)
        if o.ui() != 1:
            L('step %d %s: unit not selected (ui %d), stopping (no ESC: it would open the context menu)' % (n, st['name'], o.ui()))
            break
        # placements and sets AFTER the unit is selected (a dead party unit poked at idle blocked the selection of the next step)
        for sl, (x, y) in place.items():
            o.uw(sl, 8, x, '<i')
            o.uw(sl, 0xc, y, '<i')
        apply_sets(o, sets)
        time.sleep(0.4)
        pre = o.snap()
        preb = snapb(o)
        prex = xsnap(o)
        preinv = inv_read(o, game)
        o.step = n
        L('# step %d %s t=%.1f' % (n, st['name'], time.time() - t0))
        # the sets the port replays = the state the original really had before the action (a poke can fail silently): hp / mp / state of every
        # unit that differs from the restored baseline (max HP / MP from the layout, state 0)
        real = []
        for k, v in sorted(pre.items()):
            mhp = struct.unpack_from('<h', o.base0[k][2:4])[0] if k in o.base0 else v[1]
            mmp = struct.unpack_from('<h', o.base0[k][4:6])[0] if k in o.base0 else v[2]
            if v[1] != mhp:
                real.append('%d:hp=%d' % (k, v[1]))
            if v[2] != mmp:
                real.append('%d:mp=%d' % (k, v[2]))
            if v[5] != 0:
                real.append('%d:st=%d' % (k, v[5]))
        if sorted(real) != sorted(x for x in sets if x.split(':')[1].split('=')[0] in ('hp', 'mp', 'st')):
            L('# note: pre-state differs from the requested sets: requested %s actual %s' % (sets, real))
        L('PLAN %d %s' % (n, json.dumps(dict(actor=ai, id=st['id'], tx=tile[0], ty=tile[1], place={str(k): v for k, v in place.items()},
                                              sets=real, rng=st['rng'], kind=st['kind']))))
        refused = False
        rt = None
        pt = None
        if a.palwatch:
            pt = PalTrace(o, game)
            pt.start()
        if a.memdump:
            rt = ResTrace(o, game)
            rt.start()
        o.rng_set(*st['rng'])
        if st['kind'] == 'c':
            o.post_cmd(5000 + st['id'], 3)
            # V18: state-driven answer of the cast dialogs (the old fixed sequence stalled when a dialog showed up in another order, FS1 29 / 35:
            # question -> C -> target mode (UI 3, readable) -> ENTER on the tile -> second question -> C -> animation).  The guest memory reads as
            # zeros while a popup runs, and the key goes to whatever is open, so: unreadable -> C; UI 3 -> cursor + ENTER; mode word >= 2 -> started.
            ttile = place.get(pool[0], (ax, ay)) if st['shape'] == 5 else (ax, ay)
            t_start = time.time()
            last_c = last_e = 0.0
            nc = ne = 0
            started = False
            while time.time() - t_start < 150 and not started:
                time.sleep(0.4)
                try:
                    rd = o.m.u16(MODEW)
                except Exception:
                    rd = 0
                if rd >= 2:
                    started = True
                    break
                if rd and o.ui() == 3:
                    if time.time() - last_e > 3.0 and ne < 4:
                        if a.probe and game == 2:
                            rm = V.range_map(o)
                            for dy in range(-3, 4):
                                L(''.join('%d' % rm.get((dx, dy), (0, 0))[1] for dx in range(-3, 4)))
                        o.cursor(*ttile)
                        o.keys('ENTER')
                        L('# target mode: ENTER on %s' % (ttile,))
                        last_e = time.time()
                        ne += 1
                    elif ne >= 4 and time.time() - last_e > 6.0:
                        L('step %d: ENTER on %s refused in target mode (ui 3): aborting this step' % (n, ttile))
                        o.keys('A')
                        time.sleep(2)
                        break
                    continue
                if not rd:
                    if time.time() - last_c > 3.0:
                        if nc >= 8:
                            L('# NOPOPUP-TARGET: popup never accepted C: giving up with A')
                            o.keys('A')
                            time.sleep(4)
                            break
                        o.keys('C')
                        L('# key C at %.3f' % time.time())
                        last_c = time.time()
                        nc += 1
                    continue
                if nc and rd == 1 and o.ui() == 0 and time.time() - last_c > 8.0:
                    break            # answered but nothing runs (refused / instant): look at the result
            time.sleep(2.0)
        else:
            o.post_cmd(6000 + st['id'] - 1000, 4)
            time.sleep(1.2)
            if not (o.m.u16(MODEW) and o.ui() == 4):
                L('step %d: no item target mode (ui %d, readable %s)' % (n, o.ui(), bool(o.m.u16(MODEW))))
                continue
            if a.probe:
                rm = V.range_map(o) if game == 2 else None
                if rm:
                    for dy in range(-3, 4):
                        L(''.join('%d' % rm.get((dx, dy), (0, 0))[1] for dx in range(-3, 4)))
            o.cursor(*tile)
            o.keys('ENTER')
            t1 = time.time()
            while time.time() - t1 < 30 and o.m.u16(MODEW) and o.ui() == 4:
                time.sleep(0.2)
            if not o.m.u16(MODEW):
                L('(popup open after the item ENTER: A)')
                o.keys('A')
                time.sleep(3.0)
            elif o.ui() == 4:
                # refused (an enemy next to the user is no legal target): nothing happened.  ESC does not leave target mode in FS1, so use the
                # item on the user itself to get back to idle (the step's own result lines are not printed)
                L('step %d: item ENTER refused (ui 4): nothing happens; leaving with the item on the user' % n)
                refused = True
                if not escape_target(o, ax, ay):
                    o.cursor(ax, ay)
                    o.keys('ENTER')
                time.sleep(2.0)
            time.sleep(2.0)
        if rt:
            # a long animation (the summons) outlasts settle's stable window while the mode word is still 3: wait until it is back to 1 and stays
            t1, ok1, ts = time.time(), None, 0
            while time.time() - t1 < 200:
                try:
                    good = o.m.u16(MODEW) == 1 and o.ui() == 0
                except Exception:
                    good = False
                if good:
                    ok1 = ok1 or time.time()
                    if time.time() - ok1 > 8:
                        break
                else:
                    ok1 = None
                if a.shots and time.time() - ts > a.shots:
                    ts = time.time()
                    try:
                        o.d.key('C+F5')
                    except Exception:
                        pass
                time.sleep(0.2)
            L('# animation wait %.1f s (mode word %d)' % (time.time() - t1, o.m.u16(MODEW)))
        done = settle(o, 90, 6.5)
        if refused:
            o.step = 0
            if not done:
                L('step %d: did not return to idle' % n)
                break
            continue
        if not done and st['kind'] == 'c':
            # the greyed "no target" cast popup (only A) never answers C: give up with A and look again
            L('# NOPOPUP-TARGET: the cast popup is still open after 90 s: A')
            o.keys('A')
            time.sleep(4.0)
            done = settle(o, 60, 6.5)
        if pt:
            pt.stop_ev.set()
            with open(a.out + '_pal%d.jsonl' % n, 'w') as pf:
                for r_ in pt.rows:
                    pf.write(json.dumps(dict(t=r_[0], s=r_[1], clk=r_[2], buf=r_[3])) + chr(10))
            L('# palwatch: %d changes' % len(pt.rows))
        if rt:
            rt.stop_ev.set()
            for r_ in rt.rows:
                if r_[1] == 'ERR':
                    L('MEM %d t %.2f %s' % (n, r_[0], r_[2]))
                    continue
                L('MEM %d t %.2f actor %x count %d state %d total %d phase %s' % ((n,) + r_[:5] + (' '.join('%x' % x for x in r_[5:]),)))
            for ln in res_dump(o, game):
                L('MEM %d %s' % (n, ln))
        post = o.snap()
        postb = snapb(o)
        postx = xsnap(o)
        postinv = inv_read(o, game)
        for ln in seq_lines(n, pre, post, o.rng_get()):
            if ln.startswith('SEQ %d rng' % n):
                for k in sorted(postb):
                    if preb.get(k) != postb[k]:
                        L('SEQ %d buff slot %d %d %d %d %d %d' % ((n, k) + postb[k]))
                for k in sorted(postx):
                    if prex.get(k) != postx[k]:
                        L('SEQ %d x slot %d mhp %d mmp %d str %d def %d wis %d mgr %d agr %d moved %d acted %d charged %d persist %d' % ((n, k) + postx[k]))
                for k in range(80):
                    if preinv[k] != postinv[k]:
                        L('SEQ %d inv idx %d item %d>%d count %d>%d' % (n, k, preinv[k][0], postinv[k][0], preinv[k][1], postinv[k][1]))
            L(ln)
        for k in range(50):
            if k in pre and k in post and pre[k][4] != post[k][4]:
                b = o.unit(k)
                mhp, = struct.unpack_from('<h', b, 0x24)
                mmp, = struct.unpack_from('<h', b, 0x28)
                st5 = struct.unpack_from('<5h', b, 0x2e)
                L('SEQ %d stats slot %d mhp %d mmp %d str %d def %d wis %d mgr %d agr %d' % ((n, k, mhp, mmp) + st5))
        o.step = 0
        if not done:
            L('step %d: did not return to idle' % n)
            break
        if a.probe:
            break
    o.close()


if __name__ == '__main__':
    main()
