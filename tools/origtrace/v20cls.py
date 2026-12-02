"""python v20cls.py DIR [K ...] : per-file residual of the STORY section of the dKK.txt written by v20run.py, after dropping
(1) id-10 stat noise (hp / maxhp / mp / exp / level), (2) hp of any unit on `complete` pages when the port side is 0 (force-win),
(3) gold (the port's autoplay shop buys, the driver leaves it), (4) px offsets <= 8 and camera, (5) timing, (6) original sprite [0,0].
Prints the page header only when something real is left, plus the story page counts and unmatched pages."""
import glob, os, re, sys
d = sys.argv[1]
ks = sys.argv[2:] or sorted(re.search(r'd(\d+)\.txt', p).group(1) for p in glob.glob(os.path.join(d, 'd*.txt')))
NOISE = re.compile(r'^(hp|maxhp|mp|exp|level) ')
for k in ks:
    p = os.path.join(d, 'd%02d.txt' % int(k))
    if not os.path.exists(p):
        continue
    sec, page, pagelines, res, head, unm = None, None, [], [], '', []
    def flush():
        global page, pagelines
        if page and pagelines:
            res.append((page, pagelines))
        page, pagelines = None, []
    for ln in open(p, encoding='utf-8'):
        ln = ln.rstrip('\n')
        if ln.startswith('== '):
            flush()
            sec = ln.split()[1].rstrip(':')
            if sec == 'STORY':
                head = ln
            continue
        if sec != 'STORY':
            continue
        if ln.startswith('-- ONLY'):
            flush(); unm.append(ln[:120]); continue
        if ln.startswith('-- '):
            flush(); page = ln[:120]; continue
        if not ln.strip() or 'scenes compared' in ln or ln.strip().startswith('timing:'):
            continue
        m = re.match(r'\s+unit (\S+): (.*)$', ln)
        if m:
            bits = []
            for b in m.group(2).split(', '):
                b = b.strip()
                if NOISE.match(b) and (m.group(1).startswith('10') or b.endswith('!=0')):
                    continue
                if b.startswith('px '):
                    nums = [int(x) for x in re.findall(r'-?\d+', b)]
                    if len(nums) == 4 and max(abs(nums[0] - nums[2]), abs(nums[1] - nums[3])) <= 8:
                        continue
                if b.startswith('sprite [0, 0]!='):
                    continue
                bits.append(b)
            if not bits:
                continue
            ln = '     unit %s: %s' % (m.group(1), ', '.join(bits))
        elif re.match(r'\s+(gold|cam) ', ln):
            continue
        pagelines.append(ln)
    flush()
    print('#### d%s  %s  | unmatched pages: %d' % (k, head[3:], len(unm)))
    for u in unm:
        print('  ' + u)
    for pg, ls in res:
        print(pg)
        for l in ls:
            print(l[:170])
