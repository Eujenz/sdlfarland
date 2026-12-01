"""V5 comparison: original SEQ log (v3drive.py) vs the port's rules replay (DRY lines of FARLAND_TEST_SEQ_K) and real SEQ lines.

  python v3cmp.py out/v3/o_fs1.log out/v3/p_fs1.log [steps.json]

Because the original burns RNG values in the background (60+ calls per second in the idle loop) the poke and the damage roll are
a few dozen calls apart.  For every step the port replays the rules alone for every RNG offset k = 0..K; a step is "matched" when
at least one k reproduces the original's HP / state of every target and the actor's EXP gain / level change.  The summary also
prints the most common (= no-roll-event) outcome of the replay, i.e. the deterministic part of the formula."""
import collections
import json
import re
import sys


def parse_orig(path):
    st = collections.defaultdict(lambda: dict(units={}, rng=None, stats={}))
    for ln in open(path):
        m = re.match(r'SEQ (\d+) slot (\d+) id (\d+) hp (-?\d+)>(-?\d+) mp (-?\d+)>(-?\d+) exp (-?\d+)>(-?\d+) lv (\d+)>(\d+) st (\d+)>(\d+) xy (\d+),(\d+)>(\d+),(\d+)', ln)
        if m:
            n, slot = int(m.group(1)), int(m.group(2))
            v = list(map(int, m.groups()))
            st[n]['units'][slot] = dict(id=v[2], hp=(v[3], v[4]), mp=(v[5], v[6]), exp=(v[7], v[8]), lv=(v[9], v[10]), st=(v[11], v[12]))
            continue
        m = re.match(r'SEQ (\d+) rng (\d+) (\d+) (\d+)', ln)
        if m:
            st[int(m.group(1))]['rng'] = tuple(map(int, m.groups()[1:]))
            continue
        m = re.match(r'SEQ (\d+) stats slot (\d+) (.*)', ln)
        if m:
            st[int(m.group(1))]['stats'][int(m.group(2))] = m.group(3)
    return st


def parse_dry(path):
    dry = collections.defaultdict(dict)
    for ln in open(path):
        m = re.match(r'DRY (\d+) k (\d+) exp (-?\d+) lv (\d+)>(\d+) mhp (\d+)>(\d+) \|(.*)', ln)
        if not m:
            continue
        n, k = int(m.group(1)), int(m.group(2))
        tg = []
        for t in m.group(8).split():
            a = re.match(r'(\d+):(-?\d+)>(-?\d+):(\d+)>(\d+):(-?\d+)', t)
            tg.append(tuple(map(int, a.groups())))
        dry[n][k] = dict(exp=int(m.group(3)), lv=(int(m.group(4)), int(m.group(5))), mhp=(int(m.group(6)), int(m.group(7))), tg=tg)
    return dry


def main():
    orig = parse_orig(sys.argv[1])
    dry = parse_dry(sys.argv[2])
    steps = json.load(open(sys.argv[3])) if len(sys.argv) > 3 else None
    tot = ok = 0
    for n in sorted(set(orig) & set(dry)):
        o = orig[n]
        actor = steps[n - 1]['actor'] if steps else None
        # observed: per slot hp after / state after; actor exp gain / level
        obs_hp = {s: (u['hp'][0], u['hp'][1], u['st'][1]) for s, u in o['units'].items()}
        obs_exp = o['units'].get(actor, {}).get('exp', (0, 0))
        obs_lv = o['units'].get(actor, {}).get('lv', (0, 0))
        gain = obs_exp[1] - obs_exp[0]
        matches = []
        sigs = collections.Counter()
        for k, d in sorted(dry[n].items()):
            sig = tuple(sorted((t[0], t[2], t[4]) for t in d['tg'] if t[1] != t[2] or t[3] != t[4]))
            sigs[(sig, d['exp'], d['lv'][1])] += 1
            good = True
            for t in d['tg']:
                s, hb, ha, sb, sa, v = t
                if (hb != ha or sb != sa):
                    if s not in obs_hp or obs_hp[s][1] != ha or obs_hp[s][2] != sa:
                        good = False
                elif s in obs_hp and obs_hp[s][0] != obs_hp[s][1]:
                    good = False
            tslots = {t[0] for t in d['tg']}
            for s, (hb, ha, sa) in obs_hp.items():
                if s != actor and s not in tslots and hb != ha:
                    good = False
            if d['exp'] > 0 and gain != d['exp'] and not (d['lv'][1] > d['lv'][0]):
                good = False
            if d['lv'][1] != (obs_lv[1] if obs_lv != (0, 0) else d['lv'][0]):
                good = False
            if good:
                matches.append(k)
        (topkey, cnt), = sigs.most_common(1)
        top = topkey[0]
        name = steps[n - 1]['name'] if steps else str(n)
        tot += 1
        if matches:
            ok += 1
        hit = ' '.join('%d:%d>%d' % (s, hb, ha) for s, (hb, ha, sa) in sorted(obs_hp.items()) if s != actor)
        print('%2d %-14s orig: %s | actor exp %+d lv %d>%d | replay k-matches %s (%d of %d offsets give the commonest outcome %s exp %d)' % (
            n, name, hit or 'no hp change', gain, obs_lv[0], obs_lv[1], matches[:6] if matches else 'NONE', cnt, len(dry[n]),
            [(a, c) for (a, b, c) in top][:3], topkey[1]))
    print('matched %d / %d steps' % (ok, tot))


if __name__ == '__main__':
    main()
