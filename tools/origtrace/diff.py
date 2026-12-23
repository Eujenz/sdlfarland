"""Compare an original trace with a port trace (JSONL, schema = docs/testing/state-trace.md) by SCENE, not by time.

  python diff.py orig.jsonl port.jsonl [--pat] [--all] [--max-scenes N]

Scenes are keyed by (event, dialogue page text, k-th occurrence) while a SAY waits for its click (the snapshot is the last
sample of the page), plus battle snapshots keyed by (event, turn): 'player phase reached' and 'end of the enemy phase'
(per-unit final tile / HP).  Pages are aligned with difflib, so a missing or extra page does not shift the rest.
Per scene it reports unit missing/extra, tile, facing, state, hp/mp/level/exp, visibility, animation by name (and
optionally pattern), face id, BGM, script variables, gold, camera, map and (FS2) the palette grade per class.
Further sections: TOWN visits (FS2 town map state), TIMING (evt = ms since the event file started: page-to-page time
deltas), BGM timeline (change times per event), PALETTE excursions (fades / grades / flashes with their start time),
BATTLE ACTIONS (selected unit, actor / action / targets per turn).  Tolerances: --tol-ms (timing), PAL_TOL (grade %)."""
import argparse
import collections
import difflib
import json
import sys

CAM_TOL = 24       # camera px (the original pans in 1 px steps on its own clock)
PX_TOL = 6         # sprite screen position tolerance when the tiles agree
PAL_TOL = 15       # palette grade tolerance in percent points (the two sides compute the grade differently)
PAL_CLASSES = ('ui 10-1f', 'map 20-8f', 'chars 90-cf', 'units d0-ef')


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


def norm_turns(tr):
    """--turn-norm: make `turn` relative to the first sample of each battle (a port battle that starts after loading a hub save carries
    the stale turn counter of the previous battle; compared raw, none of its battle snapshots would align)."""
    base, inb = 0, False
    for r in tr:
        if r.get('mode') == 'battle' and 'turn' in r:
            if not inb:
                base, inb = r['turn'], True
            r['turn'] = r['turn'] - base
        elif r.get('mode') != 'battle':
            inb = False
    return tr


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
            cur = [k + (occ[k],), r, r['t'], r.get('evt')]
        else:
            if cur:
                out.append(cur)
                cur = None
    if cur:
        out.append(cur)
    return [(tuple(c[0]), c[1], c[2], c[3] if len(c) > 3 else None) for c in out]


def battle_snaps(tr):
    """('player', ev, turn): LAST record of the first contiguous player-phase stretch of that turn (sprites exist by then);
    ('enemy-end', ev, turn): last record of the enemy phase before that player phase."""
    out, seen = [], set()
    stretch = None          # [key, last_record, first_t]
    prev_enemy = None
    best = {}                # key -> index in `out` and the stretch length: a transient player-phase flash at the start of the
                             # battle script (before the HP/MP refill of PLAYER_PHASE settles) must not hide the real one
    def close():
        nonlocal stretch
        if stretch:
            length = stretch[1]['t'] - stretch[2]
            if stretch[0] not in seen:
                seen.add(stretch[0])
                best[stretch[0]] = (len(out), length)
                out.append((stretch[0], stretch[1], stretch[2], stretch[3]))
                if prev_enemy is not None:
                    out.append((('enemy-end', stretch[0][1], stretch[0][2]), prev_enemy, prev_enemy['t'], prev_enemy.get('evt')))
            elif length > best[stretch[0]][1] + 1000:
                i = best[stretch[0]][0]
                out[i] = (stretch[0], stretch[1], stretch[2], stretch[3])
                best[stretch[0]] = (i, length)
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
                stretch = [k, r, r['t'], r.get('evt')]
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


def script_sprite(a, b=None):
    """Script-created sprite (SPAWN_SPRITE / effects): port race 68; the FS2 original gives them race 7 with exp -100."""
    return any(u and (u.get('race') == 68 or (u.get('race') == 7 and u.get('exp') == -100 and u.get('md') == 1)) for u in (a, b))


