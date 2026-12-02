"""V26 item 1: REAL victories in the ORIGINAL (FS1, served instance loaded from a battle-start save), 30 Hz state trace.

  python v26win.py --inst 210 --out out/v26/w32 [--chain 2] [--shots] [--levelup 1] [--giveitem N]

No debug jump.  Each kill is an ordinary weapon attack through the exe's own UI (cursor words + ENTER, like v23odds.py):
  * the target enemy gets HP 1 (poke) and the attacker is put on a free tile next to it (kill 2: the attacker is put ON the chest of kill 1 and
    the new target next to it, so that the pickup that runs after every player action finds the attacker on the object),
  * kill 1 (--levelup): the attacker's EXP word is poked to `level * 100 - 1` (the exe's level-up test is exp >= level * 100, docs/battle.md 9.7),
  * a dodged attack is repeated (moved / acted words cleared).
After the last enemy died the driver only presses ENTER on dialogue pages (0.8 s dwell, same rule as run_orig.py) and leaves the exe's own victory
sequence alone (EXP meter, the 4 s modal wait, `complete` script, next event) until the next battle's first stable player phase; with --chain N
it then wins that battle too (N battles in all).  --shots: Ctrl+F5 frames while the victory flow runs.
Output: <out>.jsonl (state trace, key `step` = battle number * 100 + kill number), <out>.log (KILL lines), <out>.shots.json (frame times)."""
import argparse
import json
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from v3lib import Orig  # noqa: E402
from v3drive import wait_ui  # noqa: E402
import v15drive as D  # noqa: E402

DX = ((0, 1), (1, 0), (-1, 0), (0, -1))


