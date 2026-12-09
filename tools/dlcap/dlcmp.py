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
import json
import sys
from collections import Counter

DEFAULT_SPEC = {
    "ignore_kinds": [],            # record kinds left out of the event stream ('C' palette, 'B', 'E', 'P', 'T')
    "text_tol": 0,                 # pixels of x / y slack for text runs
    "text_cont_x_tol": 0,          # extra x slack of a run that continues a line already started on this page (the port's font advances differ)
    "text_skip_y_below": 0,        # text runs above this y are not compared (the shop list EVENT06 opens; the port's autoplay skips the shop)
    "pal_keep": [],                # when not empty: only palette calls with (first entry, count) in this list are compared (the original also restores
                                   # the face ranges at every portrait load, which the port's FS1 palette model has no call for)
    "sprite_clip": [0, 0, 0, 0],   # [x0, y0, x1, y1]: sprites whose anchor lies outside are not compared (the original skips off-screen units before its blit, the port
                                   # draws them and lets the blit clip); [0,0,0,0] = compare all
    "sprite_tol": 0,               # pixels of x / y slack for sprites at sync points
    "sprite_ignore_sigs": [],      # APD signatures 'nf.np.na' left out of the sync check
    "sprite_ignore_ys": [0, 0],    # sprites whose y lies in [lo, hi) are not compared (HUD rows that only one side draws); [0, 0] = none
    "start_at_first": "",          # event kind ('B') of the first event to compare: the original capture is cut there, so earlier port events (the script's
                                   # first FADE_OUT) are dropped as well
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


def event_key(line, spec, cont=False):
    p = line.split()
    k = p[0]
    if k in spec['ignore_kinds']:
        return None
    if k == 'T':
        if int(p[2]) < spec['text_skip_y_below']:
            return ('SHOP',)
        return ('T', int(p[1]), int(p[2]), canon_big5(p[4]) if len(p) > 4 else '', cont)
    if k == 'P':
        return ('P', int(p[1]), p[2], int(p[3]))
    if k == 'E':
        return ('E', p[-1].upper())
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
    out, prev = [], None
    for k, fi in ev:
        if k[0] == 'T' and prev != 'T':
            out.append(fi)
        prev = k[0]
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
        pe = pe[next((i for i, e in enumerate(pe) if e[0][0] == spec['start_at_first']), 0):]
        ge = ge[next((i for i, e in enumerate(ge) if e[0][0] == spec['start_at_first']), 0):]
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


def show(k):
    if not k:
        return '-'
    k = k[0]
    if k[0] == 'T':
        try:
            txt = bytes.fromhex(k[3]).decode('big5', 'replace')
        except ValueError:
            txt = k[3]
        return 'T x=%d y=%d %r' % (k[1], k[2], txt)
    return ' '.join(str(x) for x in k)


def main():
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    a = sys.argv[1:]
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
    print('dlcmp: %s' % ('PASS' if ok else 'FAIL'))
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