def cmp_units(o, p, opts, diffs, cat):
    mo, mp_ = umap(o), umap(p)
    for k in sorted(set(mo) | set(mp_)):
        uid = '%d#%d' % k if k[1] > 1 else str(k[0])
        if k not in mp_:
            if script_sprite(mo[k]):         # the port keeps some script / effect sprites outside the unit table
                diffs.append('script sprite %s missing in port (orig %s@%d,%d)' % (uid, mo[k].get('aname', ''), mo[k]['x'], mo[k]['y']))
                cat['script-sprite-missing'] += 1
                continue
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
            if script_sprite(a, b) and f in ('hp', 'mhp', 'mp', 'lv', 'exp', 'md', 'st', 'race'):
                continue          # script sprites (race 68; FS2 original: race 7 + exp -100) carry no stats, junk there
            if a.get(f) != b.get(f):
                bits.append('%s %s!=%s' % (name, a.get(f), b.get(f)))
                cat['u.' + name] += 1
        if script_sprite(a, b):
            pass                  # script sprites: the original's sprite rows are not comparable (script slot APDs)
        elif not a.get('vis') and not b.get('vis'):
            pass                  # neither side shows the unit: its sprite file / pose is hidden state (orig reloads default variants)
        elif a.get('apd') and b.get('apd') and a['apd'] != b['apd']:
            bits.append('sprite %s!=%s' % (a['apd'], b['apd']))
            cat['u.sprite'] += 1
        elif 'anim' in a and 'anim' in b:
            if a['anim'] != b['anim']:
                bits.append('anim %s!=%s' % ('%s %s' % (a['anim'], a['aname']) if a.get('aname') else a['anim'],
                                              '%s %s' % (b['anim'], b['aname']) if b.get('aname') else b['anim']))
                cat['u.anim'] += 1
            elif opts.pat and a['pat'] != b['pat']:
                bits.append('pat %s!=%s' % (a['pat'], b['pat']))
                cat['u.pat'] += 1
            if a.get('flip') != b.get('flip'):
                bits.append('flip %s!=%s' % (a.get('flip'), b.get('flip')))
                cat['u.flip'] += 1
            # sprite position in WORLD pixels (screen + camera): the camera is compared on its own, with a tolerance
            co, cp = o.get('cam') or (0, 0), p.get('cam') or (0, 0)
            if a['x'] == b['x'] and a['y'] == b['y'] and (abs(a.get('sx', 0) + co[0] - b.get('sx', 0) - cp[0]) > PX_TOL
                                                          or abs(a.get('sy', 0) + co[1] - b.get('sy', 0) - cp[1]) > PX_TOL):
                bits.append('px (%s,%s)!=(%s,%s)' % (a.get('sx', 0) + co[0], a.get('sy', 0) + co[1],
                                                     b.get('sx', 0) + cp[0], b.get('sy', 0) + cp[1]))
                cat['u.px'] += 1
        elif ('anim' in a) != ('anim' in b):
            bits.append('sprite %s in orig / %s in port' % ('present' if 'anim' in a else 'none',
                                                          'present' if 'anim' in b else 'none'))
            cat['u.sprite'] += 1
        if bits:
            diffs.append('unit %s: ' % uid + ', '.join(bits))


