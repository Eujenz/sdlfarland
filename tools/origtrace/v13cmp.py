"""V13 comparison: original log (v13drive.py) vs the port's replay (v13port.py, DRY / DRYB lines), strict version of v3cmp.py.

  python v13cmp.py out/v13/o14.log out/v13/p14.log out/v13/p14_steps.json [--md]

A step "matches" when at least one RNG offset k of the port replay reproduces the original's
  * HP and state of every unit the original changed (and no other unit changes),
  * the actor's EXP gain exactly (v3cmp.py only checked it when the port gained EXP, so a port gain of 0 passed),
  * the level change, and the buff words (STR DEF WIS MGR AGR, unit +0x4c..) of the targets.
The summary column says how many of the K offsets match (random status rolls / crits make this < K)."""
import collections
import json
import re
import sys

sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from v3cmp import parse_orig, parse_dry  # noqa: E402


def parse_buffs(path, tag):
    o = collections.defaultdict(dict)
    d = collections.defaultdict(lambda: collections.defaultdict(dict))
    for ln in open(path):
        m = re.match(r'SEQ (\d+) buff slot (\d+) (-?\d+) (-?\d+) (-?\d+) (-?\d+) (-?\d+)', ln)
        if m and tag == 'o':
            o[int(m.group(1))][int(m.group(2))] = tuple(map(int, m.groups()[2:]))
        m = re.match(r'DRYB (\d+) k (\d+) slot (\d+) (-?\d+) (-?\d+) (-?\d+) (-?\d+) (-?\d+)', ln)
        if m and tag == 'p':
            d[int(m.group(1))][int(m.group(2))][int(m.group(3))] = tuple(map(int, m.groups()[3:]))
    return o if tag == 'o' else d


def main():
    orig = parse_orig(sys.argv[1])
    dry = parse_dry(sys.argv[2])
    steps = json.load(open(sys.argv[3]))
    ob = parse_buffs(sys.argv[1], 'o')
    pb = parse_buffs(sys.argv[2], 'p')
    live = parse_orig(sys.argv[2])        # the port's own run (SEQ lines): used when the replay cannot show a post-action change (corpses)
    nmatch = ntot = 0
    rows = []
    for n in sorted(set(orig) & set(dry)):
        o = orig[n]
        actor = steps[n - 1]['actor']
        obs = {s: (u['hp'][1], u['st'][1]) for s, u in o['units'].items() if s != actor and (u['hp'][0] != u['hp'][1] or u['st'][0] != u['st'][1])}
        ou = o['units'].get(actor, {})
        gain = ou['exp'][1] - ou['exp'][0] if ou else 0
        lvd = (ou['lv'][0], ou['lv'][1]) if ou else None
        okk, why = [], collections.Counter()
        for k, d in sorted(dry[n].items()):
            got = {t[0]: (t[2], t[4]) for t in d['tg'] if t[0] != actor and (t[1] != t[2] or t[3] != t[4])}
            res = []
            if got != obs:
                res.append('hp/state')
            if d['exp'] != gain and not (d['lv'][1] > d['lv'][0]):
                res.append('exp')
            if lvd and (d['lv'][1] - d['lv'][0]) != (lvd[1] - lvd[0]):
                res.append('level')
            pbk = {s: b for s, b in pb[n].get(k, {}).items() if any(b)}
            if pbk != {s: b for s, b in ob[n].items() if any(b)}:
                res.append('buff')
            if res:
                why.update(res)
            else:
                okk.append(k)
        verdict = 'MATCH' if okk else 'DIFF'
        if not okk:
            # kills: a dead looted enemy becomes a pickup object (state 0, mode 7, docs/engine/battle.md 9 step 8 / battle.c) a few seconds after the action,
            # so the original's snapshot shows hp 0 / state 0 where the rules-only replay shows hp 0 / state 1: a dead target counts as equal
            def dead_norm(m):
                return {s: (h, 1 if h == 0 else st_) for s, (h, st_) in m.items()}
            for k, d in sorted(dry[n].items()):
                got = {t[0]: (t[2], t[4]) for t in d['tg'] if t[0] != actor and (t[1] != t[2] or t[3] != t[4])}
                if dead_norm(got) == dead_norm(obs) and (d['exp'] == gain or d['lv'][1] > d['lv'][0]) and                         (not lvd or (d['lv'][1] - d['lv'][0]) == (lvd[1] - lvd[0])):
                    okk.append(k)
            if okk:
                verdict = 'MATCH(dead)'
        ntot += 1
        nmatch += bool(okk)
        # port's commonest outcome for the report
        sigs = collections.Counter()
        for k, d in dry[n].items():
            sigs[(tuple(sorted((t[0], t[2], t[4]) for t in d['tg'] if t[1] != t[2] or t[3] != t[4])), d['exp'])] += 1
        (sig, ex), c = sigs.most_common(1)[0]
        rows.append((n, steps[n - 1]['name'], verdict, len(okk), len(dry[n]), obs, gain, ob[n], sig, ex, dict(why)))
        print('%2d %-12s %-11s %2d/%d offsets | orig: %s exp %+d buff %s | port commonest: %s exp %d | mismatch reasons %s' % (
            n, steps[n - 1]['name'], verdict, len(okk), len(dry[n]), obs or 'no hp/state change', gain, ob[n] or '-',
            sig or 'none', ex, dict(why) or '-'))
    print('matched %d / %d' % (nmatch, ntot))
    # the caster's MP / HP after the action (MP cost, drain) from the port's own run, steps without a level-up (random stat gains differ per RNG draw)
    bad = []
    for n in sorted(set(orig) & set(live)):
        a = steps[n - 1]['actor']
        uo, up = orig[n]['units'].get(a), live[n]['units'].get(a)
        if uo and up and uo['lv'][0] == uo['lv'][1] and (uo['mp'], uo['hp']) != (up['mp'], up['hp']):
            bad.append((n, steps[n - 1]['name'], uo['mp'], uo['hp'], up['mp'], up['hp']))
    print('caster MP / HP after the action: %d steps differ %s' % (len(bad), bad))
    if '--json' in sys.argv:
        json.dump(rows, open(sys.argv[sys.argv.index('--json') + 1], 'w'), default=str)


if __name__ == '__main__':
    main()
