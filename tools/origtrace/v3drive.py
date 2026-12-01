"""V3-V5: run the step list of v3scen.py (steps.json) in the ORIGINAL (served instance loaded from the injected save).

  python v3drive.py --inst 11 --game 1 --steps out/v3/fs1_steps.json --out out/v3/o_fs1 [--only 1,3] [--rngwait]

Per step (same restore / sets / RNG pokes as the port's FARLAND_TEST_SEQ, src/battle.c seq_update):
  1. wait for the idle player phase, restore every unit (HP/MP full, state 0, buffs 0, moved/acted 0), apply the sets
  2. weapon: cursor words := actor tile, ENTER (move / attack mode), cursor := target tile, RNG words := step triple, ENTER
     spell : the other party units get moved = acted = 1 (so F8 picks the actor), F8, DOWN DOWN RIGHT DOWN*i ENTER (popup keys,
             the guest memory is not readable while a menu is open), cursor := target, RNG := triple, ENTER, 'C' (cast)
     item  : F8, DOWN*3, RIGHT, ENTER, cursor := target, RNG := triple, ENTER
  3. wait for the idle phase again, print the changed unit fields ("SEQ n slot ... " exactly as the port) and the RNG words.
Writes <out>.jsonl (30 Hz state trace with a `step` key), <out>.log (SEQ lines)."""
import argparse
import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from v3lib import Orig  # noqa: E402


def seq_lines(n, pre, post, rng):
    out = []
    for k in range(50):
        a, b = pre.get(k), post.get(k)
        if a == b:
            continue
        a = a or (0,) * 8
        b = b or (0,) * 8
        out.append('SEQ %d slot %d id %d hp %d>%d mp %d>%d exp %d>%d lv %d>%d st %d>%d xy %d,%d>%d,%d' % (
            n, k, b[0] or a[0], a[1], b[1], a[2], b[2], a[3], b[3], a[4], b[4], a[5], b[5], a[6], a[7], b[6], b[7]))
    out.append('SEQ %d rng %d %d %d' % ((n,) + tuple(rng)))
    return out


def wait_ui(o, val, timeout=6.0):
    t = time.time()
    while time.time() - t < timeout:
        try:
            if o.ui() == val:
                return True
        except Exception:
            pass
        time.sleep(0.1)
    return False


def slow(k):
    return ' WAIT250 '.join(k.split())


def sets_apply(o, sets):
    for s in sets:
        sl, rest = s.split(':')
        fld, val = rest.split('=')
        sl, val = int(sl), int(val)
        off = dict(hp=0x26, mp=0x2a, exp=0x2c, lv=0x04, st=0x10, x=0x08, y=0x0c)[fld]
        if fld in ('x', 'y'):
            o.uw(sl, off, val, '<i')
        else:
            o.uw(sl, off, val, '<H' if fld in ('lv', 'st') else '<h')


