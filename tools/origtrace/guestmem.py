"""Read (and, for speed-ups, write) the Win95 guest's memory from the DOSBox host process.

The DOSBox process owns one big committed region = guest physical RAM (memsize=128), starting 0x20 bytes after the
region base (heap header).  FS.EXE virtual addresses are translated by locating the process' page table by content:
find the physical pages holding FS.EXE .text pages, then the 4 KB page whose PTE (index (va>>12)&0x3ff) points at them
is the page table of 0x400000..0x7fffff; the page whose PDE[1] points at that table is the page directory, which
translates every other address (heap buffers, DirectDraw surfaces ...).  Re-derive after every game launch."""
import ctypes
import ctypes.wintypes as W
import struct
import time

k32 = ctypes.WinDLL('kernel32', use_last_error=True)
k32.OpenProcess.restype = W.HANDLE
k32.OpenProcess.argtypes = [W.DWORD, W.BOOL, W.DWORD]
k32.ReadProcessMemory.argtypes = [W.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t,
                                  ctypes.POINTER(ctypes.c_size_t)]
k32.WriteProcessMemory.argtypes = [W.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t,
                                   ctypes.POINTER(ctypes.c_size_t)]


class MBI(ctypes.Structure):
    _fields_ = [('Base', ctypes.c_void_p), ('AllocBase', ctypes.c_void_p), ('AllocProt', W.DWORD), ('pad', W.DWORD),
                ('Size', ctypes.c_size_t), ('State', W.DWORD), ('Protect', W.DWORD), ('Type', W.DWORD),
                ('pad2', W.DWORD)]


k32.VirtualQueryEx.argtypes = [W.HANDLE, ctypes.c_void_p, ctypes.POINTER(MBI), ctypes.c_size_t]


