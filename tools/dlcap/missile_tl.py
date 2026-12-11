"""python missile_tl.py FILE.dl [SIGSUBSTR...]   per-frame timeline of the Missile / HITMARK / CHAR_14B sprites.
A frame block runs from one F record to the next and holds its S records and one M (scroll) record (the original writes it last, the port first);
map position = S x,y + that M."""
import sys


def frames(path, subs):
    """yield (frame, ms, [(name, pattern, mapx, mapy, flip)]) for every frame holding a sprite whose name contains one of subs"""
    cur = None
    sp = []
    scroll = (0, 0)

    def out():
        return cur[0], cur[1], [(n, p, x + scroll[0], y + scroll[1], fl) for n, p, x, y, fl in sp]

    for line in open(path, encoding='utf-8', errors='replace'):
        if line.startswith('F '):
            if cur:
                yield out()
            v = line.split()
            cur = (int(v[1]), int(v[2]) if len(v) > 2 else 0)
            sp = []
        elif line.startswith('S ') and cur:
            v = line.split()
            if any(s in v[2] for s in subs):
                sp.append((v[2].split('|')[-1][:8], int(v[3]), int(v[4]), int(v[5]), int(v[6])))
        elif line.startswith('M ') and cur:
            v = line.split()
            scroll = (int(v[2]), int(v[3]))
    if cur:
        yield out()


if __name__ == '__main__':
    subs = sys.argv[2:] or ['MISSILE', 'HITMARK', 'CHAR_14B']
    last = None
    for fr, ms, sp in frames(sys.argv[1], subs):
        key = [(n, p, x, y) for n, p, x, y, _ in sp]
        if sp and key != last:
            print(fr, ms, ' | '.join('%s p%d (%d,%d)%s' % (n, p, x, y, ' F' if fl else '') for n, p, x, y, fl in sp))
        if sp:
            last = key
