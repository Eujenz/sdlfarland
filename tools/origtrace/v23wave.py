"""V23 item 1: poll the ORIGINAL FS2's script WAVE slot table (0x4637a8, 16 buffer pointers) and the script pointer (0x466304) at ~250 Hz while mkwave2.py's
script runs.  Logs every change (host perf_counter seconds `t`): slots = the 16 pointers as a compact list (index:ptr hex), pc = script pointer.

  python v23wave.py --inst 180 --inject-dir out/v23/wave2 --out out/v23/wave2.jsonl [--secs 90]"""
import argparse
import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import inst as instmod          # noqa: E402
from guestmem import GuestMem   # noqa: E402

TABLE = 0x4637a8
PC = 0x466304
MODE = 0x47020c


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, default=180)
    ap.add_argument('--inject-dir', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--secs', type=float, default=90)
    a = ap.parse_args()
    I = instmod.Instance(a.inst, game=2, inject_dir=a.inject_dir)
    I.prepare()
    try:
        I.boot()
        I.launch_game()
        I.load_slot(30)
        m = GuestMem(I.pid)
        for _ in range(20):
            if m.locate(instmod.EXE[2]) and m.u16(MODE) in range(1, 10):
                break
            time.sleep(1)
        else:
            raise SystemExit('locate failed')
        out = open(a.out, 'w')
        last = None
        t0 = time.perf_counter()
        while time.perf_counter() - t0 < a.secs:
            try:
                raw = m.read(TABLE, 64)
                pc = m.u32(PC)
            except Exception:
                time.sleep(0.01)
                continue
            slots = ['%d:%x' % (i, int.from_bytes(raw[4 * i:4 * i + 4], 'little')) for i in range(16) if raw[4 * i:4 * i + 4] != b'\0\0\0\0']
            rec = dict(slots=slots, pc=pc)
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