def adapt_target(o, st, L, n):
    """FS2: the injected target ENTER is accepted only on a tile of the spell's range map ([0x46290c]: 21 x 21 dwords around the
    caster, nonzero = reachable; the popup's own range-map call builds it in the WM_COMMAND handler already).  Pick the reachable
    tile whose Manhattan distance is closest to the step's intended distance, move the dummy target there and return it."""
    import struct
    ax, ay = st['ax'], st['ay']
    want = abs(st['tx'] - ax) + abs(st['ty'] - ay)
    rp = o.m.u32(0x46290c)
    if not rp:
        return st['tx'], st['ty']
    w = struct.unpack('<441I', o.m.read(rp, 0x6e4))
    occ = {(struct.unpack_from('<i', o.unit(k), 8)[0], struct.unpack_from('<i', o.unit(k), 0xc)[0]) for k in range(50)
           if struct.unpack_from('<H', o.unit(k), 0)[0]}
    cand = []
    for i in range(441):
        if not w[i]:
            continue
        dx, dy = i % 21 - 10, i // 21 - 10
        if (dx, dy) == (0, 0) or (ax + dx, ay + dy) in occ:
            continue
        cand.append((abs(abs(dx) + abs(dy) - want), abs(dx) + abs(dy), dy, dx))
    if not cand:
        L('ADAPT %d no reachable tile' % n)
        return st['tx'], st['ty']
    cand.sort()
    dx, dy = cand[0][3], cand[0][2]
    tx, ty = ax + dx, ay + dy
    o.uw(st['tslot'], 8, tx, '<i')
    o.uw(st['tslot'], 0xc, ty, '<i')
    L('ADAPT %d %s target %d,%d (offset %d,%d, intended distance %d, %d reachable tiles)' % (n, st['name'], tx, ty, dx, dy, want, sum(1 for v in w if v)))
    return tx, ty


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--adapt', action='store_true', help='FS2: pick the spell target from the range map and record it')
    ap.add_argument('--inst', type=int, default=11)
    ap.add_argument('--game', type=int, default=1)
    ap.add_argument('--steps', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--only')
    ap.add_argument('--intro', action='store_true', help='press ENTER through the script pages after the load until the battle')
    a = ap.parse_args()
    steps = json.load(open(a.steps))
    only = {int(x) for x in a.only.split(',')} if a.only else None
    o = Orig(a.inst, a.game, out=a.out + '.jsonl')
    o.hook_install()
    log = open(a.out + '.log', 'a')

    def L(s):
        print(s)
        log.write(s + '\n')
        log.flush()
    t0 = time.time()
    # intro: the loaded save runs its event script up to the battle
    for _ in range(40):
        s = o.last.get('s')
        if s and s['mode'] == 'script':
            o.keys('ENTER')
            time.sleep(1.2)
        elif o.idle():
            break
        else:
            time.sleep(0.5)
    if not (o.wait_idle(30, 1.5) or o.ui() == 1):
        L('battle never became idle')
        o.close()
        return
    for n, st in enumerate(steps, 1):
        if only and n not in only:
            continue
        resume = False
        if o.ui() == 1 and o.last.get('s') and o.last['s'].get('sel') == st['actor_id'] and st['kind'] == 'w':
            resume = True                  # a previous run left this actor in its move / attack mode
        elif not o.wait_idle(60, 1.5):
            L('step %d: not idle, aborting' % n)
            break
        o.step = 0
        o.restore()
        sets_apply(o, st['sets'])
        ai = st['actor']
        time.sleep(0.3)
        pre = o.snap()
        o.step = n
        rng = st['rng']
        L('# step %d %s t=%.1f' % (n, st['name'], time.time() - t0))
        if st['kind'] == 'w':
            if not resume:
                o.cursor(st['ax'], st['ay'])
                o.keys('ENTER')
                wait_ui(o, 1)
            if o.ui() != 1:
                L('step %d: move mode did not open (ui %d)' % (n, o.ui()))
                o.keys('ESC')
                continue
            o.cursor(st['tx'], st['ty'])
            o.rng_set(*rng)
            o.keys('ENTER')
        else:
            # spell / item: enter the actor's move mode with the cursor + ENTER (selects the unit), then send the WM_COMMAND the popup
            # would send (5000 + spell, 6000 + item) through the injected key hook (VK_END), see state-trace.md 11
            o.cursor(st['ax'], st['ay'])
            o.keys('ENTER')
            wait_ui(o, 1)
            if o.ui() != 1:
                L('step %d: unit not selected (ui %d)' % (n, o.ui()))
                o.keys('ESC')
                continue
            o.rng_set(*rng)
            o.post_cmd((5000 if st['kind'] == 's' else 6000) + st['id'])
            time.sleep(1.5)
            want = 3 if st['kind'] == 's' else 4
            if o.m.u16(0x47020c if a.game == 2 else 0x45de6c) and o.ui() == want:
                tx, ty = adapt_target(o, st, L, n) if a.adapt and st['kind'] == 's' else (st['tx'], st['ty'])
                o.cursor(tx, ty)
                o.keys('ENTER')
                time.sleep(1.5)
            # else: self-centred spell (range type 3 / 4): the cast question is already open (memory unreadable)
            if st['kind'] == 's':
                o.keys('C')
                time.sleep(1.0)
        time.sleep(2.0)
        done = o.wait_idle(90, 6.5)
        post = o.snap()
        for ln in seq_lines(n, pre, post, o.rng_get()):
            L(ln)
        for k in range(50):
            if k in pre and k in post and pre[k][4] != post[k][4]:
                import struct
                b = o.unit(k)
                mhp, = struct.unpack_from('<h', b, 0x24)
                mmp, = struct.unpack_from('<h', b, 0x28)
                st5 = struct.unpack_from('<5h', b, 0x2e)
                L('SEQ %d stats slot %d mhp %d mmp %d str %d def %d wis %d mgr %d agr %d' % ((n, k, mhp, mmp) + st5))
        o.step = 0
        if not done:
            L('step %d: did not return to idle' % n)
            break
    o.close()


if __name__ == '__main__':
    main()
