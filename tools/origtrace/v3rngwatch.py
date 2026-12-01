"""watch the original's RNG words (change log with ui state):  python v3rngwatch.py INST GAME SECS"""
import sys
import time
import os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from v3lib import Orig  # noqa: E402

o = Orig(int(sys.argv[1]), int(sys.argv[2]))
t0 = time.time()
prev = None
n = 0
while time.time() - t0 < float(sys.argv[3]):
    r = o.rng_get()
    if r != prev:
        n += 1
        print('%.2f ui %d rng %s' % (time.time() - t0, o.ui(), r))
        prev = r
    time.sleep(0.005)
print('changes', n)
