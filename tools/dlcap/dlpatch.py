"""Build a display-list-logging COPY of the original FS1 FS.EXE (never touches the source).

  python dlpatch.py SRC_FS.EXE OUT_FS.EXE [GAME 1|2]

Adds one RWX section `.dlog` (stubs + a 8192 x 128 byte ring) and redirects the entry of the draw / play primitives to a stub that appends a
record to the ring and then runs the stolen instructions and jumps back.  Guest layout (FS1, image base 0x400000):

  SEC+0x0      u32 head (number of records written, never wraps)
  SEC+0x100..  stubs
  SEC+0x10000  ring, record i at  RING + (i & 0x1fff) * 128

Record: u32 tag, u32 a1..a7, then a 96 byte NUL terminated string (text / wave name).  Tags and their arguments:

  1 FRAME  present 0x40934e   a1 map no [0x45cfb8], a2 scroll x [0x45ccb0], a3 scroll y [0x45ccb4], a4 mode [0x45de6c]
  2 SPRITE 0x435930           a1 dst surface, a2 x, a3 y, a4 flags (1 H flip, 2 V flip), a5 APD row (1 based), a6 pattern (local)
  3 TEXT   0x43d654           a1 dst surface, a2 x, a3 y, string = the text (format string of wvsprintfA)
  4 FACE   0x43879b           a1 face id, a2 expression (0 = 'a'), a3 top flag
  5 PAL    0x4087e6           a1 src, a2 start, a3 count, a4 level, a5 async
  6 BGM    0x41606e           a1 bgm number (< 0 stop)
  7 WAVE   0x409df0           string = wave path, a1 arg 2, a2 arg 3
  9 BOX    0x41598a           ornate frame: a1 surface, a2 x, a3 y, a4 width cells, a5 height cells
  11 SE_N  0x425764           the "(n)" sound events of the APD scripts (find / load WAVE/BATTLEnn.WAV): a1 = n
  12 LOADWAVE 0x40a14b        LoadWave(path): the spell / effect buffers of their own (the port logs them as WAVE plays): string = wave path
  10 PANEL 0x436d31           unit info panel: a1 screen x of the cursor tile
  8 SPRITE 0x434c9c           the unit / script sprite instance draw: a1 global pattern index, a2 frame base, a3 flags (1 H, 2 V), a4 x, a5 y,
                              a6 level (word, 8 = not drawn), a7 target surface [0x45f854]
"""
import os
import struct
import sys

IMG = 0x400000
RING_N = 16384
REC = 128
SEC_VSIZE = 0x10000 + RING_N * REC

# tag -> (function VA, stolen byte count, args [(index of the stack arg 1.., or ('g', global VA))], string arg index or None)
HOOKS1 = {
    1: (0x40934e, 6, [('g', 0x45cfb8), ('g', 0x45ccb0), ('g', 0x45ccb4), ('g', 0x45de6c)], None),
    2: (0x435930, 9, [1, 2, 3, 4, 5, 6], None),
    3: (0x43d654, 9, [1, 2, 3], 5),
    4: (0x43879b, 6, [1, 2, 3], None),
    5: (0x4087e6, 6, [1, 2, 3, 4, 5], None),
    6: (0x41606e, 8, [1], None),
    7: (0x409df0, 6, [2, 3], 1),
    8: (0x434c9c, 6, [1, 2, 3, 4, 5, 6, ('g', 0x45f854)], None),
    9: (0x41598a, 6, [1, 2, 3, 4, 5], None),
    10: (0x436d31, 9, [1], None),
    12: (0x40a14b, 6, [], 1),
}
# FS2: the same functions found by tools/dlcap/fs2find.py (masked code bytes) and by their callers; the text function has one more argument
HOOKS2 = {
    1: (0x409aea, 6, [('g', 0x46f188), ('g', 0x46f0e0), ('g', 0x46f0e4), ('g', 0x47020c)], None),
    2: (0x43cd09, 6, [1, 2, 3, 4, 5, 6], None),
    3: (0x4457a4, 9, [1, 2, 3], 6),
    4: (0x4404ef, 6, [1, 2, 3], None),
    5: (0x408df0, 6, [1, 2, 3, 4, 5], None),
    6: (0x41d206, 8, [1], None),
    7: (0x40e010, 6, [2, 3], 1),
    8: (0x43c70e, 6, [1, 2, 3, 4, 5, 6, ('g', 0x471608)], None),
    9: (0x41c8f6, 6, [1, 2, 3, 4, 5], None),
    10: (0x43ea2e, 9, [1], None),
    11: (0x42d637, 7, [1], None),
    12: (0x40e43a, 6, [], 1),
}
HOOKS = HOOKS1
ROWS_PTR = {1: 0x45ee10, 2: 0x4711b8}


