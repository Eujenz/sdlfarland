"""Compare an original trace with a port trace (JSONL, schema = docs/state-trace.md) by SCENE, not by time.

  python diff.py orig.jsonl port.jsonl [--pat] [--all] [--max-scenes N]

Scenes are keyed by (event, dialogue page text, k-th occurrence) while a SAY waits for its click (the snapshot is the last
sample of the page), plus battle snapshots keyed by (event, turn): 'player phase reached' and 'end of the enemy phase'
(per-unit final tile / HP).  Pages are aligned with difflib, so a missing or extra page does not shift the rest.
Per scene it reports unit missing/extra, tile, facing, state, hp/mp/level/exp, visibility, animation (and optionally
pattern), face id, BGM, script variables, gold, camera and map."""
import argparse
import collections
import difflib
import json
import sys

CAM_TOL = 24       # camera px (the original pans in 1 px steps on its own clock)
PX_TOL = 6         # sprite screen position tolerance when the tiles agree


def load(path):
    out = []
    with open(path, encoding='utf-8') as f:
        for line in f:
            line = line.strip()
            if line:
                try:
                    out.append(json.loads(line))
                except ValueError:
                    pass
    return out


def txt(s):
    return s.encode('latin1', 'replace').decode('big5', 'replace') if s else ''


def norm(s):
    return ''.join(s.split())


def scenes(tr):
    """-> list of (key, snapshot, first_t) in trace order."""
    out = []
    occ = collections.Counter()
    cur = None
    for r in tr:
        say = r.get('say')
        if r.get('mode') == 'script' and say:
            k = (r['ev'], norm(say))
            if cur and cur[0][:2] == k:
                cur[1] = r
                continue
            if cur:
                out.append(cur)
            occ[k] += 1
            cur = [k + (occ[k],), r, r['t']]
        else:
            if cur:
                out.append(cur)
                cur = None
    if cur:
        out.append(cur)
    return [(tuple(c[0]), c[1], c[2]) for c in out]


def battle_snaps(tr):
    """('player', ev, turn) first stable player-phase record; ('enemy-end', ev, turn) last record before the next player phase."""
    out, seen = [], set()
    prev = None
    for r in tr:
        if r.get('mode') != 'battle':
            prev = None
            continue
        ph = r.get('phase')
        if ph == 'player' and r.get('ui') == 0 and r['units']:
            k = ('player', r['ev'], r['turn'])
            if k not in seen:
                seen.add(k)
                out.append((k, r, r['t']))
                if prev is not None and prev.get('phase') in ('enemy', 'act', 'busy'):
                    out.append((('enemy-end', prev['ev'], r['turn']), prev, prev['t']))
        prev = r
    return out


def umap(r):
    cnt = collections.Counter()
    m = {}
    for u in sorted(r['units'], key=lambda u: (u['id'], u['slot'])):
        cnt[u['id']] += 1
        m[(u['id'], cnt[u['id']])] = u
    return m


UFIELDS = [('x', 'x'), ('y', 'y'), ('f', 'facing'), ('st', 'state'), ('hp', 'hp'), ('mhp', 'maxhp'), ('mp', 'mp'),
           ('lv', 'level'), ('exp', 'exp'), ('vis', 'visible'), ('race', 'race'), ('md', 'team/mode')]


def cmp_units(o, p, opts, diffs, cat):
    mo, mp_ = umap(o), umap(p)
    for k in sorted(set(mo) | set(mp_)):
        uid = '%d#%d' % k if k[1] > 1 else str(k[0])
        if k not in mp_:
            diffs.append('unit %s missing in port (orig %s@%d,%d)' % (uid, mo[k].get('aname', ''), mo[k]['x'], mo[k]['y']))
            cat['unit-missing'] += 1
            continue
        if k not in mo:
            diffs.append('unit %s extra in port (@%d,%d)' % (uid, mp_[k]['x'], mp_[k]['y']))
            cat['unit-extra'] += 1
            continue
        a, b = mo[k], mp_[k]
        bits = []
        for f, name in UFIELDS:
            if a.get('race') == 68 and f in ('hp', 'mhp', 'mp', 'lv', 'exp', 'md', 'st'):
                continue          # script sprites (race 68) carry no stats; the original leaves junk there
            if a.get(f) != b.get(f):
                bits.append('%s %s!=%s' % (name, a.get(f), b.get(f)))
                cat['u.' + name] += 1
        if a.get('apd') and b.get('apd') and a['apd'] != b['apd']:
            bits.append('sprite %s!=%s' % (a['apd'], b['apd']))
            cat['u.sprite'] += 1
        elif 'anim' in a and 'anim' in b:
            if a['anim'] != b['anim']:
                bits.append('anim %s!=%s%s' % (a['anim'], b['anim'], ' (%s)' % b['aname'] if b.get('aname') else ''))
                cat['u.anim'] += 1
            elif opts.pat and a['pat'] != b['pat']:
                bits.append('pat %s!=%s' % (a['pat'], b['pat']))
                cat['u.pat'] += 1
            if a.get('flip') != b.get('flip'):
                bits.append('flip %s!=%s' % (a.get('flip'), b.get('flip')))
                cat['u.flip'] += 1
            if a['x'] == b['x'] and a['y'] == b['y'] and (abs(a.get('sx', 0) - b.get('sx', 0)) > PX_TOL
                                                          or abs(a.get('sy', 0) - b.get('sy', 0)) > PX_TOL):
                bits.append('px (%s,%s)!=(%s,%s)' % (a.get('sx'), a.get('sy'), b.get('sx'), b.get('sy')))
                cat['u.px'] += 1
        elif ('anim' in a) != ('anim' in b):
            bits.append('sprite %s in orig / %s in port' % ('present' if 'anim' in a else 'none',
                                                          'present' if 'anim' in b else 'none'))
            cat['u.sprite'] += 1
        if bits:
            diffs.append('unit %s: ' % uid + ', '.join(bits))


