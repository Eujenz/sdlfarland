"""V34: per-step event timeline of the PORT from the FXT log of a compare.py / v13port.py run (FARLAND_FXTRACE=1), ms from BUFSET (the port's stand-in for the original's
wave-buffer set = the reference DB's window start; STAGE 2 + the cast-pose load pause + 50 ms).

  python tools/origfarm/portphases.py <log> [<log> ...]       one line per action

Events (ms from BUFSET; Q = STAGE 2 = the cast question closed): Q, POSE (first cast pose frame), S3 (STAGE 3), CLOCK (effect clock), W1 / WL (first / last wave start),
WI (the wave stopped sounding for good: the last 'WAVE idle'), S4 (STAGE 4 = the window end), FX1 (first effect entry start)."""
import re
import sys

CLEAN_MS = 250       # origphases.py / v30wavstarts.py correlate the first 0.25 s of the wave: a restart inside that is not an onset


def parse(plog):
    """-> {seq n: dict(event -> absolute game ms; waves = [(ms, name)], idle = [ms])}"""
    out, cur = {}, None
    for ln in open(plog, errors='replace'):
        m = re.match(r'FXT (\d+) \d+ (.*)', ln)
        if m:
            rest = m.group(2)
            ma = re.search(r' abs (\d+)', rest)
            t = int(ma.group(1)) if ma else None
            ms = re.match(r'STAGE (\d+) abs', rest)
            if ms:
                st = int(ms.group(1))
                if st == 0 or cur is None:
                    cur = dict(waves=[], idle=[], fx=[])
                cur.setdefault('S%d' % st, t)
                continue
            if cur is None:
                continue
            if rest.startswith('BUFSET'):
                cur.setdefault('B', t)
            elif rest.startswith('POSE'):
                cur.setdefault('POSE', t)
            elif rest.startswith('CLOCK'):
                cur.setdefault('CLOCK', t)
            elif rest.startswith('WAVE start'):
                cur['waves'].append((t, rest.split()[2]))
            elif rest.startswith('WAVE idle'):
                cur['idle'].append(t)
            elif rest.startswith('FXSTART'):
                cur['fx'].append(t)
            continue
        m = re.match(r'SEQ (\d+) ', ln)
        if m and cur is not None and int(m.group(1)) not in out:
            out[int(m.group(1))] = cur
            cur = None
    return out


def rel(a):
    s2 = a.get('S2')
    if s2 is None:
        return None
    b = a.get('B', s2)
    f = lambda k: a[k] - b if k in a else None
    r = dict(Q=s2 - b, POSE=f('POSE'), S3=f('S3'), S4=f('S4'), CLOCK=f('CLOCK'))
    r['W1'] = a['waves'][0][0] - b if a['waves'] else None
    r['WL'] = a['waves'][-1][0] - b if a['waves'] else None
    r['WI'] = a['idle'][-1] - b if a['idle'] else None
    r['FX1'] = a['fx'][0] - b if a['fx'] else None
    r['nwaves'] = len(a['waves'])
    ws = [w[0] - b for w in a['waves']]
    r['restarts'] = ws                                  # V35: every wave (re)start, ms from BUFSET
    r['clean'] = [t for k, t in enumerate(ws) if k + 1 == len(ws) or ws[k + 1] - t >= CLEAN_MS]       # what the capture's onset detector sees: a start that plays on for 250 ms
    r['wave0'] = a['waves'][0][1].split('/')[-1].split('.')[0] if a['waves'] else None
    return r


if __name__ == '__main__':
    for p in sys.argv[1:]:
        for n, a in sorted(parse(p).items()):
            print(n, rel(a))
