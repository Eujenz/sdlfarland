"""Capture original Win95 dialogs (V8): boot one instance with injected saves, press the given keys, take Ctrl+F5 frames.

  python uicap.py --game 1 --inject DIR --slot 30 --out OUTDIR --steps "F5 WAIT1500 SHOT:save0 DOWN DOWN SHOT:save2 ESC WAIT500 F1 WAIT1500 SHOT:load0"

DIR = folder with SAVEnn.DAT (+ patched EVENTnn.DAT), copied into the guest like run_orig.py --inject-dir.  Steps: key tokens of
hd.Desktop.key, WAIT<ms>, SHOT:<name> (Ctrl+F5 frame copied to OUTDIR/<name>.png).  The instance is stopped at the end."""
import argparse
import os
import shutil
import sys
import time

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import inst as instmod  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, default=5)
    ap.add_argument('--game', type=int, default=1)
    ap.add_argument('--inject')
    ap.add_argument('--slot', type=int, default=30)
    ap.add_argument('--out', required=True)
    ap.add_argument('--steps', required=True)
    ap.add_argument('--title', action='store_true')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    I = instmod.Instance(a.inst, game=a.game, inject_dir=a.inject, keep=True)
    try:
        I.prepare()
        I.boot()
        I.launch_game()
        if not a.title:
            I.load_slot(a.slot)
        for st in a.steps.split():
            if st.startswith('WAIT'):
                time.sleep(int(st[4:]) / 1000.0)
            elif st.startswith('SHOT:'):
                f = I.shot()
                if f:
                    shutil.copy(f, os.path.join(a.out, st[5:] + os.path.splitext(f)[1]))
                    print('shot', st[5:], f)
                else:
                    print('no capture for', st)
            else:
                I.desk.key(st)
                time.sleep(0.25)
    finally:
        I.stop()


if __name__ == '__main__':
    main()