def cmp_snap(o, p, opts, cat):
    d = []
    for f in ('mode', 'label', 'face', 'bgm', 'gold', 'map', 'phase'):
        if f in o or f in p:
            if o.get(f) != p.get(f):
                d.append('%s %r!=%r' % (f, o.get(f), p.get(f)))
                cat[f] += 1
    if o.get('vars') != p.get('vars') and o.get('vars') and p.get('vars'):
        dv = ['%s:%s!=%s' % (chr(97 + i), a, b) for i, (a, b) in enumerate(zip(o['vars'], p['vars'])) if a != b]
        d.append('vars ' + ' '.join(dv))
        cat['vars'] += 1
    if o.get('cam') and p.get('cam') and (abs(o['cam'][0] - p['cam'][0]) > CAM_TOL or abs(o['cam'][1] - p['cam'][1]) > CAM_TOL):
        d.append('cam %s!=%s' % (o['cam'], p['cam']))
        cat['cam'] += 1
    cmp_units(o, p, opts, d, cat)
    return d


def enemy_summary(o, p):
    """what the enemy phase did: final tile / hp of every non-party unit that is in both traces' end snapshot."""
    return []


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('orig')
    ap.add_argument('port')
    ap.add_argument('--pat', action='store_true', help='also compare the animation pattern index (loops: noisy)')
    ap.add_argument('--all', action='store_true', help='list scenes without differences too')
    ap.add_argument('--max-scenes', type=int, default=0)
    opts = ap.parse_args()
    to, tp = load(opts.orig), load(opts.port)
    cat = collections.Counter()
    out = []
    for title, fo, fp in (('STORY PAGES', scenes, scenes), ('BATTLE', battle_snaps, battle_snaps)):
        so, sp = fo(to), fp(tp)
        ko, kp = [s[0] for s in so], [s[0] for s in sp]
        sm = difflib.SequenceMatcher(None, ko, kp, autojunk=False)
        out.append('== %s: %d in original, %d in port' % (title, len(so), len(sp)))
        nscene = ndiff = 0
        for tag, i1, i2, j1, j2 in sm.get_opcodes():
            if tag == 'equal':
                for i, j in zip(range(i1, i2), range(j1, j2)):
                    nscene += 1
                    d = cmp_snap(so[i][1], sp[j][1], opts, cat)
                    if d or opts.all:
                        ndiff += bool(d)
                        k = so[i][0]
                        label = '%s ev%s' % (k[0] if title == 'BATTLE' else 'page', k[1] if title == 'BATTLE' else k[0])
                        if title == 'STORY PAGES':
                            r = so[i][1]
                            label = 'ev%d %s pc%s face%s "%s" (orig t=%.1fs, port t=%.1fs)' % (
                                r['ev'], r.get('label'), r.get('pc'), r.get('face'), txt(r['say'].split('\n')[0])[:24],
                                so[i][2] / 1000., sp[j][2] / 1000.)
                        else:
                            label = '%s ev%d turn %d (orig t=%.1fs, port t=%.1fs)' % (k[0], k[1], k[2], so[i][2] / 1000., sp[j][2] / 1000.)
                        out.append('-- ' + label + (' : identical' if not d else ''))
                        out.extend('     ' + x for x in d)
            else:
                for i in range(i1, i2):
                    k = so[i][0]
                    out.append('-- ONLY IN ORIGINAL: %s' % (('ev%s "%s" #%s' % (k[0], txt(so[i][1]['say'])[:30], k[2]))
                                                           if title != 'BATTLE' else str(k)))
                    cat['page-missing-in-port'] += 1
                for j in range(j1, j2):
                    k = sp[j][0]
                    out.append('-- ONLY IN PORT: %s' % (('ev%s "%s" #%s' % (k[0], txt(sp[j][1]['say'])[:30], k[2]))
                                                       if title != 'BATTLE' else str(k)))
                    cat['page-extra-in-port'] += 1
        out.append('   %d scenes compared, %d with differences' % (nscene, ndiff))
    out.append('== summary by category: ' + ', '.join('%s=%d' % kv for kv in cat.most_common()))
    sys.stdout.reconfigure(encoding='utf-8')
    print('\n'.join(out))


if __name__ == '__main__':
    main()
