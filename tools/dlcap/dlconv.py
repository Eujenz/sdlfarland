"""Original capture (pickle of DLPoller records) -> display-list text, the format of `farland --dl` (src/dlog.c).

  python dlconv.py raw.pkl out.dl [--screen 0xADDR]

Sprite records come out as `S nf.np.na <candidate files> pat x y flip 0` (the APD row of the guest is known only by its counts)."""
import os
import pickle
import re
import sys
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'origtrace'))
sys.path.insert(0, os.path.join(HERE, '..'))
import fsroot  # noqa: E402
from apdnames import ApdIndex  # noqa: E402
sys.path.insert(0, HERE)
import dlcmp  # noqa: E402


def wave_name(raw):
    s = raw.decode('latin1').replace(chr(92), '/').lower()
    i = s.rfind('/wave/')
    return ('WAVE/' + s[i + 6:] if i >= 0 else s).upper()


def convert(recs, game=1):
    # the scene starts at the first BGM start (label `begin` of the injected save): earlier records are the save list and the load
    first = next((i for i, r in enumerate(recs) if r[1] in (6, 4, 7, 9)), 0)
    recs = recs[first:]
    idx = ApdIndex(os.path.join(fsroot.base(), 'gamedata', 'FS2' if game == 2 else 'FS', 'SPRITE'))
    dst = Counter(r[2][6] if r[1] == 8 else r[2][0] for r in recs if r[1] in (2, 8))
    screen = dst.most_common(1)[0][0] if dst else 0
    out = ['# dl1 (original)']
    last_e = []
    nf = 0
    t0 = recs[0][0] if recs else 0
    for t, tag, a, s in recs:
        if tag == 1:
            out.append('M %d %d %d' % (a[0], a[1], a[2]))
            out.append('F %d %d' % (nf, int((t - t0) * 1000)))
            nf += 1
        elif tag in (2, 8):
            rows = s.split(b',') if s else []
            if tag == 2:
                if a[0] != screen:
                    continue
                row, pat, x, y, flags, lvl = a[4], a[5], a[1], a[2], a[3], 0
                sig = '.'.join(rows[row - 1].decode().split('.')[:3]) if 0 < row <= len(rows) and rows[row - 1] != b'-' else '?'
            else:
                if a[6] != screen:
                    continue
                g, x, y, flags, lvl = a[0], a[3], a[4], a[2], ((a[5] & 0xffff) ^ 0x8000) - 0x8000
                if lvl >= 8:
                    continue
                sig, pat = '?', g
                for r in rows:
                    f = r.decode().split('.')
                    if len(f) == 4 and int(f[3]) <= g < int(f[3]) + int(f[1]):
                        sig, pat = '.'.join(f[:3]), g - int(f[3])
                        break
            try:
                k = tuple(int(v) for v in sig.split('.'))
                files = '|'.join(f[:-4] for f in idx.files(*k)) or '?'
            except ValueError:
                files = '?'
            out.append('S %s %s %d %d %d %d %d' % (sig, files, pat, x, y, flags & 3, lvl))
        elif tag == 12:
            w = wave_name(s)       # the spell / effect buffers (MAGICnn) are loaded by LoadWave and started by their own call: the port logs them as plays
            if w.startswith('WAVE/MAGIC') and not (last_e and last_e[0] == 'E wave ' + w):
                out.append('E wave %s' % w)
                last_e[:] = [out[-1]]
        elif tag == 11:
            out.append('E battle WAVE/BATTLE%02d.WAV' % a[0])
        elif tag == 9:
            out.append('W %d %d %d %d' % (a[1], a[2], a[3], a[4]))
        elif tag == 10:
            out.append('U %d' % a[0])
        elif tag == 3:
            out.append('T %d %d - %s' % (a[1], a[2], s.hex()))
        elif tag == 4:
            out.append('P %d %c %d' % (a[0], ord('a') + a[1], 1 if a[2] else 0))
        elif tag == 5:
            out.append('C %d %d %d' % (a[1], a[2], a[3]))
        elif tag == 6:
            out.append('B %d' % a[0])
        elif tag == 7:
            out.append('E wave %s' % wave_name(s))
            last_e[:] = [out[-1]]
    # text records leave the converter hashed: the original's script never reaches a golden (lint_repo golden-text)
    return dlcmp.redact('\n'.join(out) + '\n'), screen


if __name__ == '__main__':
    d = pickle.load(open(sys.argv[1], 'rb'))
    txt, scr = convert(d)
    open(sys.argv[2], 'w').write(txt)
    print('screen surface 0x%x, %d lines' % (scr, txt.count('\n')))
