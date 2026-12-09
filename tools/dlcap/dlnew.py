#!/usr/bin/env python3
"""Record the first seconds of the ORIGINAL's new game (FS2 episode 0 or FS1) as a display list.

  python tools/dlcap/dlnew.py --game 2 --secs 100 --out out/dl/n2 [--inst 3]

Boots Win95 with the patched FS.EXE, starts a new game from the launcher (Alt+I), drives the dialogue by the ring (Enter 0.8 s after the last text /
portrait / voice record) and stops after --secs of scene time.  Writes <out>.pkl and <out>.dl."""
import argparse
import os
import pickle
import shutil
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'origtrace'))
sys.path.insert(0, HERE)
import inst as instmod            # noqa: E402
from guestmem import GuestMem     # noqa: E402
import dlpatch                    # noqa: E402
import dlread                     # noqa: E402
import dlconv                     # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--game', type=int, default=2)
    ap.add_argument('--inst', type=int, default=3)
    ap.add_argument('--out', required=True)
    ap.add_argument('--secs', type=float, default=100)
    ap.add_argument('--adv', type=float, default=0.8)
    a = ap.parse_args()
    inj = a.out + '_inj'
    shutil.rmtree(inj, ignore_errors=True)
    os.makedirs(inj)
    head, _, _ = dlpatch.build(instmod.EXE[a.game], os.path.join(inj, 'FS.EXE'), a.game)
    I = instmod.Instance(a.inst, game=a.game, inject_dir=inj)
    I.prepare()
    try:
        t0 = time.time()
        I.boot()
        I.launch_game()
        I.new_game()
        time.sleep(3)
        m = GuestMem(I.pid)
        for _ in range(10):
            if m.locate(os.path.join(inj, 'FS.EXE')):
                break
            time.sleep(2)
        else:
            raise SystemExit('could not locate the game')
        p = dlread.DLPoller(m, game=a.game, head=head)
        p.start()
        t1 = time.time()
        seen, last_ev, last_press, n_press, shop_t = 0, time.time(), 0, 0, 0
        while time.time() - t1 < a.secs:
            time.sleep(0.1)
            now = time.time()
            n = len(p.recs)
            for r in p.recs[seen:n]:
                if r[1] in (3, 4, 7) and not (r[1] == 3 and r[2][2] < 8):
                    last_ev = now
                if r[1] == 3 and r[2][2] < 8:
                    shop_t = now
            seen = n
            if now - last_ev > a.adv and last_press < last_ev:
                I.desk.keys('ENTER')
                last_press = now
                n_press += 1
            elif now - last_ev > 4 and now - last_press > 4:
                last_press = now
                I.desk.keys('ENTER')
        recs = p.stop()
        pickle.dump(recs, open(a.out + '.pkl', 'wb'))
        txt, scr = dlconv.convert(recs, a.game)
        open(a.out + '.dl', 'w', encoding='utf-8').write(txt)
        print('original new game FS%d: %d records, %d frames, %d Enter presses, scene %.0f s, total %.0f s (boot %.0f s), lost %d' % (
            a.game, len(recs), txt.count('\nF '), n_press, time.time() - t1, time.time() - t0, t1 - t0, p.lost))
    finally:
        I.stop()


if __name__ == '__main__':
    main()
