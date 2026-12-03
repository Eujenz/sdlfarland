"""V29: FS2 shop / loot scenes of the original reached through NEW GAME with a patched EVENT00.DAT (no injected save).

  python v29shop.py <inst> <label> <outdir> [--keys "k1;k2;..."] [--wait 25]

V28 injected a port-written save and the original returned to the title at once.  Here the guest's EVENT00.DAT gets the `begin` label
re-pointed to <label> (store / weapon / ...), then the game is started with 'New Game' (A+I) from the load dialog, so the guest builds
its own state and runs the shop scene.  Every key group of --keys (separated by ';', each group = hd.ps1 `keys` text) is followed by a
640x480 capture (Ctrl+F5).  Frames go to <outdir> (inside out/, never committed)."""
import json
import os
import shutil
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..'))
import inst as instmod  # noqa: E402


def patch_begin(src, dst, label):
    """`begin` -> a stub appended to the file: the first scene's own set-up (flag 0 = 1, SYS 6 / 10 / 34, BGM, LOAD_MAP 8, LOAD_UNITS 1: bytes
    469 .. 500 of FS2's EVENT00) followed by GOTO <label>.  Jumping straight to `store` without LOAD_UNITS made the game exit."""
    d = bytearray(open(src, 'rb').read())
    p, labels = 0, {}
    while d[p] != 0xFF:
        e = d.index(0, p)
        labels[bytes(d[p:e]).decode('latin-1').lower()] = e + 1
        p = e + 5
    start = len(d)
    d += bytes(d[469:501]) + bytes([0xFF, 0x20]) + label.encode() + bytes([0, 0xFF, 0xFF])
    struct.pack_into('<I', d, labels['begin'], start)
    open(dst, 'wb').write(d)


def main():
    n, label, outdir = int(sys.argv[1]), sys.argv[2], sys.argv[3]
    keys = sys.argv[sys.argv.index('--keys') + 1].split(';') if '--keys' in sys.argv else []
    wait = float(sys.argv[sys.argv.index('--wait') + 1]) if '--wait' in sys.argv else 25
    repo = os.path.abspath(os.path.join(HERE, '..', '..'))
    work = os.path.join(repo, 'out', 'v29', 'inj_new_' + label)
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    patch_begin(os.path.join(instmod.BASE, 'gamedata', 'FS2', 'DATA', 'event00.dat'), os.path.join(work, 'EVENT00.DAT'), label)
    os.makedirs(outdir, exist_ok=True)
    I = instmod.Instance(n, game=2, keep=True, inject_dir=work)
    I.prepare()
    I.boot()
    json.dump(dict(pid=I.pid), open(os.path.join(I.dir, 'inst.json'), 'w'))
    I.launch_game()
    time.sleep(4)
    p = I.shot()
    if p:
        shutil.copyfile(p, os.path.join(outdir, 'title.png'))
    I.new_game()
    for i in range(int(wait // 5)):
        time.sleep(5)
        p = I.shot()
        if p:
            shutil.copyfile(p, os.path.join(outdir, 'new%02d.png' % i))
    for i, k in enumerate(keys):
        I.desk.keys(k)
        time.sleep(1.5)
        p = I.shot()
        if p:
            shutil.copyfile(p, os.path.join(outdir, 'k%02d.png' % i))
    print('pid', I.pid, '(instance kept: stop it with serve.py --stop %d)' % n)
    I.keep = True


if __name__ == '__main__':
    main()
