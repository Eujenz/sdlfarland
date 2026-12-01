"""Press keys one by one on a served instance and print the battle cursor tile (FS2 0x46f200/0x46f204), the UI state word
(0x46f1d8) and the selected unit pointer after each.   python keyprobe.py --inst 9 "DOWN DOWN ENTER" """
import argparse
import json
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hd                       # noqa: E402
import inst as instmod          # noqa: E402
from guestmem import GuestMem   # noqa: E402

CUR = 0x46f200
UI = 0x46f1d8
ap = argparse.ArgumentParser()
ap.add_argument('--inst', type=int, default=9)
ap.add_argument('--wait', type=float, default=0.6)
ap.add_argument('keys')
a = ap.parse_args()
info = json.load(open(os.path.join(instmod.OUT, 'inst%d' % a.inst, 'inst.json')))
d = hd.Desktop('x')
d.name = info['desktop']
d.attach(info['pid'])
m = GuestMem(info['pid'])
m.locate(instmod.EXE[2])
print('start', struct.unpack('<ii', m.read(CUR, 8)), 'ui', m.u16(UI))
for k in a.keys.split():
    if k.startswith('WAIT'):
        time.sleep(int(k[4:]) / 1000.0)
        continue
    d.keys(k)
    time.sleep(a.wait)
    print(k, struct.unpack('<ii', m.read(CUR, 8)), 'ui', m.u16(UI))
