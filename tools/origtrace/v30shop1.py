"""V30: FS1 shop screens of the original (does the scene behind the shop dim?).

  python v30shop1.py <inst> <injdir> <outdir> [--presses 40]

<injdir> = mkinject.py 3 output (SAVE30.DAT + EVENT03.DAT whose `restart` points at `begin`; the FS1 shop is inline in begin).  Boots (retries: the
hidden Win95 sometimes stops at 'device IOS'), loads slot 30, then presses Enter every 1.5 s and captures a 640 x 480 frame after each press.
Frames go to <outdir> (inside out/, never committed)."""
import json
import os
import shutil
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..'))
import inst as instmod  # noqa: E402


def main():
    n, injdir, outdir = int(sys.argv[1]), sys.argv[2], sys.argv[3]
    presses = int(sys.argv[sys.argv.index('--presses') + 1]) if '--presses' in sys.argv else 40
    os.makedirs(outdir, exist_ok=True)
    for attempt in range(5):
        I = instmod.Instance(n, game=1, keep=True, inject_dir=injdir)
        I.prepare()
        I.boot()
        json.dump(dict(pid=I.pid), open(os.path.join(I.dir, 'inst.json'), 'w'))
        I.launch_game()
        time.sleep(4)
        I.load_slot(30)
        time.sleep(10)
        if I.attach():
            break
        print('boot failed, retry', file=sys.stderr)
        I.keep = False
        I.stop()
    for i in range(presses):
        p = I.shot()
        if p:
            shutil.copyfile(p, os.path.join(outdir, 'f%02d.png' % i))
        I.desk.keys('ENTER')
        time.sleep(1.5)
    print('pid', I.pid)


if __name__ == '__main__':
    main()