class Asm:
    def __init__(self, base):
        self.b = bytearray()
        self.base = base

    def va(self):
        return self.base + len(self.b)

    def emit(self, *bs):
        for x in bs:
            self.b += bytes(x) if isinstance(x, (bytes, bytearray, list, tuple)) else bytes([x])


def stub(a, tag, fva, nsteal, args, stridx, head, ring, stolen, target=0):
    start = a.va()
    a.emit(0x9C, 0x60)                                   # pushfd, pushad
    a.emit(0x8B, 0x1D, struct.pack('<I', head))          # mov ebx, [head]
    a.emit(0x81, 0xE3, struct.pack('<I', RING_N - 1))    # and ebx, N-1
    a.emit(0xC1, 0xE3, 0x07)                             # shl ebx, 7
    a.emit(0x81, 0xC3, struct.pack('<I', ring))          # add ebx, ring
    a.emit(0xC7, 0x03, struct.pack('<I', tag))           # mov dword [ebx], tag
    for i, src in enumerate(args):
        if isinstance(src, tuple):
            a.emit(0xA1, struct.pack('<I', src[1]))      # mov eax, [abs]
            # movzx for 16-bit globals is not needed: the upper half is read too, the host masks by the known width
        else:
            off = 36 + 4 * src                           # [esp + 36 + 4k]
            a.emit(0x8B, 0x44, 0x24, off) if off < 128 else a.emit(0x8B, 0x84, 0x24, struct.pack('<I', off))
        a.emit(0x89, 0x43, 4 * (i + 1))                  # mov [ebx + 4(i+1)], eax
    # string area ebx+32..: always terminate it
    a.emit(0xC6, 0x43, 0x20, 0x00)                       # mov byte [ebx+32], 0
    if stridx:
        off = 36 + 4 * stridx
        a.emit(0x8B, 0x74, 0x24, off)                    # mov esi, [esp+off]
        a.emit(0x85, 0xF6)                               # test esi, esi
        a.emit(0x74, 0x14)                               # jz skip the 20 byte copy loop
        a.emit(0x8D, 0x7B, 0x20)                         # lea edi, [ebx+32]
        a.emit(0xB9, struct.pack('<I', 95))              # mov ecx, 95
        # loop:
        a.emit(0xAC)                                     # lodsb
        a.emit(0xAA)                                     # stosb
        a.emit(0x84, 0xC0)                               # test al, al
        a.emit(0x74, 0x06)                               # jz done (past dec, jnz and the terminator store)
        a.emit(0x49)                                     # dec ecx
        a.emit(0x75, 0xF7)                               # jnz loop (back 9 bytes... patched below)
        a.emit(0xC6, 0x07, 0x00)                         # mov byte [edi], 0   (only reached when ecx hit 0)
    a.emit(0xFF, 0x05, struct.pack('<I', head))          # inc dword [head]
    a.emit(0x61, 0x9D)                                   # popad, popfd
    a.emit(stolen)
    jmp_from = a.va() + 5
    a.emit(0xE9, struct.pack('<i', (target if nsteal == 'call' else fva + nsteal) - jmp_from))
    return start


