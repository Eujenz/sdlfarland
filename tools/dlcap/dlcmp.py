#!/usr/bin/env python3
"""Display-list comparer: port log (`farland --dl`) against the golden recorded from the original (tests/golden/*.dl.gz).

  python dlcmp.py GOLDEN.dl[.gz] PORT.dl [--spec SPEC.json]      exit 0 = no divergence, 1 = divergence (one first-divergence block)

Both files are the text format of src/dlog.c: records `S T P C B E M`, each frame closed by `F n ms`.  The original runs in real time on the host
CPU (frame counts, animation phases and click timing differ run to run), so the comparison is not frame by frame:

 1. EVENT STREAM, strict and in order: text runs (x, y, bytes), portraits, wave files, BGM, palette fades (first entry, count).
 2. SPRITE SYNC POINTS: at the first text run of every dialogue page, the set of sprites on the screen (APD signature, x, y, flip), as a
    multiset.  The animation pattern is ignored (it depends on the host clock), positions are exact unless the spec gives a tolerance.
 3. Timing is not compared (only reported): the original paces dialogue by the clock.
The spec (JSON, keys of DEFAULT_SPEC) holds every tolerance; nothing is tolerated that is not in it.
"""
import gzip
import hashlib
import json
import sys
from collections import Counter

DEFAULT_SPEC = {
    "ignore_kinds": [],            # record kinds left out of the event stream ('C' palette, 'B', 'E', 'P', 'T')
    "text_tol": 0,                 # pixels of x / y slack for text runs
    "text_cont_x_tol": 0,          # extra x slack of a run that continues a line already started on this page (the port's font advances differ)
    "text_skip_y": [0, 0],         # text runs with y in [lo, hi) are not compared (the shop list EVENT06 opens at y 1..2; the port's autoplay skips the shop)
    "pal_keep": [],                # when not empty: only palette calls with (first entry, count) in this list are compared (the original also restores
                                   # the face ranges at every portrait load, which the port's FS1 palette model has no call for)
    "sprite_clip": [0, 0, 0, 0],   # [x0, y0, x1, y1]: sprites whose anchor lies outside are not compared (the original skips off-screen units before its blit, the port
                                   # draws them and lets the blit clip); [0,0,0,0] = compare all
    "sprite_tol": 0,               # pixels of x / y slack for sprites at sync points
    "sprite_ignore_sigs": [],      # APD signatures 'nf.np.na' left out of the sync check
    "sprite_ignore_ys": [0, 0],    # sprites whose y lies in [lo, hi) are not compared (HUD rows that only one side draws); [0, 0] = none
    "start_at_first": "",          # event kind ('B') of the first event to compare: the original capture is cut there, so earlier port events (the script's
                                   # first FADE_OUT) are dropped as well
    "timing_band": 0.25,           # a motion segment may last this fraction longer / shorter in the port than in the original ...
    "timing_floor_ms": 250,        # ... or this many ms, whichever is more (the original's frame rate is ~29 fps on the host, the port steps 16 ms)
    "timing_exempt_sigs": [],      # APD signatures whose durations depend on the host CPU (docs: fx_fit_window, FS1 spells)
    "start_at_event": [],          # ['B', -1]: both streams start at the first event equal to this (FS2: the opening scene's own BGM start is not in the golden)
    "ignore_se_prefixes": [],      # wave paths left out of the event stream: FS1's "(n)" APD sound events (WAVE/BATTLEnn.WAV) go through a function of the exe that cannot
                                   # be hooked (the patched copy does not start), so only the port's side of them is known
    "text_skip_rects": [],         # [[x0, y0, x1, y1]]: text runs starting inside are not compared (the unit panel labels of the tile under the pointer, the hint bar the driver's keys bring up)
    "ignore_hint_bar": False,      # frame boxes at (0, 0): the one-line hint bar ("移動目的地請按左鍵") the original's driver keys bring up
    "ignore_boxes": [],            # [[wcells, hcells]]: frame boxes left out ([16, 4] = the unit info panel: it shows for the tile under the pointer, which the original's hidden desktop decides)
    "effect_order_sigs": [],       # APD signatures whose pattern sequence (order of first appearance of each pattern) must be the same: spell effect sprites
    "stop_after_event": [],        # ['E', 'WAVE/MYTURN.WAV']: both streams end after the first such event (the battle start: later events depend on the host driver / pointer)
    "stop_after_last_event": True, # frames after the last event of the shorter stream are not compared
}


