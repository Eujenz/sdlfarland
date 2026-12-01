"""ad hoc probe of a served instance:  python v3probe.py INST GAME [cmd ...]
cmds: state | rng | keys:<KEYS> | cur:x,y | wait:sec | poke:<slot>:<off>:<val>[:fmt] | restore | shot"""
import sys
import time
import os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from v3lib import Orig  # noqa: E402

inst, game = int(sys.argv[1]), int(sys.argv[2])
o = Orig(inst, game)
for c in sys.argv[3:]:
    if c == 'state':
        s = o.r.sample()
        print({k: s[k] for k in s if k not in ('units', 'vars', 'palr', 'palg', 'pal', 'town')})
        print('ui', o.ui(), 'rng', o.rng_get(), 'cur', o.m.read(o.a['cur'], 8).hex())
    elif c == 'rng':
        print('rng', o.rng_get())
    elif c.startswith('keys:'):
        o.keys(c[5:])
    elif c.startswith('cur:'):
        x, y = map(int, c[4:].split(','))
        o.cursor(x, y)
    elif c.startswith('wait:'):
        time.sleep(float(c[5:]))
    elif c == 'restore':
        o.restore()
    elif c == 'snap':
        for k, v in o.snap().items():
            print(k, v)
    elif c == 'shot':
        cap = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'out', 'origtrace', 'inst%d' % inst, 'capture')
        before = set(os.listdir(cap))
        o.d.key('C+F5')
        time.sleep(1.0)
        new = sorted(set(os.listdir(cap)) - before)
        print('shot', os.path.abspath(os.path.join(cap, new[-1])) if new else None)
