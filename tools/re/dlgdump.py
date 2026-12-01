"""Dump DIALOG resources of an exe: python dlgdump.py EXE id [id...]  (classic DLGTEMPLATE; text read as UTF-16 per the resource)"""
import sys, struct, pefile

pe = pefile.PE(sys.argv[1])
want = {int(a) for a in sys.argv[2:]}


def rd(d, o):
    """sz_Or_Ord field -> (str | int, next offset)"""
    if d[o] == 0xff and d[o + 1] == 0xff:
        return struct.unpack_from('<H', d, o + 2)[0], o + 4
    s = ''
    while struct.unpack_from('<H', d, o)[0]:
        s += chr(struct.unpack_from('<H', d, o)[0])
        o += 2
    return s, o + 2


for t in pe.DIRECTORY_ENTRY_RESOURCE.entries:
    if t.id != 5:
        continue
    for r in t.directory.entries:
        if r.id not in want:
            continue
        for l in r.directory.entries:
            e = l.data.struct
            d = pe.get_data(e.OffsetToData, e.Size)
            st, ex, n, x, y, cx, cy = struct.unpack_from('<IIHhhhh', d, 0)
            o = 18
            menu, o = rd(d, o)
            cls, o = rd(d, o)
            title, o = rd(d, o)
            font = None
            if st & 0x40:
                sz = struct.unpack_from('<H', d, o)[0]
                o += 2
                font, o = rd(d, o)
                font = (sz, font)
            print('DIALOG %d style %08x ex %08x n %d pos %d,%d size %d x %d title %r font %r' % (r.id, st, ex, n, x, y, cx, cy, title, font))
            for i in range(n):
                o = (o + 3) & ~3
                hs, hex_, px, py, pw, ph, cid = struct.unpack_from('<IIhhhhH', d, o)
                o += 18
                c, o = rd(d, o)
                tx, o = rd(d, o)
                ex_n = struct.unpack_from('<H', d, o)[0]
                o += 2 + ex_n
                print('  id %-5d cls %-8s style %08x pos %3d,%3d size %3d x %3d text %r' % (cid, c if isinstance(c, str) else hex(c), hs, px, py, pw, ph, tx))
