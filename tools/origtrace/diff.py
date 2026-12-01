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
            if not cur and out and out[-1][0][:2] == k and r['t'] - out[-1][1]['t'] < 3000:
                cur = out.pop()                      # the same page seen again after a transient gap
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
    """('player', ev, turn): LAST record of the first contiguous player-phase stretch of that turn (sprites exist by then);
    ('enemy-end', ev, turn): last record of the enemy phase before that player phase."""
    out, seen = [], set()
    stretch = None          # [key, last_record, first_t]
    prev_enemy = None
    def close():
        nonlocal stretch
        if stretch and stretch[0] not in seen:
            seen.add(stretch[0])
            out.append((stretch[0], stretch[1], stretch[2]))
            if prev_enemy is not None:
                out.append((('enemy-end', stretch[0][1], stretch[0][2]), prev_enemy, prev_enemy['t']))
        stretch = None
    for r in tr:
        if r.get('mode') != 'battle':
            close()
            continue
        ph = r.get('phase')
        if ph == 'player' and r.get('ui') == 0 and r['units']:
            k = ('player', r['ev'], r['turn'])
            if stretch and stretch[0] == k:
                stretch[1] = r
            else:
                close()
                stretch = [k, r, r['t']]
        else:
            if stretch:
                close()
            if ph in ('enemy', 'act'):          # 'busy' = the round reset after the last enemy; the port has no such phase
                prev_enemy = r
    close()
    return out


def umap(r):
    cnt = collections.Counter()
    m = {}
    for u in sorted(r.get('units', []), key=lambda u: (u['id'], u['slot'])):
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
        if a.get('race') == 68 or b.get('race') == 68:
            pass                  # script sprites: the original's sprite rows are not comparable (script slot APDs)
        elif a.get('apd') and b.get('apd') and a['apd'] != b['apd']:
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
            ov, pv = o.get(f), p.get(f)
            if f == 'label':                       # V1 injection re-points `restart` to `begin` (mkinject.py): same code
                if 'restart' in (ov, pv):
                    continue
            if f == 'bgm':
                ov, pv = max(ov or 0, 0), max(pv or 0, 0)  # injected save has BGM 0: the original reports -1 (none)
            if f == 'phase' and {ov, pv} == {'enemy', 'act'}:
                continue                           # end of an enemy phase: both mean "enemy side acting"
            if ov != pv:
                d.append('%s %r!=%r' % (f, ov, pv))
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


def enemy_actions(tr):
    """{(ev, turn): [action strings in order]} for every enemy phase: tile moves (first tile -> last tile per unit run)
    and HP changes, so the ORDER in which enemy units act and what they do can be compared."""
    res = {}
    cur = None
    last = {}
    for r in tr:
        if r.get('mode') != 'battle':
            cur = None
            continue
        ph = r.get('phase')
        if ph in ('enemy', 'act'):
            if cur is None:
                cur = res.setdefault((r['ev'], r['turn'] + 1), [])
                last = {k: (u['x'], u['y'], u['hp']) for k, u in umap(r).items()}
            for k, u in umap(r).items():
                x, y, hp = u['x'], u['y'], u['hp']
                px, py, php = last.get(k, (x, y, hp))
                nm = '%d#%d' % k if k[1] > 1 else str(k[0])
                if (x, y) != (px, py):
                    # one move entry per unit and phase: first tile -> last tile (the port logs path segments separately)
                    idx = next((i for i in range(len(cur) - 1, -1, -1) if cur[i].startswith('move %s ' % nm)), None)
                    if idx is not None:
                        a = cur[idx].split(' ')[2].split(',')
                        cur[idx] = 'move %s %s,%s -> %d,%d' % (nm, a[0], a[1], x, y)
                    else:
                        cur.append('move %s %d,%d -> %d,%d' % (nm, px, py, x, y))
                if hp != php:
                    cur.append('hp %s %d -> %d' % (nm, php, hp))
                last[k] = (x, y, hp)
        elif ph == 'player':
            cur = None
    return res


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
    ao, ap_ = enemy_actions(to), enemy_actions(tp)
    out.append('== ENEMY PHASE ACTIONS (order of acting units, moves, hp changes)')
    for k in sorted(set(ao) | set(ap_)):
        # moves are compared in order; hp changes as a sorted list (the original books a unit's tile at the end of its
        # whole action, the port at the end of the walk, so a hit can land before / after the next move line)
        a, b = ao.get(k, []), ap_.get(k, [])
        a = [x for x in a if x.startswith('move')] + sorted(x for x in a if x.startswith('hp'))
        b = [x for x in b if x.startswith('move')] + sorted(x for x in b if x.startswith('hp'))
        if a == b:
            out.append('-- ev%d turn %d: identical (%d actions)' % (k[0], k[1], len(a)))
            continue
        # same moves and the same units hit (only the damage numbers differ) = damage RNG, not a behaviour difference
        def shape(l):
            return [(' '.join(x.split(' ')[:2]) if x.startswith('hp') else x) for x in l]
        if sorted(shape(a)) == sorted(shape(b)):
            out.append('-- ev%d turn %d: same moves, same units hit; hp values differ (%d actions) [damage RNG]' % (k[0], k[1], len(a)))
            continue
        cat['enemy-actions'] += 1
        out.append('-- ev%d turn %d: DIFFERENT (orig %d actions, port %d)' % (k[0], k[1], len(a), len(b)))
        for l in difflib.unified_diff(a, b, 'orig', 'port', lineterm='', n=0):
            if not l.startswith(('---', '+++', '@@')):
                out.append('     ' + l)
    out.append('== summary by category: ' + ', '.join('%s=%d' % kv for kv in cat.most_common()))
    sys.stdout.reconfigure(encoding='utf-8')
    print('\n'.join(out))


if __name__ == '__main__':
    main()
