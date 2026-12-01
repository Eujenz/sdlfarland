"""V2 "win" run on a served instance: trace everything (Sampler thread) while a keyboard hunter plays the party.

Per player phase the hunter tries every live enemy-side unit (nearest first): "cursor on my unit + ENTER" (move/attack mode), then
"cursor on the enemy + ENTER" (walk + attack).  Because the original ignores the arrow keys after the first command (its last-tile
word 0x46f200/4 is cleared and only the mouse or F8 sets it) the cursor words are WRITTEN (= the mouse pointer position); the keys
themselves (ENTER, F10, Alt+Y) are real key presses.  If nothing could be attacked the turn is ended (F10, Alt+Y).

--poke-enemy-hp N : once at the start set HP of every enemy-side unit (slots 10..49, id != 0, state 0, mode not 1/7) to min(hp, N)
                    (lowers enemy HP only; documented in the report)
python v2hunt.py --inst 9 --out o.jsonl --secs 600 [--poke-enemy-hp 1] [--actor 2]"""
import argparse
import json
import math
import os
import struct
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hd                       # noqa: E402
import inst as instmod          # noqa: E402
from guestmem import GuestMem   # noqa: E402
from origstate import Reader, A2  # noqa: E402
from sampler import Sampler     # noqa: E402

CUR = 0x46f200
UI = 0x46f1d8
UNITS = 0x477360


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, default=9)
    ap.add_argument('--out', required=True)
    ap.add_argument('--secs', type=float, default=600)
    ap.add_argument('--poke-enemy-hp', type=int)
    ap.add_argument('--poke-list', help='slot:hp,slot:hp ... enemy-side slots whose HP is set once at the start (only lowers)')
    ap.add_argument('--dead-state', action='store_true', help='with hp 0 also set the state word to 1 (dead) so the AI skips the unit')
    ap.add_argument('--kill-all-but', type=int, help='every idle player phase: all enemy-side units except this id (and state 9 ones) get hp 0 / state 1, this unit hp 1 (only lowers)')
    ap.add_argument('--actor', type=int, default=2, help='unit id of the party member the hunter plays')
    a = ap.parse_args()
    info = json.load(open(os.path.join(instmod.OUT, 'inst%d' % a.inst, 'inst.json')))
    d = hd.Desktop('x')
    d.name = info['desktop']
    d.attach(info['pid'])
    m = GuestMem(info['pid'], writable=True)
    m.locate(instmod.EXE[2])
    r = Reader(m, 2)
    s = Sampler(r, a.out, relocate=lambda: m.locate(instmod.EXE[2]))
    stop = threading.Event()
    last = {}

    def sampling():
        nxt = time.time()
        while not stop.is_set():
            smp, ch = s.step()
            if smp is not None:
                last['s'] = smp
            nxt += 1 / 30.0
            dl = nxt - time.time()
            if dl > 0:
                time.sleep(dl)
            else:
                nxt = time.time()
    th = threading.Thread(target=sampling, daemon=True)
    th.start()
    log = []
    t0 = time.time()

    def L(msg):
        line = '%.1f %s' % (time.time() - t0, msg)
        log.append(line)
        print(line, file=sys.stderr)
        sys.stderr.flush()

    def unit(slot):
        b = m.read(UNITS + 0x7c * slot, 0x7c)
        uid, race, lv, f = struct.unpack_from('<4H', b, 0)
        x, y = struct.unpack_from('<2i', b, 8)
        st, md = struct.unpack_from('<2H', b, 0x10)
        mhp, hp = struct.unpack_from('<2h', b, 0x24)
        moved, acted = struct.unpack_from('<2i', b, 0x5c)
        return dict(slot=slot, id=uid, x=x, y=y, st=st, md=md, hp=hp, moved=moved, acted=acted)

    def enemies():
        out = []
        for k in range(10, 50):
            u = unit(k)
            if u['id'] and u['hp'] > 0 and u['md'] not in (1, 7) and u['st'] != 9:
                out.append(u)
        return out

    def me():
        for _ in range(8):                       # a torn / zero read happens while the engine rebuilds the table
            for k in range(10):
                u = unit(k)
                if u['id'] == a.actor:
                    return u
            time.sleep(0.4)
        return None

    def poke_cursor(x, y):
        m.write(CUR, struct.pack('<ii', x, y))

    def player_idle():
        smp = last.get('s')
        return smp is not None and smp['mode'] == 'battle' and smp.get('phase') == 'player' and smp['ui'] == 0

    poked = False
    t_idle = None
    ended_turn = None
    while time.time() - t0 < a.secs:
        smp = last.get('s')
        if smp is None:
            time.sleep(0.2)
            continue
        if smp.get('mode_raw') == 7 and smp.get('units'):        # battle intro / turn banner state: nudge it with Enter
            if time.time() - last.get('m7', 0) > 5:
                last['m7'] = time.time()
                d.keys('ENTER')
            time.sleep(0.3)
            continue
        if smp['mode'] == 'script' and 'say' in smp:
            time.sleep(0.8)
            d.keys('ENTER')
            time.sleep(0.6)
            continue
        if smp['mode'] == 'script':
            time.sleep(0.5)
            continue
        if not player_idle():
            t_idle = None
            time.sleep(0.2)
            continue
        if t_idle is None:
            t_idle = time.time()
        if time.time() - t_idle < 2.5:
            time.sleep(0.2)
            continue
        if a.poke_list and not poked and unit(1)['id']:
            poked = True
            for it in a.poke_list.split(','):
                sl, hp = map(int, it.split(':'))
                u = unit(sl)
                if u['id'] and sl >= 10 and hp < u['hp']:
                    m.write(UNITS + 0x7c * sl + 0x26, struct.pack('<h', hp))
                    L('poke enemy hp slot %d id %d: %d -> %d' % (sl, u['id'], u['hp'], hp))
                    if hp == 0 and a.dead_state:
                        m.write(UNITS + 0x7c * sl + 0x10, struct.pack('<H', 1))
                        L('poke enemy state slot %d := 1 (dead)' % sl)
        if a.poke_enemy_hp is not None and not poked and unit(1)['id']:
            poked = True
            for u in enemies():
                if u['hp'] > a.poke_enemy_hp:
                    m.write(UNITS + 0x7c * u['slot'] + 0x26, struct.pack('<h', a.poke_enemy_hp))
                    L('poke enemy hp slot %d id %d: %d -> %d' % (u['slot'], u['id'], u['hp'], a.poke_enemy_hp))
        if a.kill_all_but is not None and unit(1)['id']:
            for k in range(10, 50):
                u = unit(k)
                if not u['id'] or u['st'] in (1, 9) or u['hp'] <= 0 or u['md'] in (1, 7):
                    continue
                if u['id'] == a.kill_all_but:
                    if u['hp'] > 1:
                        m.write(UNITS + 0x7c * k + 0x26, struct.pack('<h', 1))
                        L('poke boss hp slot %d id %d: %d -> 1' % (k, u['id'], u['hp']))
                else:
                    m.write(UNITS + 0x7c * k + 0x26, struct.pack('<h', 0))
                    m.write(UNITS + 0x7c * k + 0x10, struct.pack('<H', 1))
                    L('poke kill slot %d id %d hp %d -> 0 state 1' % (k, u['id'], u['hp']))
        e = me()
        if e is None or e['st'] in (1, 3, 4, 5, 8, 9):
            L('actor gone')
            time.sleep(1)
            continue
        tgts = sorted(enemies(), key=lambda u: abs(u['x'] - e['x']) + abs(u['y'] - e['y']))
        occupied = {(u['x'], u['y']) for k in range(50) for u in [unit(k)] if u['id'] and u['hp'] > 0 and u['id'] != a.actor}
        did = False

        def resolve(timeout=20):
            for _ in range(timeout * 2):
                time.sleep(0.5)
                if player_idle() or (last.get('s') and last['s']['mode'] == 'script'):
                    return

        def open_move():
            cur = me()
            poke_cursor(cur['x'], cur['y'])
            d.keys('ENTER')
            time.sleep(1.0)
            return m.u16(UI) == 1

        if not e['acted']:
            for t in tgts:
                cands = [(t['x'] + dx, t['y'] + dy) for dx, dy in ((0, 1), (0, -1), (1, 0), (-1, 0))]
                cands = [c for c in cands if c not in occupied]
                cands.sort(key=lambda c: abs(c[0] - e['x']) + abs(c[1] - e['y']))
                for c in cands:
                    dist = abs(c[0] - e['x']) + abs(c[1] - e['y'])
                    if dist > 3:
                        continue
                    if not open_move():
                        L('move mode did not open (ui %d)' % m.u16(UI))
                        d.keys('ESC')
                        time.sleep(0.8)
                        break
                    if dist:
                        poke_cursor(*c)
                        d.keys('ENTER')
                        time.sleep(1.2)
                        cur = me()
                        if (cur['x'], cur['y']) != c:
                            L('dest %s refused' % (c,))
                            d.keys('ESC')
                            time.sleep(0.8)
                            continue
                    poke_cursor(t['x'], t['y'])
                    d.keys('ENTER')
                    time.sleep(1.5)
                    L('attack try on id %d at (%d,%d) hp %d from %s -> ui %d' % (t['id'], t['x'], t['y'], t['hp'], c, m.u16(UI)))
                    resolve()
                    e2 = me()
                    if e2 and e2['acted']:
                        did = True
                        L('acted: %s' % (e2,))
                        break
                    d.keys('ESC')
                    time.sleep(0.8)
                if did:
                    break
        if not did and not e['moved'] and tgts and last.get('s') and player_idle():
            # approach the nearest target: best tile within 3 steps, then commit with ENTER on the own tile (facing) + ENTER
            t = tgts[0]
            best = None
            for dx in range(-3, 4):
                for dy in range(-3, 4):
                    if abs(dx) + abs(dy) > 3 or (dx == 0 and dy == 0):
                        continue
                    c = (e['x'] + dx, e['y'] + dy)
                    if c in occupied:
                        continue
                    dd = abs(c[0] - t['x']) + abs(c[1] - t['y'])
                    if best is None or dd < best[0]:
                        best = (dd, c)
            for dd, c in sorted([(abs(e['x'] + dx - t['x']) + abs(e['y'] + dy - t['y']), (e['x'] + dx, e['y'] + dy))
                                 for dx in range(-3, 4) for dy in range(-3, 4)
                                 if 0 < abs(dx) + abs(dy) <= 3 and (e['x'] + dx, e['y'] + dy) not in occupied])[:6]:
                if not open_move():
                    d.keys('ESC')
                    time.sleep(0.8)
                    break
                poke_cursor(*c)
                d.keys('ENTER')
                time.sleep(1.2)
                cur = me()
                if (cur['x'], cur['y']) != c:
                    d.keys('ESC')
                    time.sleep(0.8)
                    continue
                poke_cursor(*c)
                d.keys('ENTER')                    # own tile: facing choice
                time.sleep(1.0)
                d.keys('ENTER')                    # commit
                time.sleep(1.5)
                resolve()
                cur = me()
                L('approach to %s -> pos (%d,%d) moved %d' % (c, cur['x'], cur['y'], cur['moved']))
                if cur['moved']:
                    break
        if last.get('s') and last['s']['mode'] == 'script':
            continue
        if not player_idle():
            continue
        if ended_turn == smp['turn'] and time.time() - t_idle < 6:
            continue
        ended_turn = smp['turn']
        L('end turn %d (acted=%s)' % (smp['turn'], did))
        d.keys('F10')
        time.sleep(0.9)
        d.keys('A+Y')
        time.sleep(1.5)
    stop.set()
    th.join(2)
    s.close()
    print('samples %d written %d errors %d' % (s.n, s.written, s.errors), file=sys.stderr)


if __name__ == '__main__':
    main()
