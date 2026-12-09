"""Find the FS2 address of an FS1 function by its masked code bytes (operands that are addresses or call / jump displacements are wildcards).
   python fs2find.py ADDR [ADDR ...]   (FS1 virtual addresses in hex)"""
import re
import sys
import capstone
import pefile

sys.path.insert(0, __file__.rsplit('dlcap', 1)[0])
import fsroot  # noqa


def load(p):
    pe = pefile.PE(p)
    return pe.get_memory_mapped_image(), pe.OPTIONAL_HEADER.ImageBase


def pattern(img, base, va, ninsn=24):
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.detail = True
    off = va - base
    out = b''
    n = 0
    for i in md.disasm(img[off:off + 400], va):
        raw = bytearray(i.bytes)
        mask = bytearray(b'\xff' * len(raw))
        enc = i.disp_offset, i.imm_offset
        for o, sz in ((i.disp_offset, i.disp_size), (i.imm_offset, i.imm_size)):
            if o and sz == 4:
                v = int.from_bytes(raw[o:o + 4], 'little', signed=False)
                if 0x400000 <= v < 0x500000 or i.mnemonic in ('call', 'jmp', 'je', 'jne', 'jg', 'jl', 'jge', 'jle', 'ja', 'jb', 'jae', 'jbe'):
                    mask[o:o + 4] = b'\0\0\0\0'
        if i.mnemonic in ('call', 'jmp') and len(raw) == 5:
            mask[1:5] = b'\0' * 4
        out += b''.join((re.escape(bytes([b])) if m else b'.') for b, m in zip(raw, mask)) if False else b''
        out += b''.join(re.escape(bytes([b])) if m else b'.' for b, m in zip(raw, mask))
        n += 1
        if n >= ninsn:
            break
    return out


if __name__ == '__main__':
    g = fsroot.gamedata()
    i1, b1 = load(g + '/FS/FS.EXE')
    i2, b2 = load(g + '/FS2/FS.EXE')
    for a in sys.argv[1:]:
        va = int(a, 16)
        for n in (24, 16, 10):
            pat = re.compile(pattern(i1, b1, va, n), re.S)
            hits = [b2 + m.start() for m in pat.finditer(i2)]
            if len(hits) == 1:
                break
        print(a, '->', [hex(h) for h in hits[:4]], 'insns', n)
