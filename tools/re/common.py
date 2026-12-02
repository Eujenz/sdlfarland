import pefile, re, sys, struct
from capstone import *
import os
# Set FS_EXE to analyse the FS2 executable instead of FS1.
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import fsroot
EXE = os.environ.get("FS_EXE", os.path.join(fsroot.gamedata(), 'FS', 'FS.EXE'))
def load(path=EXE):
    pe = pefile.PE(path)
    return pe
class Img:
    def __init__(self, path=EXE):
        self.pe = pefile.PE(path)
        self.base = self.pe.OPTIONAL_HEADER.ImageBase
        self.data = self.pe.get_memory_mapped_image()
        self.md = Cs(CS_ARCH_X86, CS_MODE_32)
        self.md.detail = False
        self.imports = {}
        for e in getattr(self.pe, 'DIRECTORY_ENTRY_IMPORT', []):
            for i in e.imports:
                self.imports[i.address] = (e.dll.decode(), i.name.decode() if i.name else 'ord%d' % i.ordinal)
        self.text = None
        for s in self.pe.sections:
            if s.Characteristics & 0x20000000 and self.text is None:
                self.text = (self.base + s.VirtualAddress, s.Misc_VirtualSize)
    def rva(self, va): return va - self.base
    def read(self, va, n): return self.data[va-self.base: va-self.base+n]
    def cstr(self, va, maxn=300):
        b = self.read(va, maxn); i = b.find(b'\0'); return b[:i if i>=0 else maxn]
    def dis(self, va, n=60, stop_ret=True):
        out = []
        code = self.read(va, n*8)
        for ins in self.md.disasm(code, va):
            out.append(ins)
            if len(out) >= n: break
        return out
    def fmt(self, va, n=60):
        lines=[]
        for ins in self.dis(va, n):
            ops = ins.op_str
            m = re.search(r'dword ptr \[0x([0-9a-f]+)\]', ops)
            note=''
            if m:
                a=int(m.group(1),16)
                if a in self.imports: note=' ; '+self.imports[a][1]
            lines.append("%08x  %-6s %s%s" % (ins.address, ins.mnemonic, ops, note))
        return "\n".join(lines)
