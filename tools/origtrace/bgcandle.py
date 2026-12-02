"""FS2 stage 16 candle flames in the ORIGINAL: hold the frame word [0x46f13c] at each value 0..4 (written every ~0.2 ms; the exe steps it once per spin and
draws in the same spin, so the picture shows the held value or its successor) and take Ctrl+F5 captures with the word read before / after.

  python bgcandle.py --out out/candle [--inst 133] [--shots 3] [--exe build3/farland.exe]

Same injection as `bgstage.py --game 2 --stages 16 --spawn terrace,1001,12,8,open` (the camera on the altar).  Output <out>/o_<F>_<k>.png and
<out>/shots.json (held value, word before / after the capture).  Evidence stays in out/ (git-ignored)."""
import argparse
import json
import os
import shutil
import struct
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bgstage                  # noqa: E402
import inst as instmod          # noqa: E402
from guestmem import GuestMem   # noqa: E402

FRAME = 0x46f13c


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', required=True)
    ap.add_argument('--inst', type=int, default=133)
    ap.add_argument('--shots', type=int, default=3)
    ap.add_argument('--exe', default=os.path.join(HERE, '..', '..', 'build3', 'farland.exe'))
    a = ap.parse_args()
    out = os.path.abspath(a.out)
    os.makedirs(out, exist_ok=True)
    inj = os.path.join(out, 'inj')
    bgstage.build(2, inj, [16], 5 * a.shots * 4000 + 20000, 30000, os.path.abspath(a.exe), 'terrace,1001,12,8,open')
    I = instmod.Instance(a.inst, game=2, inject_dir=inj)
    I.prepare()
    shots = []
    try:
        I.boot()
        I.launch_game()
        I.load_slot(30)
        time.sleep(8)
        m = GuestMem(I.pid, writable=True)
        for _ in range(10):
            if m.locate(instmod.EXE[2]):
                break
            time.sleep(2)
        else:
            raise SystemExit('locate failed')
        t0 = time.time()
        while time.time() - t0 < 200:
            try:
                if m.u32(bgstage.MAPVAR[2]) == 16:
                    break
            except Exception:
                pass
            time.sleep(0.3)
        time.sleep(4)
        hold = {'v': None}
        stop = threading.Event()

        def poker():
            while not stop.is_set():
                v = hold['v']
                if v is not None:
                    try:
                        m.write(FRAME, struct.pack('<I', v))
                    except Exception:
                        pass
                time.sleep(0.0002)

        threading.Thread(target=poker, daemon=True).start()
        for F in range(5):
            hold['v'] = F
            time.sleep(0.5)
            for k in range(a.shots):
                w0 = m.u32(FRAME)
                p = I.shot()
                w1 = m.u32(FRAME)
                if p:
                    dst = os.path.join(out, 'o_%d_%d.png' % (F, k))
                    shutil.copyfile(p, dst)
                    shots.append({'held': F, 'k': k, 'file': os.path.basename(dst), 'w0': w0, 'w1': w1})
                time.sleep(0.3)
        hold['v'] = None
        stop.set()
        json.dump(shots, open(os.path.join(out, 'shots.json'), 'w'), indent=1)
    finally:
        I.stop()
        shutil.rmtree(inj, ignore_errors=True)


if __name__ == '__main__':
    main()