def load(path):
    op = gzip.open if path.endswith('.gz') else open
    frames, cur = [], {'recs': [], 'map': None}
    with op(path, 'rt', encoding='utf-8') as f:
        for line in f:
            line = line.rstrip('\n')
            if not line or line[0] == '#':
                continue
            k = line[0]
            if k == 'F':
                p = line.split()
                cur['n'], cur['t'] = int(p[1]), int(p[2])
                frames.append(cur)
                cur = {'recs': [], 'map': None}
            elif k == 'M':
                cur['map'] = tuple(int(x) for x in line.split()[1:4])
            else:
                cur['recs'].append(line)
    return frames


def canon_big5(hexs):
    """The port blanks byte pairs that are no Big5 character (Shift-JIS leftovers of the script) to U+3000 (text_cp950_blank); the original's
    CHINESEBIG5 face draws the same blank cell for them: both sides are compared as A1 40."""
    b = bytes.fromhex(hexs)
    out, i = bytearray(), 0
    while i < len(b):
        c = b[i]
        if c < 0x81 or c == 0xFF:
            out.append(c)
            i += 1
        elif i + 1 >= len(b):
            break
        else:
            try:
                b[i:i + 2].decode('cp950')
                out += b[i:i + 2]
            except UnicodeDecodeError:
                out += bytes([0xA1, 0x40])
            i += 2
    return out.hex()


def text_token(hexs):
    """A text record's comparison token.  Goldens are recorded from the original game, whose script must not reach the repository: they keep
    `h<sha1 of the canonical bytes, 16 hex>` (plus `%` for a printf format string), made by redact().  A port log still carries the bytes and
    is hashed here, so both sides compare as tokens."""
    if hexs.startswith('h'):
        return hexs.rstrip('%'), hexs.endswith('%')
    return 'h' + hashlib.sha1(bytes.fromhex(canon_big5(hexs))).hexdigest()[:16], b'%' in bytes.fromhex(hexs)


def redact(txt):
    """Replace the text bytes of every `T x y flags hex` record by its token (for goldens; idempotent)."""
    out = []
    for line in txt.splitlines():
        p = line.split(' ')
        if p and p[0] == 'T' and len(p) > 4 and not p[4].startswith('h'):
            tok, pct = text_token(p[4])
            p[4] = tok + ('%' if pct else '')
            line = ' '.join(p)
        out.append(line)
    nl = chr(10)
    return nl.join(out) + (nl if txt.endswith(nl) else '')


def event_key(line, spec, cont=False):
    p = line.split()
    k = p[0]
    if k in spec['ignore_kinds']:
        return None
    if k == 'T':
        if spec['text_skip_y'][0] <= int(p[2]) < spec['text_skip_y'][1]:
            return ('SHOP',)
        for r in spec['text_skip_rects']:
            if r[0] <= int(p[1]) < r[2] and r[1] <= int(p[2]) < r[3]:
                return None
        tok, pct = text_token(p[4]) if len(p) > 4 else ('', False)
        if pct and int(p[2]) >= 3:
            return None   # a format string drawn below the title card: the unit panel of the cursor tile (depends on the pointer)
        return ('T', int(p[1]), int(p[2]), tok, cont)
    if k == 'P':
        return ('P', int(p[1]), p[2], int(p[3]))
    if k == 'E':
        path = ' '.join(p[2:]).upper()
        if any(path.startswith(x) for x in spec['ignore_se_prefixes']):
            return None
        return ('E', path)
    if k == 'W':
        if [int(p[3]), int(p[4])] in spec['ignore_boxes'] or (spec['ignore_hint_bar'] and p[1] == '0' and p[2] == '0'):
            return None
        return ('W',) + tuple(int(x) for x in p[1:5])
    if k == 'U':
        return ('U', int(p[1]))
    if k == 'B':
        return ('B', int(p[1]))
    if k == 'C':
        if spec['pal_keep'] and [int(p[1]), int(p[2])] not in spec['pal_keep']:
            return None
        return ('C', int(p[1]), int(p[2]))
    return None


def same(a, b, spec):
    if a == b:
        return True
    if a[0] == 'T' and b[0] == 'T' and a[3] == b[3]:
        t = spec['text_tol']
        tx = t + (spec['text_cont_x_tol'] if a[4] and b[4] else 0)
        return abs(a[1] - b[1]) <= tx and abs(a[2] - b[2]) <= t
    return False


