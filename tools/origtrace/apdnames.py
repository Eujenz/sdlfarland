"""APD sprite files -> anim names, so the original's numeric local anim index can be shown by name.

The loaded-APD rows of the original (docs/testing/state-trace.md) only carry counts (frames, patterns, anims); the file is found
by those three numbers among SPRITE/*.APD of the game folder (read only).  Format: docs/formats/apd.md, same parser
as the port's apd.c: header +8 u16 nBmp, +0xa nFrames, +0xc nPatterns, +0xe nAnims, then 256 B x nBmp names, frames 20 B,
patterns 520 B (3DPA) / 72 B (2DPA), anims 36 B (32 B name + u16 start + u16 len)."""
import glob
import os
import struct


def parse_apd(path):
    d = open(path, 'rb').read()
    if len(d) < 16 or d[1:4] != b'DPA':
        return None
    nbmp, nf, npat, nan = struct.unpack_from('<4H', d, 8)
    pat = 520 if d[0:1] == b'3' else 72
    off = 0x10 + 256 * nbmp + 20 * nf + pat * npat
    if off + 36 * nan > len(d):
        return None
    names = []
    for i in range(nan):
        raw = d[off + 36 * i: off + 36 * i + 32]
        names.append(raw.split(b'\0')[0].decode('latin1'))
    return nf, npat, nan, names


class ApdIndex:
    """(nframes, npatterns, nanims) -> [(file, names)]"""

    def __init__(self, sprite_dir):
        self.by = {}
        for p in sorted({os.path.normcase(x): x for x in glob.glob(os.path.join(sprite_dir, '*.[Aa][Pp][Dd]'))}.values()):
            r = parse_apd(p)
            if r:
                self.by.setdefault(r[:3], []).append((os.path.basename(p).upper(), r[3]))

    def name(self, nf, npat, nan, local, race=None):
        """Anim name for a local index, '' if unknown; 'a|b' when candidate files disagree.  `race` narrows the candidates
        to CHAR_<race><variant>.APD when such a file matches (character sprites are named by race)."""
        c = self.by.get((nf, npat, nan))
        if not c or not (0 <= local < nan):
            return ''
        if race is not None:
            cr = [x for x in c if x[0].startswith('CHAR_%02d' % race)]
            c = cr or c
        ns = sorted({names[local] for _, names in c})
        return '|'.join(ns)

    def files(self, nf, npat, nan):
        return [f for f, _ in self.by.get((nf, npat, nan), [])]
