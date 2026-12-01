"""V2 damage probe (FS2 event 3 second battle, served instance loaded from the port-written save): Eru (slot 1) walks to (22,35)
and hits Sala (slot 12, (22,36)) once.  The tile cursor words 0x46f200/4 are WRITTEN (the original ignores the arrows after
the first command; this stands in for the mouse pointer), the keys are real.

  python v2dmg.py --inst 9            weapon as saved (item 10)
  python v2dmg.py --inst 9 --weapon 16   POKE: Eru's weapon word (+0x14 of slot 1) := 16 first (item 16, price 1800 = the gold
                                         the autoplay save still holds)
Prints Sala's HP before / after and Eru's EXP.  Observed 2026-12-01: item 10 -> 64 -> 63 (EXP 605 -> 606); item 16 -> 64 -> 14."""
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
ap.add_argument('--weapon', type=int)
a = ap.parse_args()
info = json.load(open(os.path.join(instmod.OUT, 'inst%d' % a.inst, 'inst.json')))
d = hd.Desktop('x')
d.name = info['desktop']
d.attach(info['pid'])
m = GuestMem(info['pid'], writable=True)
m.locate(instmod.EXE[2])
ERU, SALA = 0x477360 + 0x7c * 1, 0x477360 + 0x7c * 12
if a.weapon is not None:
    m.write(ERU + 0x14, struct.pack('<H', a.weapon))
    print('POKE Eru weapon := %d' % a.weapon)


def cur(x, y):
    m.write(0x46f200, struct.pack('<ii', x, y))


def hp():
    return struct.unpack('<h', m.read(SALA + 0x26, 2))[0]


print('Sala hp', hp(), 'Eru exp', struct.unpack('<h', m.read(ERU + 0x2c, 2))[0])
cur(22, 32)
d.keys('ENTER')
time.sleep(1.0)
cur(22, 35)
d.keys('ENTER')
time.sleep(1.2)
cur(22, 36)
d.keys('ENTER')
time.sleep(6)
print('Sala hp after', hp(), 'Eru exp', struct.unpack('<h', m.read(ERU + 0x2c, 2))[0])