def events(frames, spec):
    ev, ys = [], []
    for fi, fr in enumerate(frames):
        for line in fr['recs']:
            if line[0] == 'S':
                continue
            if line[0] != 'T':
                ys = []
            y = int(line.split()[2]) if line[0] == 'T' else None
            k = event_key(line, spec, any(abs(y - v) <= 16 for v in ys) if y is not None else False)
            if y is not None:
                ys.append(y)
            if k:
                ev.append((k, fi))
    # a run of palette calls and skipped shop rows with at least one shop row is the shop screen: its palette fades go too
    out, run = [], []
    for e in ev + [(('END',), 0)]:
        if e[0][0] in ('C', 'SHOP'):
            run.append(e)
            continue
        if any(x[0][0] == 'SHOP' for x in run):
            run = []
        out += [x for x in run if x[0][0] == 'C']
        run = []
        if e[0][0] != 'END':
            out.append(e)
    return out


def sprites(fr, spec):
    c = Counter()
    lo, hi = spec['sprite_ignore_ys']
    for line in fr['recs']:
        if line[0] != 'S':
            continue
        p = line.split()
        if p[1] in spec['sprite_ignore_sigs'] or lo <= int(p[5]) < hi:
            continue
        cx0, cy0, cx1, cy1 = spec['sprite_clip']
        if cx1 and not (cx0 <= int(p[4]) < cx1 and cy0 <= int(p[5]) < cy1):
            continue
        c[(p[1], int(p[4]), int(p[5]), int(p[6]))] += 1
    return c


def sync_frames(frames, ev):
    """frame index of the first text run of every page (a page starts at a T that follows a non-T event)"""
    out, prev, prev_k = [], None, None
    for k, fi in ev:
        # the turn banner ("第 N 回合", frame box 6 x 1) is a redraw transition: the original has not redrawn the shadows yet in that frame
        if k[0] == 'T' and prev != 'T' and k[2] >= 3 and not (prev_k and prev_k[0] == 'W' and prev_k[3:5] == (6, 1)):   # the stage title card (y 0) is a scene transition: the sprites still swap variants
            out.append(fi)
        prev, prev_k = k[0], k
    return out


def sprite_diff(a, b, tol):
    """multiset difference with position slack: returns (only_in_a, only_in_b)"""
    a, b = Counter(a), Counter(b)
    for k in list(a):
        m = min(a[k], b.get(k, 0))
        a[k] -= m
        b[k] -= m
    oa = [k for k, v in a.items() for _ in range(v) if v > 0]
    ob = [k for k, v in b.items() for _ in range(v) if v > 0]
    if tol:
        for x in list(oa):
            for y in ob:
                if x[0] == y[0] and x[3] == y[3] and abs(x[1] - y[1]) <= tol and abs(x[2] - y[2]) <= tol:
                    oa.remove(x)
                    ob.remove(y)
                    break
    return sorted(oa), sorted(ob)