class GuestMem:
    def __init__(self, pid, writable=False):
        self.pid = pid
        access = 0x0410 | (0x0028 if writable else 0)   # QUERY_INFORMATION | VM_READ (| VM_WRITE | VM_OPERATION)
        self.h = k32.OpenProcess(access, False, pid)
        if not self.h:
            raise OSError('OpenProcess %d failed' % ctypes.get_last_error())
        self.base = self.size = 0
        self.pt = self.pd = None
        self._find_region()
        self._buf4 = ctypes.create_string_buffer(8)

    # --- host access -------------------------------------------------------------------------------------------
    def _rpm(self, addr, n):
        buf = ctypes.create_string_buffer(n)
        got = ctypes.c_size_t()
        if not k32.ReadProcessMemory(self.h, addr, buf, n, ctypes.byref(got)):
            return None
        return buf.raw[:got.value]

    def _find_region(self):
        a, m = 0, MBI()
        best = None
        while k32.VirtualQueryEx(self.h, a, ctypes.byref(m), ctypes.sizeof(m)):
            if m.State == 0x1000 and m.Size >= 64 << 20 and (best is None or m.Size > best[1]):
                best = (m.Base, m.Size)
            a = (m.Base or 0) + m.Size
        if not best:
            raise RuntimeError('guest RAM region not found')
        self.base, self.size = best

    def phys_read(self, p, n):
        return self._rpm(self.base + 0x20 + p, n)

    def phys_u32(self, p):
        b = self._rpm(self.base + 0x20 + p, 4)
        return struct.unpack('<I', b)[0] if b and len(b) == 4 else None

    def phys_write(self, p, data):
        got = ctypes.c_size_t()
        return bool(k32.WriteProcessMemory(self.h, self.base + 0x20 + p, data, len(data), ctypes.byref(got)))

    # --- page table discovery ----------------------------------------------------------------------------------
    def locate(self, exe_path, pages=range(6, 14)):
        """Find the page table / directory of the process running exe_path (an FS.EXE, for its .text pages)."""
        ram = self._rpm(self.base, self.size)
        pe = open(exe_path, 'rb').read()
        off = struct.unpack_from('<I', pe, 0x3c)[0]
        nsec = struct.unpack_from('<H', pe, off + 6)[0]
        opt = struct.unpack_from('<H', pe, off + 20)[0]
        imgbase = struct.unpack_from('<I', pe, off + 52)[0]
        s = off + 24 + opt
        vsz, va, rsz, raw = struct.unpack_from('<IIII', pe, s + 8)       # first section = .text
        known = {}
        for pg in pages:
            page = pe[raw + pg * 4096: raw + pg * 4096 + 4096]
            if len(page) < 4096 or page == b'\0' * 4096:
                continue
            hits = []
            i = ram.find(page)
            while i >= 0 and len(hits) < 64:
                if i % 4096 == 0x20:
                    hits.append(i - 0x20)
                i = ram.find(page, i + 1)
            if hits:
                known[imgbase + va + pg * 4096] = set(hits)
        if not known:
            return False
        cands = None
        npages = (len(ram) - 0x20) // 4096
        votes = {}
        for vaddr, phys in known.items():
            idx = (vaddr >> 12) & 0x3ff
            for p in range(0, npages * 4096, 4096):
                e = struct.unpack_from('<I', ram, p + 0x20 + idx * 4)[0]
                if (e & 1) and (e & ~0xfff) in phys:
                    votes[p] = votes.get(p, 0) + 1
        # a relaunched game can have one .text page that differs from the file (V2): accept the page table that matches most
        # of the known pages (all but one at most)
        best = max(votes.values()) if votes else 0
        cands = {p for p, v in votes.items() if v == best} if best >= max(2, len(known) - 1) else set()
        if not cands:
            return False
        self.cands = sorted(cands)
        self.ram_pd = {}
        for p in range(0, npages * 4096, 4096):
            e = struct.unpack_from('<I', ram, p + 0x20 + 4)[0]       # PDE[1] covers 0x400000..0x7fffff
            if (e & 1) and (e & ~0xfff) in cands and p != (e & ~0xfff):
                self.ram_pd.setdefault(e & ~0xfff, p)
        self.imgbase = imgbase
        self.use(0)
        return True

    def use(self, i):
        """V3: several page tables can match (stale copies of the exe image); pick the i-th candidate"""
        self.pt = self.cands[i % len(self.cands)]
        self.pd = self.ram_pd.get(self.pt)

    # --- virtual access ------------------------------------------------------------------------------------------
    def v2p(self, va):
        if self.pd is None or (self.pt is not None and 0x400000 <= va < 0x800000 and getattr(self, 'pt_first', False)):
            # V25: during a modal dialog the page directory is not found by content (zeros everywhere); the page table of the exe image
            # (0x400000..0x7fffff) is still enough for every static / .data / .bss address
            if self.pt is not None and 0x400000 <= va < 0x800000:
                pte = self.phys_u32(self.pt + ((va >> 12) & 0x3ff) * 4)
                if pte is None or not (pte & 1):
                    return None
                return (pte & ~0xfff) | (va & 0xfff)
            return None
        pde = self.phys_u32(self.pd + ((va >> 22) & 0x3ff) * 4)
        if pde is None or not (pde & 1):
            return None
        if pde & 0x80:                                                # 4 MB page
            return (pde & 0xffc00000) | (va & 0x3fffff)
        pte = self.phys_u32((pde & ~0xfff) + ((va >> 12) & 0x3ff) * 4)
        if pte is None or not (pte & 1):
            return None
        return (pte & ~0xfff) | (va & 0xfff)

    def read(self, va, n, strict=False):
        """Read n bytes at guest virtual address va (page by page); unmapped pages come back as zeros (strict: raise)."""
        out = []
        while n > 0:
            chunk = min(n, 0x1000 - (va & 0xfff))
            p = self.v2p(va)
            for _try in range(6):          # V3: a page can be unmapped for a moment (guest working-set trimming)
                if p is not None:
                    break
                time.sleep(0.02)
                p = self.v2p(va)
            d = self.phys_read(p, chunk) if p is not None else None
            if strict and not (d and len(d) == chunk):
                raise IOError('unmapped guest page at %#x' % va)
            out.append(d if d and len(d) == chunk else b'\0' * chunk)
            va += chunk
            n -= chunk
        return b''.join(out)

    def u8(self, va): return self.read(va, 1)[0]
    def u16(self, va): return struct.unpack('<H', self.read(va, 2))[0]
    def i16(self, va): return struct.unpack('<h', self.read(va, 2))[0]
    def u32(self, va): return struct.unpack('<I', self.read(va, 4))[0]
    def i32(self, va): return struct.unpack('<i', self.read(va, 4))[0]

    def cstr(self, va, maxn=256):
        d = self.read(va, maxn)
        i = d.find(b'\0')
        return d if i < 0 else d[:i]

    def write(self, va, data):
        """Write bytes (speed-ups only: e.g. clear the script wait deadline)."""
        ok = True
        while data:
            chunk = min(len(data), 0x1000 - (va & 0xfff))
            p = self.v2p(va)
            if p is None:
                return False
            ok &= self.phys_write(p, data[:chunk])
            va += chunk
            data = data[chunk:]
        return ok

    def close(self):
        if self.h:
            k32.CloseHandle(self.h)
            self.h = None