def cmp_snap(o, p, opts, cat):
    d = []
    if o.get('mode') == 'town' and p.get('mode') == 'town':
        # the town map is a modal screen: no script position, face, map or sprites to compare (the original has no map
        # while it is up); the state that matters is the story state it was entered with
        for f in ('bgm', 'gold'):
            if o.get(f) != p.get(f):
                d.append('%s %r!=%r' % (f, o.get(f), p.get(f)))
                cat[f] += 1
        if o.get('vars') != p.get('vars') and o.get('vars') and p.get('vars'):
            n = 25 if o.get('game') == 2 else 26
            dv = ['%s:%s!=%s' % (chr(97 + i), a, b) for i, (a, b) in enumerate(zip(o['vars'][:n], p['vars'][:n])) if a != b]
            if dv:
                d.append('vars ' + ' '.join(dv))
                cat['vars'] += 1
        if o.get('town') and p.get('town'):
            bad = ['%s %s!=%s' % (f, o['town'].get(f), p['town'].get(f)) for f in ('en', 'all', 'night', 'dark', 'lamp')
                   if o['town'].get(f) != p['town'].get(f)]
            if bad:
                d.append('town ' + ', '.join(bad))
                cat['town'] += 1
        return d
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
        # FS2: the original's Flag[25] is not a script flag (it reads the local year, 2026); only Flag[0..24] are compared
        n = 25 if o.get('game') == 2 else 26
        dv = ['%s:%s!=%s' % (chr(97 + i), a, b) for i, (a, b) in enumerate(zip(o['vars'][:n], p['vars'][:n])) if a != b]
        if dv:
            d.append('vars ' + ' '.join(dv))
            cat['vars'] += 1
    if o.get('cam') and p.get('cam') and (abs(o['cam'][0] - p['cam'][0]) > CAM_TOL or abs(o['cam'][1] - p['cam'][1]) > CAM_TOL):
        d.append('cam %s!=%s' % (o['cam'], p['cam']))
        cat['cam'] += 1
    if o.get('palg') and p.get('palg') and o.get('mode') != 'scene' and p.get('mode') != 'scene':
        bad = ['%s %d!=%d' % (PAL_CLASSES[i], a, b) for i, (a, b) in enumerate(zip(o['palg'], p['palg'])) if abs(a - b) > PAL_TOL]
        if bad:
            d.append('palette grade ' + ', '.join(bad))
            cat['palette'] += 1
    if o.get('town') and p.get('town'):
        bad = ['%s %s!=%s' % (f, o['town'].get(f), p['town'].get(f)) for f in ('en', 'all', 'night', 'dark', 'lamp')
               if o['town'].get(f) != p['town'].get(f)]
        if bad:
            d.append('town ' + ', '.join(bad))
            cat['town'] += 1
    cmp_units(o, p, opts, d, cat)
    return d


def enemy_actions(tr):
    """{(ev, turn): [action strings in order]} for every enemy phase: tile moves (first tile -> last tile per unit run)
    and HP changes, so the ORDER in which enemy units act and what they do can be compared."""
    res = {}
    cur = None
    last = {}
    mv = {}
    for r in tr:
        if r.get('mode') != 'battle':
            cur = None
            continue
        ph = r.get('phase')
        if ph in ('enemy', 'act'):
            if cur is None:
                cur = res.setdefault((r['ev'], r['turn'] + 1), [])
                last = {k: (u['x'], u['y'], u['hp']) for k, u in umap(r).items()}
                mv = {}
            for k, u in umap(r).items():
                x, y, hp = u['x'], u['y'], u['hp']
                px, py, php = last.get(k, (x, y, hp))
                nm = '%d#%d' % k if k[1] > 1 else str(k[0])
                if (x, y) != (px, py):
                    j = mv.get(nm)
                    if j is not None:                     # the same unit walks on (other units' samples may lie in between): extend
                        a, b = cur[j].split(' ')[2].split('->')[0].split(',')
                        cur[j] = 'move %s %s,%s -> %d,%d' % (nm, a, b, x, y)
                    else:
                        cur.append('move %s %d,%d -> %d,%d' % (nm, px, py, x, y))
                        mv[nm] = len(cur) - 1
                if hp != php:
                    cur.append('hp %s %d -> %d' % (nm, php, hp))
                    mv.pop(nm, None)                      # an action happened: a later move is a new entry
                last[k] = (x, y, hp)
        elif ph == 'player':
            cur = None
    return res


def town_snaps(tr):
    """One snapshot per contiguous stretch of mode 'town' (FS2 town map): key ('town', k-th stretch); the last record of
    the stretch plus the label the script runs next (= the location that was chosen)."""
    out, cur = [], None
    for i, r in enumerate(tr):
        if r.get('mode') == 'town':
            if cur is None:
                cur = [('town', len(out) + 1), r, r['t'], r.get('evt')]
            else:
                cur[1] = r
        elif cur is not None:
            cur[1] = dict(cur[1])
            cur[1]['_next'] = '%s:%s' % (r.get('ev'), r.get('label'))
            out.append(tuple(cur))
            cur = None
    if cur is not None:
        out.append(tuple(cur))
    return out