def compare(golden, port, spec):
    g, p = load(golden), load(port)
    ge, pe = events(g, spec), events(p, spec)
    if spec['start_at_first']:
        pe = pe[next((i for i, e in enumerate(pe) if e[0][0] in spec['start_at_first']), 0):]
        ge = ge[next((i for i, e in enumerate(ge) if e[0][0] in spec['start_at_first']), 0):]
    if spec['start_at_event']:
        key0 = tuple(spec['start_at_event'])
        ge = ge[next((i for i, e in enumerate(ge) if e[0] == key0), 0):]
        pe = pe[next((i for i, e in enumerate(pe) if e[0] == key0), 0):]
    if spec['stop_after_event']:
        key = tuple(spec['stop_after_event'])
        cut = lambda e: e[:next((i + 1 for i, x in enumerate(e) if x[0] == key), len(e))]
        ge, pe = cut(ge), cut(pe)
    res = {'golden_frames': len(g), 'port_frames': len(p), 'golden_events': len(ge), 'port_events': len(pe)}
    div = None
    n = min(len(ge), len(pe))
    for i in range(n):
        if not same(ge[i][0], pe[i][0], spec):
            div = ('event', i, ge[i], pe[i], ge[max(0, i - 1)])
            break
    else:
        if len(ge) != len(pe) and not spec['stop_after_last_event']:
            div = ('event-count', n, ge[n] if len(ge) > n else None, pe[n] if len(pe) > n else None, ge[n - 1] if n else None)
    eo = None
    for sig in spec['effect_order_sigs']:
        def order(fr):
            seen, out = set(), []
            for f in fr:
                for line in f['recs']:
                    if line[0] == 'S':
                        p_ = line.split()
                        if p_[1] == sig and int(p_[3]) not in seen:
                            seen.add(int(p_[3]))
                            out.append(int(p_[3]))
            return out
        og, op = order(g), order(p)
        if og != op:
            eo = (sig, og[:12], op[:12])
            break
    res['eo'] = eo
    res['matched_events'] = (div[1] if div and div[0] == 'event' else n)
    # sprite sync points (only over the events that matched)
    gs, ps = sync_frames(g, ge[:res['matched_events']]), sync_frames(p, pe[:res['matched_events']])
    bad, sdiv = 0, None
    for k, (a, b) in enumerate(zip(gs, ps)):
        oa, ob = sprite_diff(sprites(g[a], spec), sprites(p[b], spec), spec['sprite_tol'])
        if oa or ob:
            bad += 1
            if sdiv is None:
                sdiv = (k, a, b, oa, ob)
    res['sync_points'] = min(len(gs), len(ps))
    res['sync_bad'] = bad
    res['div'] = div
    res['sdiv'] = sdiv
    res['golden_ms'] = g[-1]['t'] if g else 0
    res['port_ms'] = p[-1]['t'] if p else 0
    return res


def motions(frames, clip):
    """Sprite motion segments: [(sig, t_start_ms, t_end_ms, dx, dy)] in order of start.  A sprite is followed from frame to frame by the nearest
    sprite of the same signature within 80 px; a segment is a run of frames in which it moves (one stationary frame ends it)."""
    tracks, done, pmap = [], [], None
    for fr in frames:
        if fr['map'] != pmap:   # a camera jump or map change moves every sprite at once: not a motion
            for tr in tracks:
                if tr['seg'] is not None:
                    done.append((tr['sig'],) + tuple(tr['seg']))
            tracks, pmap = [], fr['map']
        cur = []
        for line in fr['recs']:
            if line[0] != 'S':
                continue
            p = line.split()
            x, y = int(p[4]), int(p[5])
            if clip[2] and not (clip[0] <= x < clip[2] and clip[1] <= y < clip[3]):
                continue
            cur.append([p[1], x, y])
        used = set()
        for tr in tracks:
            best, bd = None, 81
            for i, c in enumerate(cur):
                if i in used or c[0] != tr['sig']:
                    continue
                d = abs(c[1] - tr['x']) + abs(c[2] - tr['y'])
                if d < bd:
                    best, bd = i, d
            if best is None:
                tr['gone'] = True
                continue
            used.add(best)
            c = cur[best]
            if (c[1], c[2]) != (tr['x'], tr['y']):
                tr['still'] = None
                if tr['seg'] is None:
                    tr['seg'] = [tr['t'], fr['t'], tr['x'], tr['y'], c[1], c[2]]
                else:
                    tr['seg'][1], tr['seg'][4], tr['seg'][5] = fr['t'], c[1], c[2]
            elif tr['seg'] is not None:
                # a walk is one motion: the original redraws every ~30 ms, a unit steps every ~100 ms, so single still frames lie inside it
                if tr.get('still') is None:
                    tr['still'] = fr['t']
                if fr['t'] - tr['still'] >= 500:
                    done.append((tr['sig'],) + tuple(tr['seg']))
                    tr['seg'], tr['still'] = None, None
            tr['x'], tr['y'], tr['t'] = c[1], c[2], fr['t']
        for tr in [t for t in tracks if t.get('gone')]:
            if tr['seg'] is not None:
                done.append((tr['sig'],) + tuple(tr['seg']))
        tracks = [t for t in tracks if not t.get('gone')]
        for i, c in enumerate(cur):
            if i not in used:
                tracks.append({'sig': c[0], 'x': c[1], 'y': c[2], 't': fr['t'], 'seg': None})
    for tr in tracks:
        if tr['seg'] is not None:
            done.append((tr['sig'],) + tuple(tr['seg']))
    done.sort(key=lambda d: d[1])
    return [(d[0], d[1], d[2], d[5] - d[3], d[6] - d[4]) for d in done]


