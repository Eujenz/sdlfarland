"""FS1 lightning palette flash (0x41a7f6 / 0x419d45 -> 0x4087e6 palette setter) in the ORIGINAL: palette buffers and fade weight, sampled per tick.

  python bgpal.py --out out/pal [--inst 132] [--inject out/lt_inj2] [--pic 0] [--shots 3] [--secs 6]

The injection is a battle on map 16 WITH units: event 16's `restart` label re-pointed to the real battle start (LOAD_MAP 16; LOAD_UNITS 16; SCROLL_UNIT 1;
SYS 23; FADE_IN; PLAYER_PHASE), see the commit notes.  The RNG seeds (FS1 0x44efb8..c0) are rewritten every 2 ms (as bgbolt.py) so each layer build
strikes with picture --pic; the fade gate then makes the strikes follow each other every ~1 s.  Without touching the capture hotkey the script reads, as fast
as the guest-memory reader allows, the fade weight [0x44d300], speed [0x4512d0], start tick [0x4517f4] and the palette buffers (base 0x450ed0, current
0x450ad0, target 0x4512d4, 256 x 4 bytes B G R flag) and logs every change: Output <out>/series.json = {'base': hex, 'events': [{t, w, speed, start, cur, tgt}]}
where cur / tgt are the buffers read at the first sample with w < 0x80 of each flash.  Then --shots Ctrl+F5 captures (they stall the guest ~1 s) with the
weight and buffers read at the capture.  Evidence stays in out/ (git-ignored)."""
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
import inst as instmod          # noqa: E402
from guestmem import GuestMem   # noqa: E402
from bgbolt import seeds_for, RNG   # noqa: E402

W, SPD, START = 0x44d300, 0x4512d0, 0x4517f4
BASE, CUR, TGT = 0x450ed0, 0x450ad0, 0x4512d4


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', required=True)
    ap.add_argument('--inst', type=int, default=132)
    ap.add_argument('--inject', default=os.path.join(HERE, '..', '..', 'out', 'lt_inj2'))
    ap.add_argument('--pic', type=int, default=0)
    ap.add_argument('--shots', type=int, default=3)
    ap.add_argument('--secs', type=float, default=6)
    a = ap.parse_args()
    out = os.path.abspath(a.out)
    os.makedirs(out, exist_ok=True)
    I = instmod.Instance(a.inst, game=1, inject_dir=os.path.abspath(a.inject))
    I.prepare()
    try:
        I.boot()
        I.launch_game()
        I.load_slot(30)
        time.sleep(8)
        m = GuestMem(I.pid, writable=True)
        for _ in range(10):
            if m.locate(instmod.EXE[1]):
                break
            time.sleep(2)
        else:
            raise SystemExit('locate failed')
        t0 = time.time()
        while time.time() - t0 < 150:
            try:
                if m.u32(0x45cfb8) == 16 and m.u16(0x45de6c) == 1:
                    break
            except Exception:
                pass
            time.sleep(0.5)
        t0 = time.time()
        while time.time() - t0 < 90 and m.u16(0x45de6c) != 1:   # the battle start shows the mode 7 first; the lightning needs mode 1
            time.sleep(0.5)
        time.sleep(3)
        print('map', m.u32(0x45cfb8), 'mode', m.u16(0x45de6c), 'ui', m.u32(0x45cfdc), 'w', hex(m.u16(W)), file=sys.stderr)
        I.shot()                                                  # a key press: the battle start waits for one (mode 7 -> 1)
        time.sleep(3)
        print('after key: mode', m.u16(0x45de6c), file=sys.stderr)
        base = m.read(BASE, 1024).hex()
        seeds = seeds_for(a.pic)
        stop = threading.Event()
        on = threading.Event()

        def poker():
            while not stop.is_set():
                if on.is_set():
                    try:
                        m.write(RNG, struct.pack('<3I', *seeds))
                    except Exception:
                        pass
                time.sleep(0.002)

        threading.Thread(target=poker, daemon=True).start()
        on.set()
        events, series = [], []
        t1 = time.perf_counter()
        last_w, cur_ev = 0x80, None
        while time.perf_counter() - t1 < a.secs:
            try:
                w, spd, st = m.u16(W), m.u16(SPD), m.u32(START)
            except Exception:
                continue
            t = round(time.perf_counter() - t1, 4)
            if w != last_w:
                series.append([t, w])
                if cur_ev is None and w < 0x80:
                    cur_ev = {'t': t, 'w': w, 'mode': m.u16(0x45de6c), 'speed': spd, 'start': st, 'cur': m.read(CUR, 1024).hex(), 'tgt': m.read(TGT, 1024).hex()}
                    events.append(cur_ev)
                if w == 0x80:
                    cur_ev = None
                last_w = w
        on.clear()
        json.dump({'base': base, 'events': events, 'series': series}, open(os.path.join(out, 'series.json'), 'w'))
        shots = []
        on.set()
        time.sleep(1.5)
        for k in range(a.shots):
            w0 = m.u16(W)
            p = I.shot()
            w1 = m.u16(W)
            if p:
                dst = os.path.join(out, 'o_%d.png' % k)
                shutil.copyfile(p, dst)
                shots.append({'file': os.path.basename(dst), 'w0': w0, 'w1': w1, 'cur': m.read(CUR, 1024).hex(), 'tgt': m.read(TGT, 1024).hex()})
            time.sleep(0.3)
        on.clear()
        stop.set()
        json.dump(shots, open(os.path.join(out, 'shots.json'), 'w'))
    finally:
        I.stop()


if __name__ == '__main__':
    main()
