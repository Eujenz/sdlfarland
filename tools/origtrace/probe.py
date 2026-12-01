"""Attach to a served instance (serve.py) and print one sample / run a few key presses.
  python probe.py --inst 9 [--keys "F8 ESC"] [--shot]"""
import argparse
import json
import os
import sys
import time
import traceback

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hd                       # noqa: E402
import inst as instmod          # noqa: E402
from guestmem import GuestMem   # noqa: E402
from origstate import Reader    # noqa: E402

ap = argparse.ArgumentParser()
ap.add_argument('--inst', type=int, default=9)
ap.add_argument('--game', type=int, default=2)
ap.add_argument('--keys', default='')
ap.add_argument('--shot', action='store_true')
a = ap.parse_args()
d = os.path.join(instmod.OUT, 'inst%d' % a.inst)
info = json.load(open(os.path.join(d, 'inst.json')))
desk = hd.Desktop('x')
desk.name = info['desktop']
desk.attach(info['pid'])
if a.keys:
    desk.keys(a.keys)
    time.sleep(1)
m = GuestMem(info['pid'], writable=True)
print('locate', m.locate(instmod.EXE[a.game]))
r = Reader(m, a.game)
try:
    s = r.sample()
    s.pop('palr', None)
    print(json.dumps({k: v for k, v in s.items() if k not in ('units', 'palg')})[:600])
    for u in s['units']:
        print(u)
except Exception:
    traceback.print_exc()
if a.shot:
    capture = os.path.join(d, 'capture')
    before = set(os.listdir(capture))
    desk.key('C+F5')
    time.sleep(1)
    print(sorted(set(os.listdir(capture)) - before))
