"""Summarise diff.py outputs (one per V1 segment) for docs/archive/verify/v1-*.md.

  python v1sum_fs2.py out/v1/d_*.txt            # per file: counts + grouped page differences

Groups the per-page detail lines (`unit 10: facing 0!=3`) by (event, label, text) and merges consecutive pcs, so a difference
that lasts over 12 pages is one line.  Timing / palette detail lines are counted, not listed (use --all to list them)."""
import re
import sys
import collections

HDR = re.compile(r'^-- (ev\d+) (\S+) pc(\d+) ')


def parse(path):
    sec, cur = None, None
    out = {'pages': (0, 0), 'cmp': (0, 0), 'only_o': 0, 'only_p': 0, 'battle': (0, 0), 'bcmp': (0, 0), 'groups': collections.OrderedDict(),
           'only_o_l': [], 'only_p_l': [], 'cat': '', 'battle_diffs': [], 'enemy': [], 'bactions': [], 'bgm': [], 'town': (0, 0)}
    for line in open(path, encoding='utf-8', errors='replace'):
        line = line.rstrip('\n')
        if line.startswith('== '):
            sec = line[3:].split(':')[0]
            m = re.search(r'(\d+) in original, (\d+) in port', line)
            if sec == 'STORY PAGES' and m:
                out['pages'] = (int(m.group(1)), int(m.group(2)))
            if sec == 'BATTLE' and m:
                out['battle'] = (int(m.group(1)), int(m.group(2)))
            if sec == 'TOWN VISITS' and m:
                out['town'] = (int(m.group(1)), int(m.group(2)))
            cur = None
            continue
        if line.startswith('== summary'):
            out['cat'] = line
            continue
        m = re.match(r'\s+(\d+) scenes compared, (\d+) with differences', line)
        if m:
            if sec == 'STORY PAGES':
                out['cmp'] = (int(m.group(1)), int(m.group(2)))
            elif sec == 'BATTLE':
                out['bcmp'] = (int(m.group(1)), int(m.group(2)))
            continue
        if sec == 'STORY PAGES':
            m = HDR.match(line)
            if m:
                cur = (m.group(1), m.group(2), int(m.group(3)))
                continue
            if line.startswith('-- ONLY IN ORIGINAL'):
                out['only_o'] += 1
                out['only_o_l'].append(line[3:])
                cur = None
                continue
            if line.startswith('-- ONLY IN PORT'):
                out['only_p'] += 1
                out['only_p_l'].append(line[3:])
                cur = None
                continue
            if cur and line.startswith('     '):
                t = line.strip()
                if t.startswith('timing:') or t.startswith('palette'):
                    continue
                t = re.sub(r'\(orig @[^)]*\)', '', t)
                out['groups'].setdefault((cur[0], cur[1], t), []).append(cur[2])
        elif sec == 'BATTLE':
            if line.startswith('--') or line.startswith('     '):
                out['battle_diffs'].append(line)
        elif sec.startswith('ENEMY PHASE'):
            if line.startswith('--') or line.startswith('     '):
                out['enemy'].append(line)
        elif sec.startswith('BATTLE ACTIONS'):
            if line.startswith('--') or line.startswith('     '):
                out['bactions'].append(line)
        elif sec.startswith('BGM'):
            if line.startswith('--') or line.startswith('     '):
                out['bgm'].append(line)
    return out


def main():
    allv = '--all' in sys.argv
    for path in [a for a in sys.argv[1:] if not a.startswith('--')]:
        r = parse(path)
        print('### %s' % path)
        print('pages orig %d / port %d; compared %d, with differences %d; only in orig %d, only in port %d; battle snapshots orig %d / port %d '
              '(compared %d, differing %d)' % (r['pages'] + r['cmp'] + (r['only_o'], r['only_p']) + r['battle'] + r['bcmp']))
        for (ev, lab, t), pcs in r['groups'].items():
            print('  %s %s pc%d..%d (%d pages): %s' % (ev, lab, min(pcs), max(pcs), len(pcs), t))
        for l in r['only_o_l']:
            print('  ONLY ORIG', l[:150])
        for l in r['only_p_l'][:6]:
            print('  ONLY PORT', l[:150])
        if len(r['only_p_l']) > 6:
            print('  ONLY PORT ... %d more' % (len(r['only_p_l']) - 6))
        for l in r['battle_diffs']:
            print('  B', l[:170])
        for l in r['enemy']:
            print('  E', l[:170])
        if allv:
            for l in r['bgm'] + r['bactions']:
                print('  X', l[:170])
        print('  ', r['cat'])


if __name__ == '__main__':
    main()
