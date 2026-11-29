"""Contact sheet of 24/32-bit BMP frames cropped around (cx,cy): bmp_sheet.py out.png cx cy w h cols scale f1.bmp f2.bmp ..."""
import sys, struct, zlib
def rd(p):
    d = open(p, 'rb').read()
    off = struct.unpack('<I', d[10:14])[0]
    w, h = struct.unpack('<ii', d[18:26]); bpp = struct.unpack('<H', d[28:30])[0]
    bp = bpp // 8; row = (w * bp + 3) & ~3; flip = h > 0; h = abs(h)
    rows = []
    for y in range(h):
        sy = h - 1 - y if flip else y
        r = d[off + sy * row: off + sy * row + w * bp]
        rows.append([(r[i * bp + 2], r[i * bp + 1], r[i * bp]) for i in range(w)])
    return w, h, rows
def main():
    out = sys.argv[1]; cx, cy, cw, ch, cols, sc = map(int, sys.argv[2:8]); files = sys.argv[8:]
    n = len(files); rowsn = (n + cols - 1) // cols
    dv = -sc if sc < 0 else 1; sc = 1 if sc < 0 else sc
    cw0, ch0 = cw, ch; cw //= dv; ch //= dv
    W = cols * cw * sc; H = rowsn * ch * sc
    img = [[(40, 40, 40)] * W for _ in range(H)]
    for i, f in enumerate(files):
        w, h, rows = rd(f)
        ox = (i % cols) * cw * sc; oy = (i // cols) * ch * sc
        for y in range(ch * sc):
            sy = cy - ch0 // 2 + (y // sc) * dv
            if not 0 <= sy < h: continue
            line = rows[sy]
            for x in range(cw * sc):
                sx = cx - cw0 // 2 + (x // sc) * dv
                if 0 <= sx < w: img[oy + y][ox + x] = line[sx]
        for x in range(cw * sc): img[oy][ox + x] = (255, 0, 0)
        for y in range(ch * sc): img[oy + y][ox] = (255, 0, 0)
    raw = b''.join(b'\0' + bytes(c for px in r for c in px) for r in img)
    def ch_(t, d): c = struct.pack('>I', len(d)) + t + d; return c + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    open(out, 'wb').write(b'\x89PNG\r\n\x1a\n' + ch_(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)) + ch_(b'IDAT', zlib.compress(raw, 6)) + ch_(b'IEND', b''))
main()
