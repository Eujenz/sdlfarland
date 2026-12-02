"""V14: time / capture one FS2 STAFF_ROLL scene of the ORIGINAL at full guest speed.

  python v14scene.py --inst 47 --inject-dir out/inj31 --out out/v14/n31.jsonl [--shots T1,T2,..] [--palpoll]
(inject dir from mkscene2.py).  Polls the scene handler's words at ~300 Hz while the guest runs and logs every change:
  mode 0x47020c, scene group 0x477110, outer state 0x477114/0x477118, handler state 0x47711c, scene elapsed 0x477134
  (= timeGetTime - 0x47712c, refreshed by the handler once per frame), timer base 0x47712c.
--shots: comma list of scene-engine times (s) at which Ctrl+F5 is sent; sends Ctrl+F5 then (a capture slows the guest for ~1 s).
Runs in a private ORIGTRACE_OUT dir with a fresh c.img copy; kills only its own DOSBox pid."""
import argparse
import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import inst as instmod          # noqa: E402
from guestmem import GuestMem   # noqa: E402

WORDS = dict(mode=(0x47020c, 2), grp=(0x477110, 4), outer=(0x477114, 4), o2=(0x477118, 4), st=(0x47711c, 4),
             el=(0x477134, 4), base=(0x47712c, 4), eng=(0x476034, 4))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, default=47)
    ap.add_argument('--inject-dir', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--shots', default='')
    ap.add_argument('--secs', type=float, default=120)
    ap.add_argument('--stars', type=float, default=0, help='every N s dump the 4 star arrays (4 x 80 x 10 bytes at 0x476490 + k*0x320) into <out>.stars')
    ap.add_argument('--extra', default='', help='comma list of extra "name=addr:size" words to log')
    a = ap.parse_args()
    words = dict(WORDS)
    for e in [x for x in a.extra.split(',') if x]:
        n, r = e.split('=')
        ad, sz = r.split(':')
        words[n] = (int(ad, 0), int(sz))
    shots = [float(x) for x in a.shots.split(',') if x]
    I = instmod.Instance(a.inst, game=2, inject_dir=a.inject_dir)
    I.prepare()
    try:
        I.boot()
        I.launch_game()
        I.load_slot(30)
        time.sleep(8)
        m = GuestMem(I.pid)
        for _ in range(10):
            if m.locate(instmod.EXE[2]) and m.u16(0x47020c) < 20:
                break
            time.sleep(2)
        else:
            raise SystemExit('locate failed')
        print('mode after load', m.u16(0x47020c), file=sys.stderr)
        out = open(a.out, 'w')
        sf = open(a.out + '.stars', 'w') if a.stars else None
        next_star = 0
        last = None
        t_scene = None
        t_end = None
        t0 = time.perf_counter()
        shot_i = 0
        shotlog = []
        while time.perf_counter() - t0 < a.secs:
            try:
                rec = {k: (m.u16(ad) if sz == 2 else m.u32(ad)) for k, (ad, sz) in words.items()}
            except Exception:
                time.sleep(0.01)
                continue
            now = time.perf_counter()
            if rec != last:
                rec['t'] = round(now - t0, 4)
                out.write(json.dumps(rec) + '\n')
                last = {k: v for k, v in rec.items() if k != 't'}
            if sf and now >= next_star and rec['mode'] == 8:
                next_star = now + a.stars
                try:
                    blob = m.read(0x476480, 0x14 + 0x320 * 5)
                    cyc = m.read(m.u32(0x476048), 0x70)
                    sf.write(json.dumps({'t': round(now - t0, 3), 'el': rec['el'], 'hex': blob.hex(), 'cyc': cyc.hex()}) + chr(10))
                    sf.flush()
                except Exception:
                    pass
            if rec['mode'] == 8 and t_scene is None and rec['st'] is not None:
                t_scene = now
            tg = (rec['base'] + rec['el'] - rec['eng']) & 0xFFFFFFFF if rec['eng'] else 0   # scene-engine time (ms) at the last handler call
            if t_scene and shot_i < len(shots) and 0 < tg < 10**7 and tg / 1000.0 >= shots[shot_i]:
                shot_i += 1
                shotlog.append({'i': shot_i - 1, 'tg': tg, 'host': round(now - t0, 3)})
                I.desk.key('C+F5')
            if t_scene and rec['mode'] != 8:
                t_end = t_end or now
                if now - t_end > 1.5:
                    break
            time.sleep(0.002)
        out.close()
        json.dump(shotlog, open(a.out + '.shots', 'w'))
        caps = sorted(os.listdir(I.capture))
        dst = os.path.splitext(a.out)[0] + '_shots'
        if caps:
            import shutil
            os.makedirs(dst, exist_ok=True)
            for i, c in enumerate(caps):
                shutil.copyfile(os.path.join(I.capture, c), os.path.join(dst, '%02d.png' % i))
        print('done; scene %.2f s, shots %d' % ((t_end - t_scene) if t_end and t_scene else -1, len(caps)), file=sys.stderr)
    finally:
        I.stop()


if __name__ == '__main__':
    main()
