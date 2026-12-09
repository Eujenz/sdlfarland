#!/usr/bin/env python3
"""Record the display list of the ORIGINAL FS1 scene (EVENT06 `begin` through the clone dialogue) once.

  python tools/dlcap/dlrun.py --inst 3 --out out/dl/o2          -> out/dl/o2.pkl (raw records) and out/dl/o2.dl (converted)

Boots Win95 in DOSBox on a hidden desktop (tools/origtrace), with FS.EXE replaced by the dlpatch.py copy, loads the injected `begin` save of EVENT06
and drives the dialogue by the ring itself (no state reader): Enter 0.8 s after every new text / portrait / voice record (the same dwell rule as
the port's --autoplay), the shop that EVENT06 opens (op 0x31) is left with Esc, Alt+R, Alt+Y after 4 s without new events.  Ends 4 s after the
battle BGM starts.  Needs ~3.5 min wall time (Win95 boot 60-100 s)."""
import argparse
import os
import pickle
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(HERE, '..', 'origtrace'))
sys.path.insert(0, HERE)
import inst as instmod            # noqa: E402
from guestmem import GuestMem     # noqa: E402
import dlpatch                    # noqa: E402
import dlread                     # noqa: E402
import dlconv                     # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, default=3)
    ap.add_argument('--event', type=int, default=6)
    ap.add_argument('--label', default='begin')
    ap.add_argument('--out', required=True)
    ap.add_argument('--adv', type=float, default=0.8)
    ap.add_argument('--secs', type=float, default=300)
    a = ap.parse_args()
    inj = a.out + '_inj'
    shutil.rmtree(inj, ignore_errors=True)
    subprocess.run([sys.executable, os.path.join(ROOT, 'tools', 'origtrace', 'mkinject.py'), str(a.event), inj, '--label', a.label], check=True)
    dlpatch.build(instmod.EXE[1], os.path.join(inj, 'FS.EXE'))
    I = instmod.Instance(a.inst, game=1, inject_dir=inj)
    I.prepare()
    t_start = time.time()
    try:
        I.boot()
        I.launch_game()
        I.load_slot(30)
        time.sleep(6)
        m = GuestMem(I.pid)
        ok = False
        for _ in range(10):
            if m.locate(os.path.join(inj, 'FS.EXE')):
                ok = True
                break
            time.sleep(2)
        if not ok:
            raise SystemExit('could not locate the game in guest memory')
        t_game = time.time()
        p = dlread.DLPoller(m)
        p.start()
        seen, last_ev, last_press, stall, bgm_t = 0, time.time(), 0, 0, None
        n_press = 0
        while time.time() - t_game < a.secs:
            time.sleep(0.1)
            recs = p.recs
            n = len(recs)
            now = time.time()
            for r in recs[seen:n]:
                if r[1] in (3, 4, 7):                       # text / face / wave
                    if not (r[1] == 3 and r[2][2] < 8):     # (shop list rows at y 1..2 are not dialogue)
                        last_ev = now
                if r[1] == 6 and r[2][0] == 7 and bgm_t is None:
                    bgm_t = now
            seen = n
            if bgm_t and now - bgm_t > 4:
                break
            if now - last_ev > a.adv and last_press < last_ev:
                I.desk.keys('ENTER')
                last_press = now
                n_press += 1
            elif now - last_ev > 4 and now - last_press > 4:
                stall += 1
                last_press = now
                I.desk.keys(('ESC WAIT300 A+R WAIT600 A+Y', 'ENTER')[stall % 2])
        recs = p.stop()
        pickle.dump(recs, open(a.out + '.pkl', 'wb'))
        txt, scr = dlconv.convert(recs)
        open(a.out + '.dl', 'w', encoding='utf-8').write(txt)
        print('original capture: %d records, lost %d, polls %d, %d Enter presses, scene %.1f s, total %.0f s' % (
            len(recs), p.lost, p.polls, n_press, time.time() - t_game, time.time() - t_start))
    finally:
        I.stop()


if __name__ == '__main__':
    main()
