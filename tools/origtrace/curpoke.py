"""Emulate "mouse over tile (x, y)" on a served instance: write the battle tile cursor 0x46f200/0x46f204 (FS2) and press keys.
   python curpoke.py --inst 9 22 36 ENTER"""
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

ap = argparse.ArgumentParser()
ap.add_argument('--inst', type=int, default=9)
ap.add_argument('x', type=int)
ap.add_argument('y', type=int)
ap.add_argument('keys', nargs='?', default='')
a = ap.parse_args()
info = json.load(open(os.path.join(instmod.OUT, 'inst%d' % a.inst, 'inst.json')))
d = hd.Desktop('x')
d.name = info['desktop']
d.attach(info['pid'])
m = GuestMem(info['pid'], writable=True)
m.locate(instmod.EXE[2])
m.write(0x46f200, struct.pack('<ii', a.x, a.y))
print('cursor now', struct.unpack('<ii', m.read(0x46f200, 8)), 'ui', m.u16(0x46f1d8))
if a.keys:
    d.keys(a.keys)
    time.sleep(1.2)
    print('after keys: cursor', struct.unpack('<ii', m.read(0x46f200, 8)), 'ui', m.u16(0x46f1d8))
