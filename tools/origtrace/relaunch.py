"""Relaunch FS2 on a served instance whose game exited to the Win95 desktop and load slot N (default 30).
   python relaunch.py --inst 9 [--slot 30]"""
import argparse
import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hd                       # noqa: E402
import inst as instmod          # noqa: E402

ap = argparse.ArgumentParser()
ap.add_argument('--inst', type=int, default=9)
ap.add_argument('--slot', type=int, default=30)
a = ap.parse_args()
info = json.load(open(os.path.join(instmod.OUT, 'inst%d' % a.inst, 'inst.json')))
d = hd.Desktop('x')
d.name = info['desktop']
d.attach(info['pid'])
d.keys('HOME DOWN DOWN DOWN ENTER')
time.sleep(8)
d.keys('ENTER')
time.sleep(20)
d.keys('HOME ' + 'DOWN ' * a.slot + 'A+D')
time.sleep(5)
print('relaunched')
