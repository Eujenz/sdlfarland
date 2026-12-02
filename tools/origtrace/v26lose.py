"""V26 item 3: the FS1 defeat path in the ORIGINAL (served instance loaded from a battle-start save, `GAMEOVER` label of EVENT99).

  python v26lose.py --inst 210 --out out/v26/l210 [--shots]

Phase A: only the leader (slot 0, unit id 1) is put next to an enemy at HP 1, the rest of the party stays far away and healthy; F10 (turn end, confirm with
Enter): the enemy phase kills it.  Expectation from docs/battle.md 4.2: the defeat test counts the party units that are not dead, so the battle goes on.
Phase B: every other party unit but slot 1 is dead (HP 0, state 1 by poke), slot 1 is put next to an enemy at HP 1; F10: when the last party unit falls
the exe runs `GAMEOVER` of EVENT99.  The driver presses Enter on the click wait (picture `gameover`) and follows the state trace (BGM, script pc, mode) and,
with --shots, Ctrl+F5 frames every 1.5 s, until the title / load dialog.  Output: <out>.log, <out>.jsonl (step 1 = phase A, 2 = phase B, 3 = after)."""
import argparse
import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from v3lib import Orig  # noqa: E402
import v15drive as D  # noqa: E402
from v26win import units, DX  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--shots', action='store_true')
    ap.add_argument('--skipA', action='store_true')
    a = ap.parse_args()
    o = Orig(a.inst, 1, out=a.out + '.jsonl')
    log = open(a.out + '.log', 'a', encoding='utf-8')
    T0 = time.time()
    shots = []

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

    def shot(tag):
        o.d.keys('C+F5')
        shots.append((round(time.time() - T0, 1), tag))
        json.dump(shots, open(a.out + '.shots.json', 'w'))

    def idle():
        return memst() == (1, 0) and (st() or {}).get('phase') == 'player'

    def wait_idle(timeout, stable=2.0):
        t0, t_ok = time.time(), None
        while time.time() - t0 < timeout:
            if idle():
                t_ok = t_ok or time.time()
                if time.time() - t_ok >= stable:
                    return True
            else:
                t_ok = None
            time.sleep(0.1)
        return False

    if not wait_idle(300):
        L('never idle')
        return
    L('BATTLE ev %s turn %s bgm %s' % (st()['ev'], st()['turn'], st().get('bgm')))
    grid = D.Grid(o, 1)

    def put_next_to_enemy(slot, hp=1):
        U = units(o)
        occ = {(u['x'], u['y']) for u in U.values()}
        en = [k for k, u in U.items() if k >= 10 and u['hp'] > 0 and u['md'] not in (1, 7)]
        for tk in en:
            for dx, dy in DX:
                x, y = U[tk]['x'] + dx, U[tk]['y'] + dy
                if grid.free(x, y) and (x, y) not in occ:
                    o.uw(slot, 8, x, '<i')
                    o.uw(slot, 0xc, y, '<i')
                    o.uw(slot, 0x26, hp)
                    L('unit slot %d (id %d) put at (%d,%d) next to enemy slot %d at (%d,%d), HP %d' % (slot, U[slot]['id'], x, y, tk, U[tk]['x'], U[tk]['y'], hp))
                    return True
        return False

    def end_turn():
        o.keys('F10')
        time.sleep(0.9)
        o.keys('ENTER')

    over = False
    if not a.skipA:
        o.step = 1
        put_next_to_enemy(0)
        time.sleep(0.8)
        for turn in range(4):
            end_turn()
            t1 = time.time()
            while time.time() - t1 < 90:
                time.sleep(0.2)
                if (st() or {}).get('mode_raw') == 4:
                    over = True
                    break
                if idle() and time.time() - t1 > 8:
                    break
            U = units(o)
            L('phase A turn %d done: leader slot0 hp %d state %d; script started %s; party alive %d' % (
                turn, U[0]['hp'], U[0]['st'], over, sum(1 for k, u in U.items() if k < 10 and u['hp'] > 0 and u['st'] != 1)))
            if over or U[0]['hp'] <= 0:
                break
        if over:
            L('phase A: GAMEOVER already after the leader died alone')
        else:
            L('phase A: the battle went on after the leader fell (mode/ui %s, ev %s)' % (memst(), (st() or {}).get('ev')))
    if not over:
        wait_idle(60)
        o.step = 2
        U = units(o)
        for k in range(2, 9):
            if k in U and U[k]['id']:
                o.uw(k, 0x26, 0)
                o.uw(k, 0x10, 1, '<H')
        o.uw(1, 0x26, 1)
        o.uw(1, 0x10, 0, '<H')
        put_next_to_enemy(1)
        time.sleep(0.8)
        for turn in range(5):
            end_turn()
            t1 = time.time()
            while time.time() - t1 < 90:
                time.sleep(0.2)
                if (st() or {}).get('mode_raw') == 4:
                    over = True
                    break
                if idle() and time.time() - t1 > 8:
                    break
            U = units(o)
            L('phase B turn %d: slot1 hp %d; script started %s' % (turn, U[1]['hp'], over))
            if over:
                break
    # follow the defeat flow
    o.step = 3
    t_over = time.time()
    adv_pc, adv_t = None, 0
    last_key = None
    last_shot = 0
    while time.time() - t_over < 90:
        s = st()
        key = (s and s.get('mode'), s and s.get('ev'), s and s.get('bgm'), s and s.get('pc'))
        if key != last_key:
            L('  state %s' % (key,))
            last_key = key
        if a.shots and time.time() - last_shot > 1.5:
            last_shot = time.time()
            shot('over %s' % (key,))
        if s and s.get('mode_raw') == 4:
            if s.get('pc') != adv_pc:
                adv_pc, adv_t = s.get('pc'), time.time()
            elif time.time() - adv_t > 5:
                adv_t = time.time()
                L('  ENTER at pc %s' % adv_pc)
                o.keys('ENTER')
        time.sleep(0.2)
    L('end (mode word %s)' % (memst(),))
    o.close()


if __name__ == '__main__':
    main()