def bgm_changes(tr):
    """[(ev, evt ms, bgm)] at every BGM change (evt = ms since the event file started)."""
    seq, prev = [], None
    for r in tr:
        b = r.get('bgm')
        if b is None:
            continue
        if prev is not None and b != prev:
            seq.append((r['t'], r.get('ev'), r.get('evt', 0), b))
        prev = b
    # the original's BGM word reads 0 for one poll while a track restarts: ignore values that last < 150 ms
    out = []
    cur = next((r.get('bgm') for r in tr if r.get('bgm') is not None), None)
    for i, e in enumerate(seq):
        if i + 1 < len(seq) and seq[i + 1][0] - e[0] < 150:
            continue
        if e[3] == cur:                 # back to the value before a glitch
            continue
        cur = e[3]
        out.append(e[1:])
    return out


def pal_excursions(tr):
    """Palette excursions (FS2): any class of palette entries graded away from 100 % (<= 90 'dim' or >= 110 'bright'):
    [(ev, kind, evt start, duration ms, extreme %)].  The classes are not told apart: the original fades UI / map /
    characters with separate calls and loads their master colours at different times.  Records of mode 'scene' (opening,
    credits) are skipped on both sides."""
    out, cur = [], None
    for r in tr:
        g = r.get('palg')
        if not g or r.get('mode') == 'scene':
            continue
        lo, hi = min(g), max(g)
        kind = 'dim' if lo <= 90 else 'bright' if hi >= 110 else None
        if cur and (kind != cur[1] or r.get('ev') != cur[0]):
            out.append((cur[0], cur[1], cur[2], r.get('evt', 0) - cur[2] if r.get('ev') == cur[0] else 0, cur[3]))
            cur = None
        if kind and not cur:
            cur = [r.get('ev'), kind, r.get('evt', 0), lo if kind == 'dim' else hi]
        elif kind and cur:
            cur[3] = min(cur[3], lo) if kind == 'dim' else max(cur[3], hi)
    if cur:
        out.append((cur[0], cur[1], cur[2], 0, cur[3]))
    # excursions shorter than 150 ms are single-poll artefacts (class master colours loading)
    return [e for e in out if e[3] >= 150]


def battle_acts(tr):
    """{(ev, turn): [selected-unit changes and actions in order]}: 'sel U', 'act U action A -> targets' (A only when the
    trace has it: the original knows the action word of party units only)."""
    res = {}
    prev_sel, prev_act = None, None
    for r in tr:
        if r.get('mode') != 'battle':
            prev_sel = prev_act = None
            continue
        key = (r['ev'], r['turn'] + 1 if r.get('phase') in ('enemy', 'act') and False else r['turn'])
        lst = res.setdefault(key, [])
        if r.get('sel') and r.get('sel') != prev_sel:
            lst.append(('sel', r['sel']))
        prev_sel = r.get('sel')
        a = r.get('act')
        sig = (a['u'], a.get('a'), tuple(a.get('tg', []))) if a else None
        if sig and sig != prev_act:
            lst.append(('act',) + sig)
        prev_act = sig
    return res


