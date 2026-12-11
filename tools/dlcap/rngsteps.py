#!/usr/bin/env python3
"""How many RNG calls (rules.c rng(), the exe's 0x445218 Wichmann-Hill) each side made during a step: from the plan's start words to the original's
words after the cast (plan 'rng_after') and to the port's final SEQ rng line."""
import sys, os, glob, re, json
def step(x, y, z):
    x = 171 * (x % 177) - 2 * (x // 177); x += 30269 if x < 0 else 0
    y = 172 * (y % 176) - 35 * (y // 176); y += 30307 if y < 0 else 0
    z = 170 * (z % 178) - 63 * (z // 178); z += 30323 if z < 0 else 0
    return x, y, z
def count(a, b, lim=20000):
    a, b = tuple(a), tuple(b)
    for n in range(lim):
        if a == b:
            return n
        a = step(*a)
    return None
d = sys.argv[1]
for f in sorted(glob.glob(os.path.join(d, 'b*_plan.json')), key=lambda s: int(re.findall(r'b(\d+)_plan', s)[0])):
    k = int(re.findall(r'b(\d+)_plan', f)[0])
    pl = json.load(open(f))
    lg = os.path.join(d, 'b%d_port_seq.log' % k)
    pr = None
    if os.path.exists(lg):
        for l in open(lg):
            m = re.match(r'SEQ \d+ rng (\d+) (\d+) (\d+)', l)
            if m:
                pr = tuple(map(int, m.groups()))
    o = count(pl['rng'], pl['rng_after']) if pl.get('rng_after') else None
    p = count(pl['rng'], pr) if pr else None
    print('step %2d id %2d  orig %s  port %s%s' % (k, pl['id'], o, p, '' if o == p else '   <<'))