def build(src, dst, game=1):
    hooks = dict(HOOKS1 if game == 1 else HOOKS2)
    for t in os.environ.get('DL_SKIP_TAGS', '').split(','):
        if t:
            hooks.pop(int(t), None)
    d = bytearray(open(src, 'rb').read())
    pe = struct.unpack_from('<I', d, 0x3C)[0]
    assert d[pe:pe + 4] == b'PE\0\0'
    nsec = struct.unpack_from('<H', d, pe + 6)[0]
    opt = pe + 24
    assert struct.unpack_from('<H', d, opt)[0] == 0x10B
    falign = struct.unpack_from('<I', d, opt + 36)[0]
    salign = struct.unpack_from('<I', d, opt + 32)[0]
    soi = struct.unpack_from('<I', d, opt + 56)[0]
    assert struct.unpack_from('<I', d, opt + 28)[0] == IMG and falign == salign == 0x1000
    secs = opt + struct.unpack_from('<H', d, pe + 20)[0]
    last = secs + 0x28 * (nsec - 1)
    new = secs + 0x28 * nsec
    assert all(x == 0 for x in d[new:new + 0x28]), 'no room for a section header'
    sec_va = (soi + salign - 1) // salign * salign
    assert sec_va == soi
    head = IMG + sec_va
    ring = head + 0x10000
    a = Asm(head + 0x100)
    jumps = []
    for tag, (fva, n, args, stridx) in sorted(hooks.items()):
        fo = fva - IMG                                    # file offset == RVA for this exe (file align == section align, raw == va)
        if n == 'call':                                   # a call site (`call rel32`) is redirected to the stub, which jumps on to the callee
            assert d[fo] == 0xE8
            target = fva + 5 + struct.unpack_from('<i', d, fo + 1)[0]
            s = stub(a, tag, fva, n, args, stridx, head, ring, b'', target)
            jumps.append((fo, n, s, fva))
            continue
        stolen = bytes(d[fo:fo + n])
        s = stub(a, tag, fva, n, args, stridx, head, ring, stolen)
        jumps.append((fo, n, s, fva))
    code = bytes(a.b)
    # fix the string copy loop: 'jnz loop' displacement was emitted as 0xF7 = -9: lodsb..jnz = 1+1+2+2+1+2 = 9 bytes -> back to lodsb. ok.
    raw_size = (0x100 + len(code) + falign - 1) // falign * falign
    sec_raw = bytearray(raw_size)
    sec_raw[0x100:0x100 + len(code)] = code
    # patch the entries: jmp stub + nops
    for fo, n, s, fva in jumps:
        rel = s - (fva + 5)
        if n == 'call':
            d[fo:fo + 5] = bytes([0xE8]) + struct.pack('<i', rel)
            continue
        d[fo:fo + n] = b'\xE9' + struct.pack('<i', rel) + b'\x90' * (n - 5)
    # section header
    struct.pack_into('<8sIIIIIIHHI', d, new, b'.dlog', SEC_VSIZE, sec_va, raw_size, len(d), 0, 0, 0, 0, 0xE0000020)
    assert len(d) % falign == 0
    d += sec_raw
    struct.pack_into('<H', d, pe + 6, nsec + 1)
    struct.pack_into('<I', d, opt + 56, (sec_va + SEC_VSIZE + salign - 1) // salign * salign)
    struct.pack_into('<I', d, opt + 4, struct.unpack_from('<I', d, opt + 4)[0] + raw_size)   # SizeOfCode: informational
    open(dst, 'wb').write(d)
    return head, ring, len(code)


if __name__ == '__main__':
    h, r, n = build(sys.argv[1], sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    print('section VA 0x%x head 0x%x ring 0x%x stub bytes %d' % (h, h, r, n))
