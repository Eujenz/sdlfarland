#!/usr/bin/env python3
"""Compare the UNIT sprites of an original and a port battle display list (dlbattle.py output): for every APD signature (nf.np.na, the only identity both
sides share) the set of distinct (pattern, world x, world y, flip, level) states drawn, world = screen + the latest map scroll (M record).
Frame rate independent (the port draws ~5x the original's frames); reports states only one side drew, clustered by signature and field.

  python tools/dlcap/unitcmp.py out/dl/pilot/b4.dl out/dl/pilot/b4_port.dl [--json OUT]"""
import sys, json, collections

SKIP = ('SYSTEM', 'NUMBER')


def load(path):
    """per frame (records up to F): the frame's own map scroll applies to all its sprites (the original logs M at the end of a frame, the port at the start)"""
    st = collections.defaultdict(collections.Counter)
    names = {}
    scroll, frame = None, []
    num_seen, prev, done = False, None, False

    def flush():
        nonlocal prev, done
        if scroll is None or done:
            return
        cur = {(sig, x + scroll[0], y + scroll[1]): (pat, flip, lvl) for sig, name, pat, x, y, flip, lvl in frame}
        # the number display freezes every unit (FS1 0x418c7e); the first frame that changes a unit afterwards is the resume at the EXP box: stop there,
        # both sides resume within a frame of the box, so the sample past it is a matter of frame phase
        if num_seen and prev and any(k in prev and prev[k] != v for k, v in cur.items()):
            done = True
            return
        if num_seen:  # the original logs only the sprites it redraws: keep the last state of each one
            prev = {**(prev or {}), **cur}
        for sig, name, pat, x, y, flip, lvl in frame:
            st[sig][(pat, x + scroll[0], y + scroll[1], flip, lvl)] += 1
            names[sig] = name

    for line in open(path, encoding='utf-8', errors='replace'):
        if line.startswith('W 160 300 '):  # the EXP result box: the original's recording stops 0.5 s after the release, before it; compare the action only
            break
        if line.startswith('M '):
            scroll = tuple(map(int, line.split()[2:4]))
        elif line.startswith('F '):
            flush()
            frame = []
        elif line.startswith('S '):
            p = line.split()
            if p[2] == 'NUMBER' and not num_seen:
                num_seen = True
                prev = None
            if any(k in p[2] for k in SKIP) or 'CHAR_' not in p[2]:
                continue
            frame.append((p[1], p[2]) + tuple(map(int, p[3:8])))
    flush()
    return st, names


def main():
    o, on = load(sys.argv[1])
    p, pn = load(sys.argv[2])
    out = []
    for sig in sorted(set(o) | set(p)):
        a, b = set(o.get(sig, ())), set(p.get(sig, ()))
        if a == b:
            continue
        only_o, only_p = sorted(a - b), sorted(b - a)
        # positions where the same tile point shows other patterns / flips / levels vs positions only one side has
        po = {(s[1], s[2]) for s in a}
        pp = {(s[1], s[2]) for s in b}
        out.append(dict(sig=sig, name=on.get(sig) or pn.get(sig), orig_states=len(a), port_states=len(b),
                        only_orig=only_o[:12], only_port=only_p[:12], n_only_orig=len(only_o), n_only_port=len(only_p),
                        pos_only_orig=sorted(po - pp)[:8], pos_only_port=sorted(pp - po)[:8]))
    for r in out:
        print('%-10s %-40s orig %3d port %3d | only orig %3d only port %3d | pos only orig %s | pos only port %s' % (
            r['sig'], r['name'][:40], r['orig_states'], r['port_states'], r['n_only_orig'], r['n_only_port'], r['pos_only_orig'][:3], r['pos_only_port'][:3]))
    if '--json' in sys.argv:
        json.dump(out, open(sys.argv[sys.argv.index('--json') + 1], 'w'), indent=1)
    print('%d signatures, %d differ' % (len(set(o) | set(p)), len(out)))


if __name__ == '__main__':
    main()
