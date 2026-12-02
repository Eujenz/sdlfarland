#!/usr/bin/env python3
"""V2: list every beatNN / afterNN / battleNN / complete / gameover label of every FS1 + FS2 event script, with the stage unit
NN that the hook is about (race, side, state, mode in the STAGE files the event loads).  A hook whose unit is a PARTY slot
(id 1..9) is a candidate "defeat continues the story" rule.   python scan_defeat_hooks.py [gamedata dir]"""
import os
import re
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
BASE = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")), 'gamedata')


def dump(path):
    return subprocess.run([sys.executable, os.path.join(HERE, 'parse_event.py'), path, '--text'], capture_output=True,
                          text=True, encoding='utf-8', errors='replace').stdout.replace('\r', '').split('\n')


def stage(game, n):
    p = os.path.join(BASE, game, 'DATA', 'STAGE%03d.DAT' % n)
    if not os.path.exists(p):
        return {}
    d = open(p, 'rb').read()
    out = {}
    for i in range(0, len(d) - 27, 28):
        w = struct.unpack_from('<14H', d, i)
        out.setdefault(w[0], []).append(dict(race=w[1], lv=w[2], side=w[3], st=w[8], mode=w[9]))
    return out


for game in ('FS', 'FS2'):
    d = os.path.join(BASE, game, 'DATA')
    for f in sorted(os.listdir(d)):
        m = re.match(r'event(\d+)\.dat$', f, re.I)
        if not m:
            continue
        lines = dump(os.path.join(d, f))
        loads = sorted({int(x.group(1)) for l in lines for x in [re.search(r'LOAD_UNITS\s+(\d+)', l)] if x})
        stages = {n: stage(game, n) for n in loads}
        labels = [l[:-1] for l in lines if re.match(r'^[A-Za-z0-9_.!]+:$', l)]
        hooks = [l for l in labels if re.match(r'(beat|after|battle)\d', l, re.I) or l.lower() in ('complete', 'gameover')]
        if not hooks:
            continue
        print('%s event %s  LOAD_UNITS %s' % (game, m.group(1), loads))
        for h in hooks:
            mm = re.match(r'(beat|after|battle)(\d+)', h, re.I)
            info = ''
            if mm:
                uid = int(mm.group(2))
                parts = []
                for n, st in stages.items():
                    for u in st.get(uid, []):
                        parts.append('stage%d race%d side%d st%d md%d' % (n, u['race'], u['side'], u['st'], u['mode']))
                info = '  unit %d: %s' % (uid, '; '.join(parts) or 'not in any loaded stage')
            print('   %-12s%s' % (h, info))
