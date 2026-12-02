"""v13keys.py INST key...: press keys in the served instance and print the cursor words / UI state after each (debug aid)"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from v3lib import Orig  # noqa: E402

o = Orig(int(sys.argv[1]), 2)
print('before', o.m.i32(0x46f200), o.m.i32(0x46f204), o.ui())
for k in sys.argv[2:]:
    o.keys(k)
    time.sleep(1.0)
    print(k, o.m.i32(0x46f200), o.m.i32(0x46f204), o.ui(), hex(o.m.u32(0x45e6e4)))