def timing(golden, port, spec):
    """Compare motion segment durations per signature in order.  Returns (rows, summary); a row is (sig, k, g_ms, p_ms, g_disp, p_disp, status)."""
    g, p = load(golden), load(port)
    clip = spec['sprite_clip']
    gm, pm = motions(g, clip), motions(p, clip)
    gs, ps = {}, {}
    for m in gm:
        gs.setdefault(m[0], []).append(m)
    for m in pm:
        ps.setdefault(m[0], []).append(m)
    rows = []
    band, floor = spec['timing_band'], spec['timing_floor_ms']
    exempt = spec['timing_exempt_sigs']
    last_t = g[-1]['t'] if g else 0
    for sig in sorted(set(gs) | set(ps)):
        a, b = gs.get(sig, []), ps.get(sig, [])
        usedp, start = set(), 0
        for k, ma in enumerate(a):
            # pair with the next port segment of the same displacement (a scene part only one side has, e.g. the shop, is skipped)
            j = next((j for j in range(start, len(b)) if j not in usedp and abs(b[j][3] - ma[3]) <= 6 and abs(b[j][4] - ma[4]) <= 6), None)
            if j is None:
                continue
            usedp.add(j)
            start = j + 1
            mb = b[j]
            gd, pd_ = ma[2] - ma[1], mb[2] - mb[1]
            if ma[2] >= last_t - 100:
                continue     # a segment cut by the end of the recorded scene is not a duration
            if sig in exempt:
                st = 'exempt'
            elif abs(pd_ - gd) <= max(floor, band * gd):
                st = 'ok'
            else:
                st = 'OUT'
            rows.append((sig, k, gd, pd_, (ma[3], ma[4]), (mb[3], mb[4]), st))
    return rows, {'golden_segments': len(gm), 'port_segments': len(pm)}


def show(k):
    if not k:
        return '-'
    k = k[0]
    if k[0] == 'T':
        return 'T x=%d y=%d %s' % (k[1], k[2], k[3])
    return ' '.join(str(x) for x in k)


def main():
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    if sys.argv[1:2] == ['--redact']:
        # dlcmp.py --redact IN OUT: write a golden with text records hashed (IN / OUT may be .gz)
        src, dst = sys.argv[2], sys.argv[3]
        txt = (gzip.open if src.endswith('.gz') else open)(src, 'rt', encoding='utf-8').read()
        data = redact(txt).encode('utf-8')
        if dst.endswith('.gz'):
            with gzip.GzipFile(dst, 'wb', mtime=0) as f:
                f.write(data)
        else:
            with open(dst, 'wb') as f:
                f.write(data)
        return 0
    a = [x for x in sys.argv[1:] if x != '--timing']
    want_timing = '--timing' in sys.argv
    spec = dict(DEFAULT_SPEC)
    if '--spec' in a:
        i = a.index('--spec')
        spec.update(json.load(open(a[i + 1])))
        del a[i:i + 2]
    r = compare(a[0], a[1], spec)
    print('dlcmp: events golden %d / port %d, matched %d; sprite sync points %d, bad %d; frames golden %d / port %d'
          % (r['golden_events'], r['port_events'], r['matched_events'], r['sync_points'], r['sync_bad'], r['golden_frames'], r['port_frames']))
    ok = True
    if r['div']:
        ok = False
        d = r['div']
        print('FIRST EVENT DIVERGENCE at event #%d (%s)' % (d[1], d[0]))
        print('  after:  %s' % show(d[4]))
        print('  golden: %s' % show(d[2]))
        print('  port:   %s' % show(d[3]))
    if r['sdiv']:
        ok = False
        k, fa, fb, oa, ob = r['sdiv']
        print('FIRST SPRITE DIVERGENCE at sync point #%d (golden frame %d, port frame %d)' % (k, fa, fb))
        print('  golden only: %s' % oa[:6])
        print('  port only:   %s' % ob[:6])
    if want_timing:
        rows, summ = timing(a[0], a[1], spec)
        out = [r for r in rows if r[6] == 'OUT']
        print('timing: %d motion segments compared (golden %d / port %d), %d outside the band, %d exempt' % (
            len(rows), summ['golden_segments'], summ['port_segments'], len(out), sum(1 for r in rows if r[6] == 'exempt')))
        for r in out[:12]:
            print('  %s #%d: original %d ms, port %d ms, displacement %s / %s' % r[:6])
    print('dlcmp: %s' % ('PASS' if ok else 'FAIL'))
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
