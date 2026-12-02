"""Helpers for the V3-V5 battle checks: read the game's MAGIC / ITEM / RACE tables (same offsets as src/tables.c).

  python v3tables.py magic 1|2      list spells: id, name, learn, cost, powers, range, anim, snd, side, shape, learners
  python v3tables.py item 1|2       list weapons: id, name, atk, range, class, anim group, status
"""
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import fsroot  # noqa: E402  (data root: FS_BASE, walk up, or the main checkout of a worktree)
BASE = fsroot.base()


def ddir(game):
    return os.path.join(BASE, 'gamedata', 'FS2' if game == 2 else 'FS', 'DATA')


def load(game, name, size):
    d = open(os.path.join(ddir(game), name), 'rb').read()
    return [d[i:i + size] for i in range(0, len(d) - size + 1, size)]


def big5(b):
    b = b.split(b'\0')[0]
    try:
        return b.decode('cp950')
    except Exception:
        return b.decode('latin1')


def magic(game):
    return load(game, 'MAGIC.DAT', 0x40 if game == 2 else 0x36)


def items(game):
    return load(game, 'ITEM.DAT', 0x38)


def races(game):
    return load(game, 'RACE.DAT', 0x56)


def w(rec, off):
    return struct.unpack_from('<h', rec, off)[0]


if __name__ == '__main__':
    what, game = sys.argv[1], int(sys.argv[2])
    if what == 'magic':
        for i, r in enumerate(magic(game)):
            print(i, big5(r[:20]), 'learn', w(r, 0x14), 'cost', w(r, 0x16), 'pow', w(r, 0x18), w(r, 0x1a), w(r, 0x1c),
                  'rng', w(r, 0x1e), w(r, 0x20), 'anim', r[0x22:0x2a].split(b'\0')[0].decode('latin1'), 'snd', w(r, 0x2e),
                  'side', w(r, 0x30), 'shape', w(r, 0x32), 'mask %x' % (w(r, 0x34) & 0xffff))
    else:
        for i, r in enumerate(items(game)):
            print(i, big5(r[:20]), 'cat', w(r, 0x2e), 'price', w(r, 0x14), 'hp', w(r, 0x16), 'mp', w(r, 0x18), 'atk', w(r, 0x1a),
                  'rng', w(r, 0x2a), w(r, 0x2c), 'anim', w(r, 0x30), 'cls', w(r, 0x32), 'st', w(r, 0x34))
