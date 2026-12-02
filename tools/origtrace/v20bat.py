"""python v20bat.py DIR [K ...] : BATTLE section of the dKK.txt files: layout of the battle-start snapshot (player turn 0 of the new event)
and the enemy-phase action lists, after dropping id-10 stat noise, gold / cam / map / bgm (torn first sample), small px offsets and
palette grades.  The first sample of every run is the loaded save (the original has `apd [0,0]` sprites there): the snapshot
of the event BEFORE the force-win is skipped by name (it is the one whose ev == the save's event)."""
import glob, os, re, sys
d = sys.argv[1]
ks = sys.argv[2:] or sorted(re.search(r'd(\d+)\.txt', p).group(1) for p in glob.glob(os.path.join(d, 'd*.txt')))
NOISE = re.compile(r'^(hp|maxhp|mp|exp|level|gold|map|bgm|cam|palette) ')
for k in ks:
    p = os.path.join(d, 'd%02d.txt' % int(k))
    if not os.path.exists(p):
        continue
    sec, snap = None, None
    out = []
    for ln in open(p, encoding='utf-8'):
        ln = ln.rstrip('\n')
        if ln.startswith('== '):
            sec = ln.split()[1].rstrip(':')
            if sec in ('BATTLE', 'ENEMY'):
                out.append(ln)
            continue
        if sec not in ('BATTLE', 'ENEMY'):
            continue
        if ln.startswith('-- '):
            snap = ln[:100]
            if sec == 'ENEMY':
                out.append(snap)
            continue
        m = re.match(r'\s+unit (\S+): (.*)$', ln)
        if m and sec == 'BATTLE':
            bits = []
            for b in m.group(2).split(', '):
                b = b.strip()
                if NOISE.match(b) and (m.group(1).startswith('10')):
                    continue
                if b.startswith('px '):
                    nums = [int(x) for x in re.findall(r'-?\d+', b)]
                    if len(nums) == 4 and max(abs(nums[0] - nums[2]), abs(nums[1] - nums[3])) <= 8:
                        continue
                bits.append(b)
            bits = [b for b in bits if not b.startswith(('mp ', 'gold ', 'cam ', 'map ', 'bgm '))]
            if not bits:
                continue
            ln = '     unit %s: %s' % (m.group(1), ', '.join(bits))
        elif re.match(r'\s+(gold|cam|map|bgm|palette) ', ln):
            continue
        if sec == 'BATTLE' and snap:
            out.append(snap); snap = None
        out.append(ln[:170])
    print('#### d%s' % k)
    print('\n'.join(out))
