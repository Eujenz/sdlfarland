"""V28: FS2 shop screens of the original (hidden DOSBox), for the pixel comparison with the port.

  python v28shop.py <inst> <store|weapon> <outdir> [--keys "..."]

Builds the injection (port-written SAVE30.DAT of `--fs2 --event 0 --label <label>` + EVENT00.DAT whose `restart` label is re-pointed to <label>, so the
load lands in the shop scene), boots (with retries: the hidden Win95 sometimes stops at 'device IOS'), loads slot 30 and takes 640 x 480 frames
(Ctrl+F5) of: the shop list, the list with the 2nd row selected, the quantity dialog (Enter on a row) and, for the weapon shop, the 'who buys' dialog.
Frames go to <outdir> (inside out/, never committed)."""
import json
import os
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..'))
import inst as instmod  # noqa: E402
import mkinject  # noqa: E402


def main():
    n, label, outdir = int(sys.argv[1]), sys.argv[2], sys.argv[3]
    repo = os.path.abspath(os.path.join(HERE, '..', '..'))
    work = os.path.join(repo, 'out', 'v28', 'inj_shop_' + label)
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    shutil.copyfile(os.path.join(repo, 'out', 'v28', 'shop_' + label, 'SAVE30.DAT'), os.path.join(work, 'SAVE30.DAT'))
    src = os.path.join(instmod.BASE, 'gamedata', 'FS2', 'DATA', 'event00.dat')
    mkinject.patch_event(src, os.path.join(work, 'EVENT00.DAT'), label)
    os.makedirs(outdir, exist_ok=True)
    for attempt in range(4):
        I = instmod.Instance(n, game=2, keep=True, inject_dir=work)
        I.prepare()
        I.boot()
        I.launch_game()
        time.sleep(6)
        I.shot()
        I.load_slot(30)
        json.dump(dict(pid=I.pid), open(os.path.join(I.dir, 'inst.json'), 'w'))
        for i in range(5):
            time.sleep(3)
            q = I.shot()
            if q:
                shutil.copyfile(q, os.path.join(outdir, 'dbg%d.png' % i))
        if I.attach():
            break
        print('boot failed, retry', file=sys.stderr)
        I.stop()
    print('pid', I.pid)
    seq = [('list', ''), ('list_row2', 'DOWN'), ('qty', 'ENTER')]
    if label == 'weapon':
        seq += [('qty_esc', 'ESC'), ('list_row4', 'DOWN DOWN'), ('who', 'ENTER')]
    for name, keys in seq:
        if keys:
            I.desk.keys(keys)
            time.sleep(1.2)
        p = I.shot()
        if p:
            shutil.copyfile(p, os.path.join(outdir, name + '.png'))
            print(name, '->', p)
    I.keep = False
    I.stop()


if __name__ == '__main__':
    main()
