"""Host side of the original's display-list capture: polls the ring that the patched FS.EXE (dlpatch.py) fills in guest RAM.

DLPoller(mem).start() ... .stop() -> list of (host_seconds, tag, [a1..a7], text_bytes).  Needs a GuestMem whose page table is located
(GuestMem.locate with the PATCHED exe: the hooked code pages differ from the original file)."""
import struct
import threading
import time

HEAD = 0x472000
RING = 0x482000
N = 16384
REC = 128


class DLPoller(threading.Thread):
    def __init__(self, mem, hz=400, game=1, head=HEAD):
        super().__init__(daemon=True)
        self.head, self.ring, self.rows_ptr = head, head + 0x10000, {1: 0x45ee10, 2: 0x4711b8}[game]
        self.m, self.dt = mem, 1.0 / hz
        self.recs = []
        self.lost = 0
        self.polls = 0
        self.stop_flag = False
        self.t0 = time.perf_counter()

    def _phys(self, va):
        m = self.m
        pte = m.phys_u32(m.pt + ((va >> 12) & 0x3ff) * 4)
        if pte is None or not (pte & 1):
            return None
        return (pte & ~0xfff) | (va & 0xfff)

    def _read(self, va, n):
        out = b''
        while n > 0:
            c = min(n, 0x1000 - (va & 0xfff))
            p = self._phys(va)
            if p is None:
                return None
            d = self.m.phys_read(p, c)
            if not d or len(d) != c:
                return None
            out += d
            va += c
            n -= c
        return out

    def _rows(self):
        """b'nf.np.na,...' of the loaded-APD rows (row r, 1 based = entry r-1): [0x45ee10] -> 0xe bytes {frame_base, nframes, pattern_base, npatterns, anim_base, nanims, valid}"""
        p = self._read(self.rows_ptr, 4)
        if not p:
            return b''
        base = struct.unpack('<I', p)[0]
        raw = self.m.read(base, 0xe * 96) if base else b''
        out = []
        for i in range(96):
            fb, nf, pb, npat, ab, na, v = struct.unpack_from('<7H', raw, i * 0xe)
            out.append(b'%d.%d.%d.%d' % (nf, npat, na, pb) if v else b'-')
        return b','.join(out)

    def _rows(self):
        """b'nf.np.na.pattern_base,...' per loaded-APD row ([0x45ee10], 0xe bytes each: frame_base, nframes, pattern_base, npatterns, anim_base, nanims, valid)"""
        p = self._read(self.rows_ptr, 4)
        base = struct.unpack('<I', p)[0] if p else 0
        raw = self.m.read(base, 0xe * 96) if base else b''
        out = []
        for i in range(len(raw) // 0xe):
            fb, nf, pb, npat, ab, na, v = struct.unpack_from('<7H', raw, i * 0xe)
            out.append(b'%d.%d.%d.%d' % (nf, npat, na, pb) if v else b'-')
        return b','.join(out)

    def run(self):
        last = 0
        while not self.stop_flag:
            t = time.perf_counter()
            self.polls += 1
            h = self._read(self.head, 4)
            if h is not None:
                head = struct.unpack('<I', h)[0]
                if head < last:          # the game restarted (ring reset)
                    last = 0
                if head - last > N:
                    self.lost += head - last - N
                    last = head - N
                while last < head:
                    n = min(head - last, N - (last & (N - 1)), 32)
                    d = self._read(self.ring + (last & (N - 1)) * REC, n * REC)
                    if d is None:
                        break
                    rows = None
                    for i in range(n):
                        r = d[i * REC:(i + 1) * REC]
                        tag = struct.unpack_from('<I', r, 0)[0]
                        a = list(struct.unpack_from('<7i', r, 4))
                        s = r[32:].split(b'\0')[0]
                        if tag in (2, 8):   # the loaded-APD row table can change under a row number: snapshot it with the batch
                            if rows is None:
                                rows = self._rows()
                            s = rows
                        self.recs.append((t - self.t0, tag, a, s))
                    last += n
            dt = self.dt - (time.perf_counter() - t)
            if dt > 0:
                time.sleep(dt)

    def stop(self):
        self.stop_flag = True
        self.join(2)
        return self.recs
