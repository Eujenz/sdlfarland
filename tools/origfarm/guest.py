"""Guest-time clock and a fast change poller for a running Win95 guest.

The guest's millisecond counter (the Win95 VMM system time that timeGetTime / GetTickCount are built on) lives in guest RAM at a
fixed physical address once Win95 is up.  Reading it together with a game word gives every observation a GUEST timestamp, so a
measurement no longer depends on how fast the host runs the emulation (fast forward, other instances, a busy host).

`find_clock(mem)` finds it (known addresses first, else a two-sample scan of all 128 MB for a dword that grows by 1000 per second).
`Poller` reads watched game words + the clock in a tight loop and keeps (guest_ms, host_s, values) every time a value changes.
"""
import struct
import threading
import time

import numpy as np

KNOWN = (0x4ff0fc, 0x3a8a70, 0x50001c)      # physical addresses seen in this image (checked first)


def _rate(mem, addr, sec=0.4):
    a = mem.phys_u32(addr)
    t0 = time.perf_counter()
    time.sleep(sec)
    b = mem.phys_u32(addr)
    t1 = time.perf_counter()
    if a is None or b is None:
        return None
    return ((b - a) & 0xffffffff) / (t1 - t0)


def find_clock(mem, known=KNOWN, scan=True):
    """physical address of a u32 that counts guest milliseconds, or None.  Rate (counts per host second) must be near 1000
    in real time and more than that under fast forward, so the test is: positive, steady growth that is a multiple of 1."""
    for addr in known:
        r = _rate(mem, addr)
        if r and 800 < r < 40000:
            r2 = _rate(mem, addr)
            if r2 and 0.5 < r2 / r < 2.0:
                return addr
    if not scan:
        return None
    size = 128 << 20

    def dump():
        b = mem._rpm(mem.base + 0x20, size)
        return np.frombuffer(b[:len(b) // 4 * 4], dtype=np.uint32).astype(np.int64), time.perf_counter()
    a, ta = dump()
    time.sleep(0.5)
    b, tb = dump()
    time.sleep(1.0)
    c, tc = dump()
    d1, d2 = b - a, c - b
    dt1, dt2 = tb - ta, tc - tb
    sel = np.where((d1 > 1000 * dt1 * 0.6) & (d1 < 1000 * dt1 * 6) & (d2 > 1000 * dt2 * 0.6) & (d2 < 1000 * dt2 * 6) &
                   (np.abs(d2 / dt2 - d1 / dt1) < 0.25 * d1 / dt1))[0]
    return int(sel[0]) * 4 if len(sel) else None


class Poller(threading.Thread):
    """watch = {name: ('u32'|'u16'|'i16', virtual address)}.  `rows` gets (host_s, guest_ms, {name: value}) whenever a value changes;
    the first row is the state at the start.  `clock_addr` physical (find_clock)."""

    def __init__(self, mem, clock_addr, watch, sleep=None):
        super().__init__(daemon=True)
        if sleep is None:      # V32: ORIGFARM_POLL_MS = pause between polls (default 0.5 ms; a longer pause costs host CPU less, window ms stay exact to that pause)
            sleep = float(__import__('os').environ.get('ORIGFARM_POLL_MS', '0.5')) / 1000.0
        self.mem, self.clk, self.watch, self.sleep = mem, clock_addr, watch, sleep
        self.rows = []
        self.stop_ev = threading.Event()
        self.t0 = time.perf_counter()
        self.reads = 0
        self.errors = 0
        self.fmt = {'u32': '<I', 'u16': '<H', 'i16': '<h'}
        self.size = {'u32': 4, 'u16': 2, 'i16': 2}
        self.hook = None             # callable(row) invoked for every new row (e.g. frame triggers), runs in the poller thread

    def now_ms(self):
        return self.mem.phys_u32(self.clk)

    def run(self):
        last = None
        m = self.mem
        while not self.stop_ev.is_set():
            try:
                g = m.phys_u32(self.clk)
                vals = {}
                for k, (ty, va) in self.watch.items():
                    vals[k] = struct.unpack(self.fmt[ty], m.read(va, self.size[ty]))[0]
                self.reads += 1
            except Exception:
                self.errors += 1
                time.sleep(0.01)
                continue
            if vals != last:
                row = (time.perf_counter() - self.t0, g, dict(vals))
                self.rows.append(row)
                last = vals
                if self.hook:
                    try:
                        self.hook(row)
                    except Exception:
                        pass
            if self.sleep:
                time.sleep(self.sleep)

    def stop(self):
        self.stop_ev.set()
        self.join(2)
