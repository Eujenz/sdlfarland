"""python v20sum.py DIR [K ...] : digest of the dKK.txt files written by v20run.py.  Drops RNG noise (hp / maxhp / mp / exp / level of
generic id-10 units) and timing lines; prints per file the story page count line, the residual per-page differences and the
battle / enemy-phase / bgm sections."""
import glob, os, re, sys
d = sys.argv[1]
ks = sys.argv[2:] or sorted(re.search(r'd(\d+)\.txt', p).group(1) for p in glob.glob(os.path.join(d, 'd*.txt')))
NOISE = re.compile(r'^(hp|maxhp|mp|exp|level) ')
for k in ks:
    p = os.path.join(d, 'd%02d.txt' % int(k))
    if not os.path.exists(p):
        continue
    print('#### d%s' % k)
    page = None
    for ln in open(p, encoding='utf-8'):
        ln = ln.rstrip('\n')
        if ln.startswith('== ') or ln.startswith('-- ONLY') or ln.endswith('DIFFERENT') or ln.startswith('   ') and 'scenes compared' in ln:
            print(ln); page = None; continue
        if ln.startswith('-- '):
            page = ln; continue
        m = re.match(r'\s+unit (10(?:#\d+)?): (.*)$', ln)
        if m:
            bits = [b.strip() for b in m.group(2).split(', ') if not NOISE.match(b.strip())]
            if not bits:
                continue
            ln = '     unit %s: %s' % (m.group(1), ', '.join(bits))
        if ln.strip().startswith('timing:'):
            continue
        if page and ln.strip():
            print(page[:110]); page = None
        if ln.strip() and not ln.startswith('-- '):
            print(ln[:160])