def units(o):
    out = {}
    for k in range(50):
        b = o.unit(k)
        uid, race, lv, fc = struct.unpack_from('<4H', b, 0)
        if not uid:
            continue
        x, y = struct.unpack_from('<2i', b, 8)
        st, md = struct.unpack_from('<H', b, 0x10)[0], struct.unpack_from('<H', b, 0x12)[0]
        mhp, hp, mmp, mp, exp = struct.unpack_from('<5h', b, 0x24)
        li, lg = struct.unpack_from('<2h', b, 0x1c)
        out[k] = dict(id=uid, race=race, lv=lv, x=x, y=y, st=st, md=md, hp=hp, mhp=mhp, exp=exp, li=li, lg=lg)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--levelup', type=int, default=1)
    ap.add_argument('--chain', type=int, default=1, help='battles to win (the next battle starts by itself after the victory story)')
    ap.add_argument('--shots', action='store_true')
    ap.add_argument('--chest', type=int, default=1)
    ap.add_argument('--giveitem', type=int, default=0, help='poke this item id as loot into the enemy of kill 1 when it has none')
    ap.add_argument('--reload', type=int, default=0, help='first reload this save slot with F1 (the instance is already running a battle)')
    ap.add_argument('--maxkills', type=int, default=40)
    a = ap.parse_args()
    o = Orig(a.inst, 1, out=a.out + '.jsonl')
    log = open(a.out + '.log', 'a', encoding='utf-8')
    shots = []
    T0 = time.time()

    def L(s):
        s = '%7.1f %s' % (time.time() - T0, s)
        print(s)
        sys.stdout.flush()
        log.write(s + '\n')
        log.flush()

    def shot(tag):
        o.d.keys('C+F5')
        shots.append((round(time.time() - T0, 1), tag))
        json.dump(shots, open(a.out + '.shots.json', 'w'))

    def st():
        return o.last.get('s')

    adv = dict(pc=None, since=0, last=0)

    def pages():
        """press ENTER on a dialogue page after the dwell; True while a script runs"""
        s = st()
        if not s or s['mode_raw'] != 4:
            adv['pc'] = None
            return False
        if s['pc'] != adv['pc']:
            adv['pc'], adv['since'] = s['pc'], time.time()
        elif time.time() - adv['since'] >= (0.8 if 'say' in s else 3.0) and time.time() - adv['last'] > 1.3:
            adv['last'] = time.time()
            o.keys('ENTER')
        return True

    def mem_idle():
        try:
            return o.m.u16(0x45de6c) == 1 and o.ui() == 0 and (st() or {}).get('phase') == 'player'
        except Exception:
            return False

    def wait_idle2(timeout, stable=2.0, flow_shots=False):
        """advance pages; True-ish 'idle' when the battle UI is idle for `stable` s (direct guest reads: the sampler only keeps changed samples);
        a state that stays unreadable / busy for 12 s gets an ENTER (the 4 s modal wait of the EXP display ends on a key)"""
        t0, t_ok, last_shot, t_bad = time.time(), None, 0, time.time()
        while time.time() - t0 < timeout:
            s = st()
            sc = pages()
            if a.shots and flow_shots and time.time() - last_shot > 1.2:
                last_shot = time.time()
                shot('flow ev%s mode%s pc%s' % (s and s.get('ev'), s and s.get('mode_raw'), s and s.get('pc')))
            if not sc and mem_idle():
                t_ok = t_ok or time.time()
                t_bad = time.time()
                if time.time() - t_ok >= stable:
                    return 'idle'
            else:
                t_ok = None
                if not sc and a.shots and time.time() - t_bad > 0.8 and time.time() - getattr(wait_idle2, 'stk', 0) > 1.4:
                    wait_idle2.stk = time.time()
                    shot('busy %.1f s mem mode %s ui %s' % (time.time() - t_bad, o.m.u16(0x45de6c), o.ui()))
                if not sc and time.time() - t_bad > 12:
                    t_bad = time.time()
                    L('  busy for 12 s (mem mode %s ui %s): ENTER' % (o.m.u16(0x45de6c), o.ui()))
                    o.keys('ENTER')
                if sc:
                    t_bad = time.time()
            time.sleep(0.1)
        return 'timeout'

    if a.reload:
        o.keys('F1 WAIT1500 HOME ' + 'DOWN ' * a.reload + 'A+D')
        time.sleep(6)
        o.m.locate(__import__('inst').EXE[1])
    for battle in range(1, a.chain + 1):
        L('=== battle %d: waiting for the first stable player phase' % battle)
        if wait_idle2(300, 2.0) != 'idle':
            L('battle never became idle')
            break
        s = st()
        L('BATTLE ev %s turn %s bgm %s gold %s' % (s['ev'], s['turn'], s.get('bgm'), s.get('gold')))
        grid = D.Grid(o, 1)
        chest = None
        n = 0
        script_started = False
        while n < a.maxkills:
            U = units(o)
            enemies = [k for k, u in U.items() if k >= 10 and u['hp'] > 0 and u['md'] not in (1, 7)]
            if not enemies:
                break
            party = [k for k, u in U.items() if k < 10 and u['hp'] > 0 and u['st'] not in (1, 3, 4, 5, 8, 9)]
            n += 1
            o.step = battle * 100 + n
            lootm = [k for k in enemies if U[k]['li'] > 0] or [k for k in enemies if U[k]['lg'] > 0]
            tk = (lootm or enemies)[0] if n == 1 else enemies[0]
            if n == 1 and a.giveitem and U[tk]['li'] <= 0:
                o.uw(tk, 0x1c, a.giveitem)
                L('poke loot item %d into enemy slot %d' % (a.giveitem, tk))
            ak = party[(n - 1) % len(party)]
            occ = {(u['x'], u['y']) for u in U.values()}
            onchest = bool(a.chest and n == 2 and chest is not None)
            tx = ty = ax = ay = None
            if onchest:
                ax, ay = chest
                for dx, dy in DX:
                    if grid.free(ax + dx, ay + dy) and (ax + dx, ay + dy) not in occ:
                        tx, ty = ax + dx, ay + dy
                        break
                if tx is None:
                    onchest = False
            if not onchest:
                tx, ty = U[tk]['x'], U[tk]['y']
                for dx, dy in DX:
                    if grid.free(tx + dx, ty + dy) and (tx + dx, ty + dy) not in occ:
                        ax, ay = tx + dx, ty + dy
                        break
                if ax is None:
                    L('no free neighbour of enemy %d at (%d,%d): skip' % (tk, tx, ty))
                    o.uw(tk, 0x26, 0)
                    continue
            for _try in range(6):
                U = units(o)
                if tk not in U or U[tk]['hp'] <= 0 or U[tk]['md'] == 7:
                    break
                o.uw(tk, 0x26, 1)
                if (U[tk]['x'], U[tk]['y']) != (tx, ty):
                    o.uw(tk, 8, tx, '<i')
                    o.uw(tk, 0xc, ty, '<i')
                o.uw(ak, 8, ax, '<i')
                o.uw(ak, 0xc, ay, '<i')
                o.m.write(o.a['units'] + 0x7c * ak + 0x5c, bytes(8))
                if a.levelup and n == 1 and _try == 0:
                    o.uw(ak, 0x2c, U[ak]['lv'] * 100 - 1)
                time.sleep(0.8)
                u0 = units(o)
                L('KILL %d try %d: attacker slot %d id %d lv %d exp %d at (%d,%d) -> enemy slot %d id %d hp %d loot item %d gold %d at (%d,%d)  gold %s' % (
                    n, _try, ak, u0[ak]['id'], u0[ak]['lv'], u0[ak]['exp'], ax, ay, tk, u0[tk]['id'], u0[tk]['hp'], u0[tk]['li'], u0[tk]['lg'], tx, ty,
                    (st() or {}).get('gold')))
                o.cursor(ax, ay)
                o.keys('ENTER')
                wait_ui(o, 1, 8.0)
                if o.ui() != 1:
                    L('  unit not selected (ui %d)' % o.ui())
                    o.keys('ESC')
                    time.sleep(1.0)
                    continue
                o.cursor(tx, ty)
                o.keys('ENTER')
                t1 = time.time()
                seen = []
                while time.time() - t1 < 90:
                    time.sleep(0.25)
                    s = st()
                    if s and s['mode_raw'] == 4:
                        script_started = True
                        break
                    try:
                        ui = o.ui()
                        md = o.m.u16(0x45de6c)
                    except Exception:
                        continue
                    key = (md, ui)
                    if not seen or seen[-1][1] != key:
                        seen.append((round(time.time() - t1, 2), key))
                    if ui == 0 and md and time.time() - t1 > 3:
                        break
                L('  action (t, (mode, ui)) transitions %s' % seen)
                if script_started:
                    break
                time.sleep(1.5)
                U = units(o)
                T = U.get(tk, dict(hp=-1, st=-1, md=-1, id=0))
                L('  after: enemy slot %d %s hp %d state %d md %d id %d; attacker lv %d exp %d hp %d; unit table %d units' % (
                    tk, 'GONE' if tk not in U else 'there', T['hp'], T['st'], T['md'], T['id'], U[ak]['lv'], U[ak]['exp'], U[ak]['hp'], len(U)))
                if T['md'] == 7:
                    chest = (U[tk]['x'], U[tk]['y'])
                    L('  enemy became object race %d at %s' % (U[tk]['race'], chest))
                if T['hp'] <= 0 or T['md'] == 7:
                    break
            if script_started or (st() or {}).get('mode_raw') == 4:
                break
            if wait_idle2(60, 2.0) != 'idle':
                L('after kill %d: not idle (%s)' % (n, (st() or {}).get('mode')))
                break
        L('=== battle %d: last kill done; letting the victory flow run' % battle)
        o.step = battle * 100 + 99
        if a.shots:
            shot('last kill')
        if battle < a.chain:
            r = wait_idle2(400, 2.0, flow_shots=True)
            L('next battle: %s' % r)
        else:
            end = time.time() + 120
            last_shot = 0
            while time.time() < end:
                pages()
                s = st()
                if a.shots and time.time() - last_shot > 1.2:
                    last_shot = time.time()
                    shot('flow ev%s mode%s' % (s and s.get('ev'), s and s.get('mode_raw')))
                if mem_idle() and time.time() > end - 100:
                    break
                time.sleep(0.1)
            s = st()
            L('flow end: mode %s ev %s' % (s and s.get('mode'), s and s.get('ev')))
    o.close()


if __name__ == '__main__':
    main()
