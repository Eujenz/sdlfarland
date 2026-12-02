"""V17 / V11: poll the ORIGINAL's script position, BGM word, voice buffer and BGM-fade counter at ~250 Hz while mkaudio1.py's script runs.

  python v17audio.py --inst 100 --inject-dir out/v17/ia1 --out out/v17/a1.jsonl [--secs 120]
Logged on every change (host perf_counter seconds `t`): off = script pointer - event buffer (0x4542e8 - 0x4542ec), bgm = 0x44d4f0, wbuf = the current
DirectSound buffer pointer 0x451848 (non-zero from the WAVE op until the 1 s release timer finds it finished), fade = fade step counter 0x45e2e0
(the value 0x42c913 returns: non-zero = BGM_STOP re-runs), dev = MusicDevice word 0x45e280, mode 0x45de6c."""
import argparse
import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import inst as instmod          # noqa: E402
from guestmem import GuestMem   # noqa: E402

W = dict(mode=(0x45de6c, 2), pc=(0x4542e8, 4), buf=(0x4542ec, 4), bgm=(0x44d4f0, 2), wbuf=(0x451848, 4), fade=(0x45e2e0, 4), dev=(0x45e280, 4))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, default=100)
    ap.add_argument('--inject-dir', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--secs', type=float, default=120)
    a = ap.parse_args()
    I = instmod.Instance(a.inst, game=1, inject_dir=a.inject_dir)
    I.prepare()
    try:
        I.boot()
        I.launch_game()
        I.load_slot(30)
        m = GuestMem(I.pid)
        for _ in range(15):
            if m.locate(instmod.EXE[1]) and m.u16(0x45de6c) in range(1, 10):
                break
            time.sleep(1)
        else:
            raise SystemExit('locate failed')
        out = open(a.out, 'w')
        last = None
        t0 = time.perf_counter()
        while time.perf_counter() - t0 < a.secs:
            try:
                rec = {k: (m.u16(ad) if sz == 2 else m.u32(ad)) for k, (ad, sz) in W.items()}
            except Exception:
                time.sleep(0.01)
                continue
            rec['off'] = (rec['pc'] - rec['buf']) & 0xFFFFFFFF if rec['buf'] else 0
            del rec['pc'], rec['buf']
            if rec != last:
                out.write(json.dumps(dict(rec, t=round(time.perf_counter() - t0, 4))) + '\n')
                out.flush()
                last = rec
            time.sleep(0.003)
        out.close()
        print('done', file=sys.stderr)
    finally:
        I.stop()


if __name__ == '__main__':
    main()