def tol_report(out, cat, name, pairs, tol):
    for label, to_, tp_ in pairs:
        if to_ is None or tp_ is None:
            continue
        if abs(to_ - tp_) > tol:
            out.append('     %s: orig %.1fs vs port %.1fs (delta %+.1fs)' % (label, to_ / 1000., tp_ / 1000., (tp_ - to_) / 1000.))
            cat[name] += 1


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('orig')
    ap.add_argument('port')
    ap.add_argument('--pat', action='store_true', help='also compare the animation pattern index (loops: noisy)')
    ap.add_argument('--all', action='store_true', help='list scenes without differences too')
    ap.add_argument('--max-scenes', type=int, default=0)
    ap.add_argument('--tol-ms', type=int, default=1500, help='timing tolerance for page / BGM / palette deltas (ms)')
    ap.add_argument('--turn-norm', action='store_true', help='make the battle turn counter relative to the first sample of each battle')
    ap.add_argument('--pal-detail', action='store_true', help='list every palette excursion of both sides')
    opts = ap.parse_args()
    to, tp = load(opts.orig), load(opts.port)
    if opts.turn_norm:
        to, tp = norm_turns(to), norm_turns(tp)
    cat = collections.Counter()
    out = []
    for title, fo, fp in (('STORY PAGES', scenes, scenes), ('BATTLE', battle_snaps, battle_snaps),
                          ('TOWN VISITS', town_snaps, town_snaps)):
        so, sp = fo(to), fp(tp)
        ko, kp = [s[0] for s in so], [s[0] for s in sp]
        sm = difflib.SequenceMatcher(None, ko, kp, autojunk=False)
        out.append('== %s: %d in original, %d in port' % (title, len(so), len(sp)))
        nscene = ndiff = 0
        prev_pair = None
        for tag, i1, i2, j1, j2 in sm.get_opcodes():
            if tag == 'equal':
                for i, j in zip(range(i1, i2), range(j1, j2)):
                    nscene += 1
                    d = cmp_snap(so[i][1], sp[j][1], opts, cat)
                    if title == 'STORY PAGES':           # page-to-page time inside one event file (evt of the page's first sample)
                        eo, ep_ = so[i][3], sp[j][3]
                        if prev_pair and prev_pair[2] == so[i][0][0] and None not in (eo, ep_, prev_pair[0], prev_pair[1]):
                            do, dp = eo - prev_pair[0], ep_ - prev_pair[1]
                            if abs(do - dp) > opts.tol_ms:
                                d.append('timing: page took %.1fs in orig, %.1fs in port (delta %+.1fs)' % (
                                    do / 1000., dp / 1000., (dp - do) / 1000.))
                                cat['timing'] += 1
                        prev_pair = (eo, ep_, so[i][0][0])
                    if d or opts.all:
                        ndiff += bool(d)
                        k = so[i][0]
                        label = '%s ev%s' % (k[0] if title == 'BATTLE' else 'page', k[1] if title == 'BATTLE' else k[0])
                        if title == 'TOWN VISITS':
                            r = so[i][1]
                            label = 'town visit %d -> orig %s / port %s (orig t=%.1fs, port t=%.1fs)' % (
                                so[i][0][1], r.get('_next'), sp[j][1].get('_next'), so[i][2] / 1000., sp[j][2] / 1000.)
                            if (r.get('_next') or ':').split(':')[0] != (sp[j][1].get('_next') or ':').split(':')[0]:   # event file only
                                d.append('chose %s in orig, %s in port' % (r.get('_next'), sp[j][1].get('_next')))
                                cat['town-pick'] += 1
                        elif title == 'STORY PAGES':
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
                                                           if title == 'STORY PAGES' else str(k)))
                    cat['page-missing-in-port'] += 1
                for j in range(j1, j2):
                    k = sp[j][0]
                    out.append('-- ONLY IN PORT: %s' % (('ev%s "%s" #%s' % (k[0], txt(sp[j][1]['say'])[:30], k[2]))
                                                       if title == 'STORY PAGES' else str(k)))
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
    # ---- BGM timeline ---------------------------------------------------------------------------------------------
    bo, bp = bgm_changes(to), bgm_changes(tp)
    sm = difflib.SequenceMatcher(None, [(e, b) for e, _, b in bo], [(e, b) for e, _, b in bp], autojunk=False)
    out.append('== BGM CHANGES: %d in original, %d in port (time = ms since the event file started)' % (len(bo), len(bp)))
    nb = 0
    for tag, i1, i2, j1, j2 in sm.get_opcodes():
        if tag == 'equal':
            nb += i2 - i1
            tol_report(out, cat, 'bgm-timing', [('ev%s bgm -> %s' % (bo[i][0], bo[i][2]), bo[i][1], bp[j][1])
                                              for i, j in zip(range(i1, i2), range(j1, j2))], opts.tol_ms)
        else:
            for i in range(i1, i2):
                out.append('-- ONLY IN ORIGINAL: ev%s bgm -> %s at %.1fs' % (bo[i][0], bo[i][2], bo[i][1] / 1000.))
                cat['bgm-missing-in-port'] += 1
            for j in range(j1, j2):
                out.append('-- ONLY IN PORT: ev%s bgm -> %s at %.1fs' % (bp[j][0], bp[j][2], bp[j][1] / 1000.))
                cat['bgm-extra-in-port'] += 1
    out.append('   %d matching BGM changes' % nb)
    # ---- palette excursions ---------------------------------------------------------------------------------------
    po_, pp_ = pal_excursions(to), pal_excursions(tp)
    if po_ or pp_:
        sm = difflib.SequenceMatcher(None, [e[:2] for e in po_], [e[:2] for e in pp_], autojunk=False)
        out.append('== PALETTE EXCURSIONS (a class graded <= 90 %% or >= 110 %%): %d in original, %d in port' % (len(po_), len(pp_)))
        neq = 0
        for tag, i1, i2, j1, j2 in sm.get_opcodes():
            if tag == 'equal':
                neq += i2 - i1
                tol_report(out, cat, 'palette-timing', [('ev%s palette %s' % (po_[i][0], po_[i][1]), po_[i][2], pp_[j][2])
                                                      for i, j in zip(range(i1, i2), range(j1, j2))], opts.tol_ms)
            else:
                for i in range(i1, i2):
                    e = po_[i]
                    out.append('-- ONLY IN ORIGINAL: ev%s palette %s from %.1fs for %.1fs (extreme %d%%)' % (e[0], e[1], e[2] / 1000., e[3] / 1000., e[4]))
                    cat['palette-missing-in-port'] += 1
                for j in range(j1, j2):
                    e = pp_[j]
                    out.append('-- ONLY IN PORT: ev%s palette %s from %.1fs for %.1fs (extreme %d%%)' % (e[0], e[1], e[2] / 1000., e[3] / 1000., e[4]))
                    cat['palette-extra-in-port'] += 1
        out.append('   %d matching excursions' % neq)
        if opts.pal_detail:
            for nm, lst in (('original', po_), ('port', pp_)):
                out.append('   -- %s: ' % nm + '; '.join('ev%s %s %.1fs/%.1fs/%d%%' % (e[0], e[1], e[2] / 1000., e[3] / 1000., e[4]) for e in lst))
    # ---- battle actions -------------------------------------------------------------------------------------------
    bo_, bp_ = battle_acts(to), battle_acts(tp)
    if any(bo_.values()) or any(bp_.values()):
        out.append('== BATTLE ACTIONS (selected unit, actor / action / targets; action word only for party actors in the original)')
        for k in sorted(set(bo_) | set(bp_)):
            a, b = bo_.get(k, []), bp_.get(k, [])
            # the action word is only known for party actors in the original: compare it only when every act has it
            noact = any(x[0] == 'act' and x[2] is None for x in a + b)
            ao = [('act', x[1], x[3]) if x[0] == 'act' and noact else x for x in a]
            bp2 = [('act', x[1], x[3]) if x[0] == 'act' and noact else x for x in b]
            if ao == bp2:
                out.append('-- ev%d turn %d: identical (%d selections / actions)' % (k[0], k[1], len(ao)))
                continue
            cat['battle-actions'] += 1
            out.append('-- ev%d turn %d: DIFFERENT (orig %d, port %d)' % (k[0], k[1], len(ao), len(bp2)))
            for l in difflib.unified_diff([str(x) for x in ao], [str(x) for x in bp2], 'orig', 'port', lineterm='', n=0):
                if not l.startswith(('---', '+++', '@@')):
                    out.append('     ' + l)
    out.append('== summary by category: ' + ', '.join('%s=%d' % kv for kv in cat.most_common()))
    sys.stdout.reconfigure(encoding='utf-8')
    print('\n'.join(out))


if __name__ == '__main__':
    main()
