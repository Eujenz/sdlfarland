"""Interactive helper: boot an instance with a save, run steps ('keys:...', 'poke:ADDR:HEXBYTES', 'shot:NAME', 'wait:S', 'state'),
copy screenshots to --outdir.  python explore.py --inst 6 --save S.DAT --slot 1 --outdir D --steps "wait:6" "poke:0x45cfcc:01000000" ..."""
import argparse
import os
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import inst as instmod          # noqa: E402
from guestmem import GuestMem   # noqa: E402
from origstate import Reader    # noqa: E402

ap = argparse.ArgumentParser()
ap.add_argument('--inst', type=int, default=6)
ap.add_argument('--game', type=int, default=1)
ap.add_argument('--save')
ap.add_argument('--slot', type=int, default=30)
ap.add_argument('--new', action='store_true')
ap.add_argument('--outdir', required=True)
ap.add_argument('--steps', nargs='*', default=[])
a = ap.parse_args()
os.makedirs(a.outdir, exist_ok=True)
I = instmod.Instance(a.inst, game=a.game, save=a.save)
I.prepare()
try:
    I.boot()
    I.launch_game()
    I.new_game() if a.new else I.load_slot(a.slot)
    time.sleep(8)
    m = GuestMem(I.pid, writable=True)
    for _ in range(10):
        if m.locate(instmod.EXE[a.game]) and m.u16(0x45cf8c) < 100:
            break
        time.sleep(2)
    r = Reader(m, a.game)
    for st in a.steps:
        k, _, v = st.partition(':')
        if k == 'keys':
            I.desk.keys(v)
        elif k == 'wait':
            time.sleep(float(v))
        elif k == 'poke':
            ad, _, hx = v.partition(':')
            m.write(int(ad, 16), bytes.fromhex(hx))
        elif k == 'shot':
            p = I.shot()
            if p:
                shutil.copyfile(p, os.path.join(a.outdir, v + '.png'))
        elif k == 'state':
            s = r.sample()
            print({x: s.get(x) for x in ('mode_raw', 'ev', 'turn', 'ui', 'phase', 'pc', 'label', 'bgm')}, flush=True)
        print('step', st, flush=True)
finally:
    I.stop()
