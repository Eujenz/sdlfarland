"""V25 driver for an instance started with v22boot.py (FS1): mouse / cancel messages inside MODAL loops through the timer stub of v25lib.

  python v25modal.py --inst 201 install                 # once, while the main loop runs (scene / battle): hooks the main-loop mode dispatch, starts the timer
  python v25modal.py --inst 201 popup-cancel            # dismiss an open battle / town popup (WM_CANCELMODE to the active window)
  python v25modal.py --inst 201 rclick X Y | lclick X Y # synthetic click on the active window (client coordinates; also moves the guest cursor there)
  python v25modal.py --inst 200 command ID [NOTIFY]     # WM_COMMAND to the active dialog: e.g. the shop's LBN_DBLCLK = command 1082 2
  python v25modal.py --inst 200 shot NAME OUTDIR        # Ctrl+F5 capture of the instance into OUTDIR/NAME.png

Findings and measurements: docs/archive/verify/v25-ui-audio-leftovers.md.  The shop opens only after `install` was done in the scene before it."""
import argparse
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from v25lib import (TOrig, WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP, WM_RBUTTONDOWN, WM_RBUTTONUP, WM_CANCELMODE, WM_COMMAND)  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, required=True)
    ap.add_argument('--game', type=int, default=1)
    ap.add_argument('cmd')
    ap.add_argument('args', nargs='*')
    a = ap.parse_args()
    o = TOrig(a.inst, a.game)
    if a.cmd == 'install':
        o.timer_install_modes()
        time.sleep(1.5)
        t0 = o.tick()
        time.sleep(1.0)
        print('timer ticks', t0, o.tick())
    elif a.cmd == 'popup-cancel':
        o.tmouse(WM_CANCELMODE, 0, 0, 0, wait=1.0)
    elif a.cmd in ('lclick', 'rclick'):
        x, y = int(a.args[0]), int(a.args[1])
        o.tmouse(WM_MOUSEMOVE, 0, x, y, wait=0.5)
        if a.cmd == 'lclick':
            o.tmouse(WM_LBUTTONDOWN, 1, x, y, wait=0.4)
            o.tmouse(WM_LBUTTONUP, 0, x, y, wait=0.8)
        else:
            o.tmouse(WM_RBUTTONDOWN, 2, x, y, wait=0.4)
            o.tmouse(WM_RBUTTONUP, 0, x, y, wait=0.8)
    elif a.cmd == 'command':
        ident = int(a.args[0])
        notify = int(a.args[1]) if len(a.args) > 1 else 0
        o.tmouse(WM_COMMAND, (notify << 16) | ident, 0, 0, wait=1.0)
    elif a.cmd == 'shot':
        from v22drv import Drv
        print(Drv(a.inst, a.game, a.args[1], install=False).shot(a.args[0]))
    else:
        ap.error('unknown command')


if __name__ == '__main__':
    main()
