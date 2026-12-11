#!/usr/bin/env python3
"""V37: which sprite patterns (poses, effect frames) each side shows in a step, ignoring where and when: a pattern one side shows for at
least MIN frames that the other side never draws in the same sprite group is listed. Up to the EXP box (W 160 300); off-screen sprites
(the port records draws outside the 640 x 480 screen, the original does not) and the text / number / hit-mark / shadow / cursor sprites
are left out, and so are groups only one side shows on the screen at all (the harness parks the unused units at different places).
Sprite names: the original names a sprite by every APD of its signature (CHAR_02A|CHAR_06A|...); a port name counts for the
original group that contains it.

  python tools/dlcap/posecmp.py out/dl/<batch> [MIN]
  python tools/dlcap/posecmp.py tests/golden/fs1_ev07_turn.dl.gz out/dl/keep/fs1_ev07_turn.dl [MIN]   # two whole scenes (dl_check.py --keep)"""
import collections
import gzip
import json
import os
import re
import sys

SKIP = ('SYSTEM', 'NUMBER', 'HITMARK', 'SHADOW', 'CURSOR')


def acting(name):
    """an action sprite: a unit's attack / cast sheet (CHAR_nnB / CHAR_nnE) or an effect (not a unit, not the UI)"""
    for n in name.split('|'):
        if re.match(r'CHAR_\d+[BE]$', n) or not (n.startswith('CHAR_') or any(s in n for s in SKIP)):
            return True
    return False


def load(path, whole=False):
    """group name -> Counter(pattern -> frames shown), from the first frame with an action sprite (the idle frames before it depend on
    when the recording started) up to the EXP box; whole: every frame of a scene (golden .dl / .dl.gz, enemy phases)"""
    c = collections.defaultdict(collections.Counter)
    pend = []
    started = whole
    fh = gzip.open(path, 'rt', encoding='utf-8', errors='replace') if path.endswith('.gz') else open(path, encoding='utf-8', errors='replace')
    for ln in fh:
        if ln.startswith('W 160 300 ') and not whole:
            break
        if ln.startswith('S '):
            v = ln.split()
            x, y = int(v[4]), int(v[5])
            if -64 <= x <= 704 and -64 <= y <= 544:
                pend.append((v[2], int(v[3])))
        elif ln.startswith('F '):
            started = started or any(acting(n) for n, _ in pend)
            if started:
                for n, p in set(pend):
                    c[n][p] += 1
            pend = []
    return c


def step_diffs(d, k, mn=3):
    """list of (group, [(pattern, frames)] only in the original, [(pattern, frames)] only in the port) for step k of batch dir d"""
    fo, fp = os.path.join(d, 'b%d.dl' % k), os.path.join(d, 'b%d_port.dl' % k)
    if not (os.path.exists(fo) and os.path.exists(fp)):
        return []
    return diffs(load(fo), load(fp), mn)


def diffs(o, pl, mn):
    p = collections.defaultdict(collections.Counter)
    for n, cnt in pl.items():
        p[next((g for g in o if n in g.split('|')), n)].update(cnt)
    out = []
    for g in sorted(set(o) | set(p)):
        if any(s in g for s in SKIP):
            continue
        og, pg = o.get(g, {}), p.get(g, {})
        if not og or not pg:
            continue   # a group only one side shows on the screen: a unit parked elsewhere by the harness (unitsweep 'offmap' / 'newpos')
        oo = sorted((x, n) for x, n in og.items() if n >= mn and x not in pg)
        pp = sorted((x, n) for x, n in pg.items() if n >= mn and x not in og)
        if oo or pp:
            out.append((g, oo, pp))
    return out


def main():
    if len(sys.argv) > 2 and os.path.isfile(sys.argv[1]):   # two whole scenes: original (golden) and port
        mn = int(sys.argv[3]) if len(sys.argv) > 3 else 20
        df = diffs(load(sys.argv[1], True), load(sys.argv[2], True), mn)
        for g, a, b in df:
            print('%s orig-only %s port-only %s' % (g[:40], a[:8], b[:8]))
        print('%d groups with pose differences' % len(df))
        return
    d = sys.argv[1]
    mn = int(sys.argv[2]) if len(sys.argv) > 2 else 3
    steps = json.load(open(os.path.join(d, '_steps.json')))
    nd = 0
    for k in range(1, len(steps) + 1):
        df = step_diffs(d, k, mn)
        if df:
            nd += 1
            print('step %2d %-18s %s' % (k, steps[k - 1]['name'], ' | '.join('%s orig-only %s port-only %s' % (g[:28], a[:8], b[:8]) for g, a, b in df)))
    print('%d steps with pose differences' % nd)


if __name__ == '__main__':
    main()
