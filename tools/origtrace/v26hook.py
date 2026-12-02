"""V26 item 2: the battle hooks of the FS1 event 50 boss (unit id 12: `battle12` -> `battle12a` once, `beat12` = SYS 6) driven for real in the ORIGINAL.

  python v26hook.py --inst 213 --out out/v26/h50 [--scenario player|enemy] [--shots]

Served instance loaded from the battle-start save of event 50 (FARLAND_SAVE_MIRROR=hi slot 25).  Player scenario, every attack is an ordinary weapon
attack through the exe's UI (cursor words + ENTER, like v26win.py), the target / attacker are put next to each other by tile pokes:
  1. control: attack on a generic (id 10) enemy at HP 1: no hook, no script;
  2. first attack on the boss at full HP: the exe runs label `battle12` before the attack (VAR_CMP a 1 / IF_LT_GOTO -> `battle12a`, 9 dialogue pages),
     then the attack goes on;
  3. second attack on the boss: `battle12` runs again but ends at once (a is 1);
  4. boss HP 1 and a third attack: `beat12` (SYS 6), then `complete`.
Enemy scenario: no attack from our side; a party unit is put next to the boss, F10 (turn end) and the boss's own attack decides.
Logs the mode word / script variable `a` / dialogue pages with wall times: <out>.log, trace <out>.jsonl (key `step`)."""
import argparse
import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from v3lib import Orig  # noqa: E402
from v3drive import wait_ui  # noqa: E402
import v15drive as D  # noqa: E402
from v26win import units, DX  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--scenario', default='player')
    ap.add_argument('--shots', action='store_true')
    a = ap.parse_args()
    o = Orig(a.inst, 1, out=a.out + '.jsonl')
    log = open(a.out + '.log', 'a', encoding='utf-8')
    T0 = time.time()

    def L(s):
        s = '%7.1f %s' % (time.time() - T0, s)
        print(s)
        sys.stdout.flush()
        log.write(s + '\n')
        log.flush()

    def st():
        return o.last.get('s')

    def memst():
        try:
            return (o.m.u16(0x45de6c), o.ui())
        except Exception:
            return None

    def var_a():
        s = st()
        return s['vars'][0] if s and s.get('vars') else None

    adv = dict(pc=None, since=0, last=0)
    pages_seen = []

    def pages():
        s = st()
        if not s or s['mode_raw'] != 4:
            adv['pc'] = None
            return False
        if 'say' in s and (not pages_seen or pages_seen[-1] != (s['pc'], s['say'])):
            pages_seen.append((s['pc'], s['say']))
            L('  PAGE pc %s face %s box %s (a=%s)' % (s['pc'], s.get('face'), s.get('box'), s['vars'][0]))
        if s['pc'] != adv['pc']:
            adv['pc'], adv['since'] = s['pc'], time.time()
        elif time.time() - adv['since'] >= (0.8 if 'say' in s else 3.0) and time.time() - adv['last'] > 1.3:
            adv['last'] = time.time()
            o.keys('ENTER')
        return True

    def wait_idle(timeout, stable=2.0):
        t0, t_ok = time.time(), None
        while time.time() - t0 < timeout:
            sc = pages()
            if not sc and memst() == (1, 0) and (st() or {}).get('phase') == 'player':
                t_ok = t_ok or time.time()
                if time.time() - t_ok >= stable:
                    return True
            else:
                t_ok = None
            time.sleep(0.1)
        return False

    L('waiting for the first stable player phase')
    if not wait_idle(300):
        L('never idle')
        return
    s = st()
    L('BATTLE ev %s turn %s bgm %s var a = %s' % (s['ev'], s['turn'], s.get('bgm'), s['vars'][0]))
    grid = D.Grid(o, 1)
    U = units(o)
    boss = next(k for k, u in U.items() if u['id'] == 12)
    L('boss slot %d at (%d,%d) hp %d/%d lv %d md %d' % (boss, U[boss]['x'], U[boss]['y'], U[boss]['hp'], U[boss]['mhp'], U[boss]['lv'], U[boss]['md']))

    def free_nb(x, y, occ):
        for dx, dy in DX:
            if grid.free(x + dx, y + dy) and (x + dx, y + dy) not in occ:
                return x + dx, y + dy
        return None

    def do_attack(step, ak, tk, label):
        """put attacker ak next to target tk, optional HP pokes done by the caller; ENTER / ENTER; follow modes and pages until idle again"""
        o.step = step
        U = units(o)
        occ = {(u['x'], u['y']) for u in U.values()}
        tx, ty = U[tk]['x'], U[tk]['y']
        nb = free_nb(tx, ty, occ)
        if nb is None:
            L('%s: no free neighbour' % label)
            return False
        ax, ay = nb
        o.uw(ak, 8, ax, '<i')
        o.uw(ak, 0xc, ay, '<i')
        o.m.write(o.a['units'] + 0x7c * ak + 0x5c, bytes(8))
        time.sleep(0.8)
        L('%s: attacker slot %d id %d at (%d,%d) -> target slot %d id %d hp %d at (%d,%d); a=%s' % (
            label, ak, U[ak]['id'], ax, ay, tk, U[tk]['id'], U[tk]['hp'], tx, ty, var_a()))
        o.cursor(ax, ay)
        o.keys('ENTER')
        wait_ui(o, 1, 8.0)
        if o.ui() != 1:
            L('  not selected (ui %d)' % o.ui())
            o.keys('ESC')
            return False
        o.cursor(tx, ty)
        o.keys('ENTER')
        t1, last, seen = time.time(), None, []
        while time.time() - t1 < 150:
            sc = pages()
            m = memst()
            key = (m, bool(sc))
            if key != last:
                seen.append((round(time.time() - t1, 2), m))
                last = key
            if not sc and m == (1, 0) and time.time() - t1 > 4:
                break
            time.sleep(0.1)
        L('  (t, (mode, ui)) transitions %s' % seen)
        return True

    party = [k for k, u in U.items() if k < 10 and u['hp'] > 0]
    if a.scenario == 'player':
        # 1. control: a generic enemy
        gen = next(k for k, u in U.items() if k >= 10 and u['id'] == 10 and u['hp'] > 0 and u['md'] not in (1, 7))
        o.uw(gen, 0x26, 1)
        npages = len(pages_seen)
        do_attack(1, party[0], gen, 'CONTROL attack on generic enemy slot %d' % gen)
        L('  control: pages shown %d, a=%s' % (len(pages_seen) - npages, var_a()))
        wait_idle(60)
        # 2. first attack on the boss
        npages = len(pages_seen)
        do_attack(2, party[1], boss, 'BOSS attack 1')
        L('  boss attack 1: pages shown %d, a=%s, boss hp %d' % (len(pages_seen) - npages, var_a(), units(o).get(boss, {}).get('hp', -1)))
        wait_idle(60)
        # 3. second attack
        npages = len(pages_seen)
        do_attack(3, party[2], boss, 'BOSS attack 2')
        L('  boss attack 2: pages shown %d, a=%s, boss hp %d' % (len(pages_seen) - npages, var_a(), units(o).get(boss, {}).get('hp', -1)))
        wait_idle(60)
        # 4. kill
        for t in range(6):
            o.uw(boss, 0x26, 1)
            npages = len(pages_seen)
            do_attack(4, party[3 + t % 4], boss, 'BOSS attack 3 (boss hp 1) try %d' % t)
            s = st()
            if (s or {}).get('mode_raw') == 4 or memst() not in ((1, 0),):
                break
            if units(o).get(boss, {}).get('hp', 1) <= 0:
                break
        o.step = 99
        end = time.time() + 200
        while time.time() < end:
            pages()
            s = st()
            if s and s.get('mode') in ('scene',) and time.time() > end - 150:
                break
            time.sleep(0.1)
        s = st()
        L('end: mode %s ev %s pages total %d' % (s and s.get('mode'), s and s.get('ev'), len(pages_seen)))
    else:
        for k in party[:3]:
            pass
        U = units(o)
        occ = {(u['x'], u['y']) for u in U.values()}
        bx, by = U[boss]['x'], U[boss]['y']
        nb = free_nb(bx, by, occ)
        o.uw(party[0], 8, nb[0], '<i')
        o.uw(party[0], 0xc, nb[1], '<i')
        time.sleep(0.8)
        o.step = 1
        L('enemy scenario: party unit %d put at %s next to the boss; F10' % (party[0], nb))
        o.keys('F10')
        t1 = time.time()
        last = None
        while time.time() - t1 < 150:
            sc = pages()
            m = memst()
            if (m, sc) != last:
                L('  mode/ui %s script %s a=%s' % (m, sc, var_a()))
                last = (m, sc)
            if time.time() - t1 > 30 and not sc and m == (1, 0):
                break
            time.sleep(0.2)
        L('end: pages total %d a=%s' % (len(pages_seen), var_a()))
    o.close()


if __name__ == '__main__':
    main()
