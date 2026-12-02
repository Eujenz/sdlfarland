"""V18: unit moves across a height step in the ORIGINAL (FS1 battle, served instance loaded from a v15scen / v18equip layout), 30 Hz trace.

  python v18jump.py --inst 120 --layout out/v18/l1_SAVE30.DAT --out out/v18/j1 [--list] [--only 1,2]

Finds adjacent free tile pairs whose heights differ by 3..4 (the exe's jump rule: |height difference * 8| > 0x10, FS1 0x4281c4, the step is then
JUMP1 / JUMP2 / DOWN1 / DOWN2 chained along a parabola, 0x42fed9 / 0x42fc14) and plain pairs (difference 0..2), places a party unit on the start tile
(before selecting it: the move range is computed at the selection), selects it, and moves it with the cursor words + ENTER.  The state trace
(`<out>.jsonl`, per unit: anim name, pattern, screen position, tile) is cut per step by the `step` key; `--list` prints the tile pairs only.

Result: `<out>.log` with a `MOVE n slot from to` line per step and the final tile / ui after the move."""
import argparse
import json
import os
import struct
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v13drive as V      # noqa: E402
from v13drive import settle  # noqa: E402
from v3drive import wait_ui  # noqa: E402
import v15drive as D      # noqa: E402


class SprTrace(threading.Thread):
    """V18: poll the whole sprite table (FS1 0x45ee14: 0x60-byte entries, handle - 1) and log every change of an entry (screen x / y +0x2e, pattern +0x4c,
    global anim +0x4e, flags +0x56 / +0x57) with the wall time: the walking / jumping actor of a move is a separate sprite that the unit rows of the
    state trace do not show."""
    def __init__(self, o):
        super().__init__(daemon=True)
        self.o, self.stop_ev, self.rows, self.t0 = o, threading.Event(), [], time.time()

    def run(self):
        last = {}
        while not self.stop_ev.is_set():
            try:
                sp = self.o.m.u32(0x45ee14)
                if sp:
                    buf = self.o.m.read(sp, 0x60 * 128)
                    t = time.time() - self.t0
                    for i in range(128):
                        e = buf[i * 0x60:(i + 1) * 0x60]
                        flags = e[0x56]
                        key = (struct.unpack_from('<2h', e, 0x2e), struct.unpack_from('<H', e, 0x4c)[0], struct.unpack_from('<H', e, 0x4e)[0], flags, e[0x57])                             if (flags & 1) else None
                        if last.get(i) != key:
                            last[i] = key
                            if key:
                                self.rows.append((t, i, key[0][0], key[0][1], key[1], key[2], key[3], key[4]))
                            else:
                                self.rows.append((t, i, None))
            except Exception:
                pass
            time.sleep(0.004)


