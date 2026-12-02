"""V22 small driver helpers: capture a frame of an instance and name it, reopen a MOrig."""
import os
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from v22lib import MOrig  # noqa: E402


class Drv:
    def __init__(self, inst, game, outdir, town=False, battle=False, install=True):
        self.inst = inst
        self.o = MOrig(inst, game)
        self.cap = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'out', 'origtrace', 'inst%d' % inst, 'capture')
        self.out = outdir
        os.makedirs(outdir, exist_ok=True)
        if (town or battle) and install:
            self.o.mhook_install(town=town)

    def shot(self, name, settle=0.6):
        time.sleep(settle)
        before = set(os.listdir(self.cap))
        self.o.d.key('C+F5')
        for _ in range(20):
            time.sleep(0.3)
            new = sorted(set(os.listdir(self.cap)) - before)
            if new:
                time.sleep(0.3)
                dst = os.path.join(self.out, name + '.png')
                shutil.copyfile(os.path.join(self.cap, new[-1]), dst)
                return dst
        raise RuntimeError('no capture')

    def keys(self, seq, gap=0.25):
        self.o.d.keys(seq, gap=gap)
