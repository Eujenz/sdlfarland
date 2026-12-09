"""Build the files injected into the original's guest to start FS1 event N from its `begin`.

  python mkinject.py N OUTDIR [--port-exe build/farland.exe]  ->  OUTDIR/SAVE30.DAT (port-written original-format save of
  event N's start, farland --event N --save-at-start 30) and OUTDIR/EVENTnn.DAT (the event file with the `restart` label
  re-pointed to `begin`: loading a save runs label `restart`, which normally resumes the battle directly and would skip the
  story scenes in front of it).  run_orig.py --inject-dir OUTDIR copies both into the guest before boot."""
import argparse
import os
import struct
import subprocess
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import fsroot  # noqa: E402  (data root: FS_BASE, walk up, or the main checkout of a worktree)
BASE = fsroot.base()


def patch_event(src, dst, label='begin'):
    d = bytearray(open(src, 'rb').read())
    p, labels = 0, {}
    while d[p] != 0xFF:
        e = d.index(0, p)
        labels[bytes(d[p:e]).decode('latin-1').lower()] = e + 1
        p = e + 5
    begin = struct.unpack_from('<I', d, labels[label])[0]
    if 'restart' in labels:
        struct.pack_into('<I', d, labels['restart'], begin)
    open(dst, 'wb').write(d)
    return begin, 'restart' in labels


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('event', type=int)
    ap.add_argument('outdir')
    ap.add_argument('--label', default='begin', help='start the event at this label instead of `begin` (restart is re-pointed to it)')
    ap.add_argument('--game', type=int, default=1, help='2: FS2 (EVENTnn is an episode)')
    ap.add_argument('--port-exe', default=os.path.join(os.path.dirname(__file__), '..', '..', 'build3', 'farland.exe'))
    a = ap.parse_args()
    os.makedirs(a.outdir, exist_ok=True)
    gd = os.path.join(BASE, 'gamedata', 'FS2' if a.game == 2 else 'FS')
    env = dict(os.environ, SDL_VIDEODRIVER='offscreen', FARLAND_SAVE_DIR=os.path.abspath(a.outdir),
               PATH='C:/msys64/ucrt64/bin;' + os.environ['PATH'])
    subprocess.run([a.port_exe, gd] + (['--fs2'] if a.game == 2 else []) + ['--event', str(a.event), '--label', a.label, '--save-at-start', '30', '--max-ms', '5000'], env=env,
                   timeout=90, check=True)
    n = 'EVENT%02d.DAT' % a.event
    print('begin offset %d, restart relabelled: %s' % patch_event(os.path.join(gd, 'DATA', n), os.path.join(a.outdir, n), a.label))


if __name__ == '__main__':
    main()
