"""V23 item 1: synthetic FS2 script that exercises the script WAVE slot table (loop flag `*name`, `WAVE ""`, one-shot slot release).

  python mkwave2.py OUTDIR            ->  OUTDIR/SAVE30.DAT + OUTDIR/EVENT13.DAT   (inject into the guest: Instance(inject_dir=OUTDIR) / the port's data)

Script (after WAIT 15000 for the poller to attach), every step is `WAVE ...; WAIT ms`:
  A  loop replaced by loop:  WAVE "*blow" 3000 / WAVE "*rumbling" 3000 / WAVE "" 3000
  B  loop over a one-shot:   WAVE "run" 300 / WAVE "*church" 3000 / WAVE "" 3000
  C  one-shot beside a loop: WAVE "*blow" 500 / WAVE "run" 4000 / WAVE "" 2000
  D  loop outlives its sound: WAVE "*rumbling" 9000 (the sample is 3.6 s) / WAVE "" 2000
  E  one-shot alone:         WAVE "run" 4000 (sample 1.5 s: when does the slot free?) / WAVE "wave" (9.9 s) 12000
Marks: the script pointer (0x466304) is logged with every table change, so the poller can tie each table state to its op."""
import argparse
import os
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
STEPS = [
    ('A', [('*blow', 3000), ('*rumbling', 3000), ('', 3000)]),
    ('B', [('run', 300), ('*church', 3000), ('', 3000)]),
    ('C', [('*blow', 500), ('run', 4000), ('', 2000)]),
    ('D', [('*rumbling', 9000), ('', 2000)]),
    ('E', [('run', 4000), ('wave', 12000)]),
]


def num(v):
    return bytes([v]) if 0 <= v < 0x80 else b'\x80' + struct.pack('<i', v)


def tail():
    t = b''
    for _, ops in STEPS:
        for name, wait in ops:
            t += b'\xff\x10' + name.encode('latin-1') + b'\0'
            t += b'\xff\x01' + num(wait)
    return t + b'\xff\xff'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('outdir')
    ap.add_argument('--pre-wait', type=int, default=15000)
    a = ap.parse_args()
    cmd = [sys.executable, os.path.join(HERE, 'mkscene2.py'), a.outdir, '0', '--pre-wait', str(a.pre_wait), '--tail', tail().hex()]
    subprocess.run(cmd, check=True)


if __name__ == '__main__':
    main()
