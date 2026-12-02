"""V17 / V11: synthetic FS1 script that exercises the sound / music waits of the script engine (original and port run the same file).

  python mkaudio1.py OUTDIR [--port-data DIR]  ->  OUTDIR/SAVE30.DAT + OUTDIR/EVENT26.DAT (+ DIR/DATA/event26.dat for the port)
Script (FS1 event 26 slot, `begin` / `restart` re-pointed to the tail):
  0. WAIT 12000 (attach time)
  1. music: BGM 3; WAIT 4000; BGM_FADE 2000 0; BGM_STOP; BGM 5; WAIT 3000; BGM_FADE 1000 0; BGM_STOP; BGM 7; WAIT 2000; BGM_FADE 0 1500; WAIT 3000
     (fade out + stop + next track: how long does the script wait for the fade?  fade-in: no wait)
  2. voices: 12 x [WAVE <stage01 voice>; WAIT 300]: the op after WAVE must run 300 ms later whatever the length of the voice
  3. two overlapping long voices (ending 26-001 32 s, 26-002 19 s) 300 ms apart, then WAIT 1000, END."""
import argparse
import os
import shutil
import struct
import subprocess
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import fsroot  # noqa: E402
BASE = fsroot.base()

VOICES = ['stage01\\1-006', 'stage01\\1-008', 'stage01\\1-015', 'stage01\\1-016', 'stage01\\1-002', 'stage01\\1-003', 'stage01\\1-004',
          'stage01\\1-005', 'stage01\\1-007', 'stage01\\1-009', 'stage01\\1-010', 'stage01\\1-011']


def num(v):
    return bytes([v]) if 0 <= v < 0x80 else b'\x80' + struct.pack('<i', v)


def op(o, *a):
    out = b'\xff' + bytes([o])
    for x in a:
        out += x.encode('latin-1') + b'\0' if isinstance(x, str) else num(x)
    return out


def tail():
    t = op(0x01, 12000) + op(0x0E, 3) + op(0x01, 4000)   # 12 s: time to attach to the guest memory before the first BGM op
    t += op(0x0F, 2000, 0) + op(0x1B) + op(0x0E, 5) + op(0x01, 3000)
    t += op(0x0F, 1000, 0) + op(0x1B) + op(0x0E, 7) + op(0x01, 2000)
    t += op(0x0F, 0, 1500) + op(0x01, 3000)
    for v in VOICES:
        t += op(0x10, v) + op(0x01, 300)
    t += op(0x10, 'ending\\26-001') + op(0x01, 300) + op(0x10, 'ending\\26-002') + op(0x01, 1000)
    t += b'\xff\xff'
    return t


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('outdir')
    ap.add_argument('--port-data', help='scratch data dir of the port (its DATA/event26.dat is replaced)')
    ap.add_argument('--port-exe', default=os.path.join(os.path.dirname(__file__), '..', '..', 'build3', 'farland.exe'))
    a = ap.parse_args()
    os.makedirs(a.outdir, exist_ok=True)
    gd = os.path.join(BASE, 'gamedata', 'FS')
    env = dict(os.environ, SDL_VIDEODRIVER='offscreen', SDL_AUDIODRIVER='dummy', FARLAND_SAVE_DIR=os.path.abspath(a.outdir),
               PATH='C:/msys64/ucrt64/bin;' + os.environ['PATH'])
    subprocess.run([a.port_exe, gd, '--event', '26', '--save-at-start', '30', '--max-ms', '5000'], env=env, timeout=90, check=True)
    d = bytearray(open(os.path.join(gd, 'DATA', 'event26.dat'), 'rb').read())
    p, labels = 0, {}
    while d[p] != 0xFF:
        e = d.index(0, p)
        labels[bytes(d[p:e]).decode('latin-1').lower()] = e + 1
        p = e + 5
    start = len(d)
    d += tail()
    for lab in ('begin', 'restart'):
        if lab in labels:
            struct.pack_into('<I', d, labels[lab], start)
    open(os.path.join(a.outdir, 'EVENT26.DAT'), 'wb').write(d)
    if a.port_data:
        open(os.path.join(a.port_data, 'DATA', 'event26.dat'), 'wb').write(d)
        os.makedirs(os.path.join(a.port_data, 'SAVE'), exist_ok=True)
        shutil.copyfile(os.path.join(a.outdir, 'SAVE30.DAT'), os.path.join(a.port_data, 'SAVE', 'SAVE30.DAT'))
    print('tail at', start, len(d) - start, 'bytes')


if __name__ == '__main__':
    main()