def pairs(grid, base, span=14):
    cx = sum(x for x, _ in base.values()) // len(base)
    cy = sum(y for _, y in base.values()) // len(base)
    out = []
    for x in range(cx - span, cx + span):
        for y in range(cy - span, cy + span):
            a = grid.cell(x, y)
            if a is None or not grid.free(x, y):
                continue
            for dx, dy in ((1, 0), (0, 1), (-1, 0), (0, -1)):
                b = grid.cell(x + dx, y + dy)
                if b is None or not grid.free(x + dx, y + dy):
                    continue
                out.append(((x, y), (x + dx, y + dy), b[0] - a[0]))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--game', type=int, default=1)
    ap.add_argument('--inst', type=int, required=True)
    ap.add_argument('--layout', required=True)
    ap.add_argument('--steps', default=None, help='the layout\'s steps json (base tiles of the party)')
    ap.add_argument('--out', required=True)
    ap.add_argument('--list', action='store_true')
    ap.add_argument('--only')
    ap.add_argument('--n', type=int, default=6, help='how many jump pairs to run (spread over directions)')
    a = ap.parse_args()
    game = a.game
    V.MODEW = D.G[game]['modew']
    steps = json.load(open(a.steps or a.layout.replace('_SAVE30.DAT', '_steps.json')))
    base = {int(k): tuple(v) for k, v in steps[0]['base'].items()}
    o = V.Orig(a.inst, game, out=a.out + '.jsonl')
    o.hook_install()
    fails = []

    def wr(va, data):
        for _ in range(8):
            o.m.write(va, data)
            if o.m.read(va, len(data)) == bytes(data):
                return True
            time.sleep(0.05)
        fails.append(va)
        return False

    def uw(slot, off, v, fmt='<h'):
        wr(o.a['units'] + 0x7c * slot + off, struct.pack(fmt, v))
    o.uw = uw
    d = open(a.layout, 'rb').read()
    hdr = struct.unpack_from('<I', d, 0)[0]
    o.exp0, o.base0 = {}, {}
    for k in range(50):
        b = bytearray(d[hdr + 0x7c * k: hdr + 0x7c * (k + 1)])
        if not struct.unpack_from('<H', b, 0)[0]:
            continue
        o.exp0[k] = struct.unpack_from('<h', b, 0x2c)[0]
        o.base0[k] = bytes(b[4:6]) + bytes(b[0x24:0x26]) + bytes(b[0x28:0x2a]) + bytes(b[0x2e:0x38])
    log = open(a.out + '.log', 'a')

    def L(s):
        print(s)
        sys.stdout.flush()
        log.write(s + '\n')
        log.flush()
    if not o.wait_idle(40, 1.5):
        L('battle never became idle')
        o.close()
        return
    grid = D.Grid(o, game)
    pr = pairs(grid, base)
    jumps = [p for p in pr if abs(p[2]) in (3, 4)]
    plain = [p for p in pr if abs(p[2]) <= 2]
    L('# %d adjacent free pairs, %d with a height step of 3..4' % (len(pr), len(jumps)))
    # spread: up and down, the four directions, steps of 3 and 4 (nearest to the party first)
    cx = sum(x for x, _ in base.values()) // len(base)
    cy = sum(y for _, y in base.values()) // len(base)
    jumps.sort(key=lambda p: abs(p[0][0] - cx) + abs(p[0][1] - cy))
    sel, seen = [], set()
    for p in jumps:
        key = (p[1][0] - p[0][0], p[1][1] - p[0][1], p[2] > 0)
        if key in seen:
            continue
        seen.add(key)
        sel.append(p)
    sel = sel[:a.n]
    sel += [p for p in plain if abs(p[2]) == 2][:1] + [p for p in plain if p[2] == 0][:1]
    for i, p in enumerate(sel, 1):
        L('# pair %d: %s -> %s dh %d (heights %s -> %s)' % (i, p[0], p[1], p[2], grid.cell(*p[0]), grid.cell(*p[1])))
    if a.list:
        o.close()
        return
    only = {int(x) for x in a.only.split(',')} if a.only else None
    park = [(0, 0)] * 0
    party = sorted(base)
    for n, (src, dst, dh) in enumerate(sel, 1):
        if only and n not in only:
            continue
        if not settle(o, 60, 2.0):
            L('step %d: not idle, aborting' % n)
            break
        o.step = 0
        o.restore()
        ai = int(os.environ.get('V18_UNIT', party[(n * 3) % len(party)]))
        for k, (x, y) in base.items():
            o.uw(k, 8, x, '<i')
            o.uw(k, 0xc, y, '<i')
        o.uw(ai, 8, src[0], '<i')
        o.uw(ai, 0xc, src[1], '<i')
        time.sleep(0.6)
        ub = o.unit(ai)
        L('# poke check: slot %d at (%d, %d), wanted %s, base %s' % (ai, struct.unpack_from('<i', ub, 8)[0], struct.unpack_from('<i', ub, 0xc)[0], src, base[ai]))
        for _try in range(3):
            o.cursor(*src)
            o.keys('ENTER')
            wait_ui(o, 1, 12.0)
            if o.ui() == 1:
                break
            time.sleep(2.0)
        if o.ui() != 1:
            L('step %d: unit not selected (ui %d), stopping' % (n, o.ui()))
            break
        selp = o.m.u32(0x45cca8)
        L('# selected unit %x (slot %d is %x)' % (selp, ai, o.a['units'] + 0x7c * ai))
        o.step = n
        sprt = SprTrace(o)
        sprt.start()
        t0 = time.time()
        L('MOVE %d slot %d %s -> %s dh %d' % (n, ai, src, dst, dh))
        o.cursor(*dst)
        o.keys('ENTER')
        # the move is only walked when the action is confirmed (the unit is shown on the destination while the facing is chosen, ui 2):
        # wait for ui 2, then ENTER (wait command), and keep tracing until the unit is idle again
        t1, seen = time.time(), []
        while time.time() - t1 < 25:
            u_ = o.ui()
            if not seen or seen[-1][1] != u_:
                seen.append((round(time.time() - t0, 2), u_))
            if u_ == 2 and time.time() - t1 > 1.0:
                time.sleep(1.0)
                o.keys('ENTER')
                L('# ENTER on the facing choice at %.2f s' % (time.time() - t0))
                break
            time.sleep(0.1)
        L('# ui transitions %s' % seen)
        t1 = time.time()
        while time.time() - t1 < 40 and o.ui() != 0:
            time.sleep(0.2)
        time.sleep(1.0)
        ub = o.unit(ai)
        x, y = struct.unpack_from('<i', ub, 8)[0], struct.unpack_from('<i', ub, 0xc)[0]
        L('# tile now (%d, %d), ui %d, moved %d' % (x, y, o.ui(), struct.unpack_from('<h', ub, 0x5c)[0]))
        o.step = 0
        sprt.stop_ev.set()
        names = {}
        at = o.m.u32(0x45ee10)
        arows = {}
        for r_ in range(0, 64):
            arows[r_] = struct.unpack_from('<6H', o.m.read(at + 0xe * r_, 12))
        race = struct.unpack_from('<H', ub, 2)[0]
        for g in sorted({r[5] for r in sprt.rows if len(r) > 3}):
            for r_, (fb, nf, pb, npt, ab, na) in arows.items():
                if na and ab <= g < ab + na:
                    try:
                        names[g] = o.r.apd.name(nf, npt, na, g - ab, race)
                    except Exception as e_:
                        names[g] = 'err %r' % e_
                    break
        with open(a.out + '_spr%d.json' % n, 'w') as sf:
            json.dump(dict(rows=sprt.rows, names=names, unit=ai, race=race, src=src, dst=dst, dh=dh), sf)
        if not settle(o, 60, 3.0):
            L('step %d: did not return to idle (ui %d)' % (n, o.ui()))
            break
    o.close()


if __name__ == '__main__':
    main()
