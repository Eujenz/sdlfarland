"""FS1 map 16 lightning (0x41998b case 1, draw path 0x419c3b..) in the ORIGINAL: a battle-mode scene on map 16 with the RNG forced.

  python bgbolt.py --out out/bolt [--inst 113] [--inject out/lt_inj] [--pics 0,1,2,3] [--shots 3]

The injection is `mkinject.py 16 out/lt_inj --label restart` (event 16's resume label: LOAD_MAP 16, SCROLL_UNIT, FIELD_UI, FADE_IN = the
battle on map 16 in mode 1).  Every layer build asks rand(50) (== 0 -> bolt) then rand(4) (the picture); this script rewrites the three
Wichmann-Hill seed words (FS1 0x44efb8..c0) every ~2 ms with a triple whose next two draws are (0, i), so EVERY build strikes with picture i,
and takes Ctrl+F5 captures with the rotation counter [0x45cca0] and the seeds read before / after.  Output: <out>/o_<i>_<k>.png and
<out>/shots.json.  Evidence stays in out/ (git-ignored)."""
import argparse
import json
import os
import shutil
import sys
import threading
import time
import struct

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import inst as instmod          # noqa: E402
from guestmem import GuestMem   # noqa: E402
from v3rng import step          # noqa: E402

RNG = 0x44efb8


def seeds_for(i):
    """a seed triple whose next two rand() results are rand(50) == 0 and rand(4) == i"""
    import random
    rnd = random.Random(7 + i)
    while True:
        s = (rnd.randrange(1, 30269), rnd.randrange(1, 30307), rnd.randrange(1, 30323))
        a = step(s)
        if sum(a) % 50 == 0 and sum(step(a)) % 4 == i:
            return s


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', required=True)
    ap.add_argument('--inst', type=int, default=113)
    ap.add_argument('--inject', default=os.path.join(HERE, '..', '..', 'out', 'lt_inj'))
    ap.add_argument('--pics', default='0,1,2,3')
    ap.add_argument('--shots', type=int, default=3)
    ap.add_argument('--diag', action='store_true')
    a = ap.parse_args()
    out = os.path.abspath(a.out)
    os.makedirs(out, exist_ok=True)
    I = instmod.Instance(a.inst, game=1, inject_dir=os.path.abspath(a.inject))
    I.prepare()
    log = []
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
        time.sleep(4)
        print('map', m.u32(0x45cfb8), 'mode', m.u16(0x45de6c), 'ui', m.u32(0x45cfdc), 'pal-state', hex(m.u16(0x44d300)), 'bg', hex(m.u32(0x45cfa0)),
              file=sys.stderr)
        cur = {'s': None}
        stop = threading.Event()

        def poker():
            while not stop.is_set():
                s = cur['s']
                if s is not None:
                    try:
                        m.write(RNG, struct.pack('<3I', *s))
                    except Exception:
                        pass
                time.sleep(0.002)

        th = threading.Thread(target=poker, daemon=True)
        th.start()
        for i in [int(x) for x in a.pics.split(',')]:
            cur['s'] = seeds_for(i)
            time.sleep(1.5)
            for k in range(a.shots):
                r0 = m.u32(0x45cca0)
                p = I.shot()
                r1 = m.u32(0x45cca0)
                if p:
                    dst = os.path.join(out, 'o_%d_%d.png' % (i, k))
                    shutil.copyfile(p, dst)
                    log.append({'pic': i, 'k': k, 'file': os.path.basename(dst), 'rot0': r0, 'rot1': r1, 'fade': m.u16(0x44d300),
                                'scroll': [m.i32(0x45ccb0), m.i32(0x45ccb4)]})
                time.sleep(0.3)
        cur['s'] = None
        if a.diag:                       # time series of the seeds / fade weight / rotation counter, natural (untouched) RNG and then with the poke
            for label, pic in (('free', None), ('poke', int(a.pics.split(',')[0]))):
                cur['s'] = seeds_for(pic) if pic is not None else None
                rows, t1 = [], time.perf_counter()
                last = None
                while time.perf_counter() - t1 < 2.0:
                    try:
                        rec = (m.u32(RNG), m.u32(RNG + 4), m.u32(RNG + 8), m.u16(0x44d300), m.u32(0x45cca0), m.u32(0x45cfdc))
                    except Exception:
                        continue
                    if rec != last:
                        rows.append([round(time.perf_counter() - t1, 4)] + list(rec))
                        last = rec
                json.dump(rows, open(os.path.join(out, 'diag_%s.json' % label), 'w'))
            cur['s'] = None
        stop.set()
        json.dump(log, open(os.path.join(out, 'shots.json'), 'w'), indent=1)
    finally:
        I.stop()


if __name__ == '__main__':
    main()
