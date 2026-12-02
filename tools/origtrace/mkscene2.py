"""Build the injection dir that makes the ORIGINAL FS2 play STAFF_ROLL scenes back to back (scene capture / timing).

  python mkscene2.py OUTDIR N[,N...] [--lead ms] [--bgm B]   ->  OUTDIR/SAVE30.DAT + OUTDIR/EVENT13.DAT
Each scene is preceded by `FADE_OUT 16; WAIT_FX` (as in the scripts); with --bgm, `BGM B` + `WAIT lead` come first so BGM-relative
scene timers (FS2 0x44e317: ms since the last BGM start) start a known time before the scene.  The save is the port's
`--event 13 --save-at-start 30`; the event's `restart` / `begin` labels point at the generated tail, so loading the save runs it."""
import argparse
import os
import struct
import subprocess
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import fsroot  # noqa: E402  (data root: FS_BASE, walk up, or the main checkout of a worktree)
BASE = fsroot.base()


def num(v):
    return bytes([v]) if 0 <= v < 0x80 else b'\x80' + struct.pack('<i', v)


def op(o, *a):
    return b'\xff' + bytes([o]) + b''.join(num(x) for x in a)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('outdir')
    ap.add_argument('scenes')
    ap.add_argument('--lead', type=int, default=0)
    ap.add_argument('--bgm', type=int, default=-1)
    ap.add_argument('--pre-wait', type=int, default=0, help='WAIT ms before the first scene (time to attach to the guest memory)')
    ap.add_argument('--tail', help='raw script bytes (hex) instead of the scene list, e.g. a shop: ff31 0a 0b 00 ffff')
    ap.add_argument('--port-exe', default=os.path.join(os.path.dirname(__file__), '..', '..', 'build3', 'farland.exe'))
    a = ap.parse_args()
    os.makedirs(a.outdir, exist_ok=True)
    gd = os.path.join(BASE, 'gamedata', 'FS2')
    env = dict(os.environ, SDL_VIDEODRIVER='offscreen', FARLAND_SAVE_DIR=os.path.abspath(a.outdir),
               PATH='C:/msys64/ucrt64/bin;' + os.environ['PATH'])
    subprocess.run([a.port_exe, gd, '--fs2', '--event', '13', '--save-at-start', '30', '--max-ms', '5000'], env=env, timeout=90, check=True)
    src = os.path.join(gd, 'DATA', 'event13.dat')
    d = bytearray(open(src, 'rb').read())
    p, labels = 0, {}
    while d[p] != 0xFF:
        e = d.index(0, p)
        labels[bytes(d[p:e]).decode('latin-1').lower()] = e + 1
        p = e + 5
    tail = op(0x01, a.pre_wait) if a.pre_wait else b''
    for n in ([] if a.tail else [int(x) for x in a.scenes.split(',')]):
        if a.bgm >= 0:
            tail += op(0x0E, a.bgm) + op(0x01, a.lead)
        tail += op(0x03, 16) + op(0x09) + op(0x34, n) + op(0x01, 500)
    tail += bytes.fromhex(a.tail.replace(' ', '')) if a.tail else b'\xff\xff'
    start = len(d)
    d += tail
    for lab in ('begin', 'restart'):
        if lab in labels:
            struct.pack_into('<I', d, labels[lab], start)
    open(os.path.join(a.outdir, 'EVENT13.DAT'), 'wb').write(d)
    print('tail at', start, len(tail), 'bytes')


if __name__ == '__main__':
    main()
