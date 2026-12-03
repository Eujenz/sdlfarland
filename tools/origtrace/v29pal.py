"""V29: high-rate poll of the guest's working palette (FS1 0x4512d4, 4 bytes per entry, +0 b +1 g +2 r as 0x4087e6 stores them) while a self-centred
FS1 spell runs (spell 9 PHOENIX lifts entries 0x20..0xd0 to (v + 192) / 2).

  python v29pal.py --game 1 --inst N --steps S --layout L --out OUT --only 3      (v15drive.py arguments)

<out>.pal.jsonl gets a record whenever one of the watched entries (0x08, 0x20, 0x40, 0x60, 0x90, 0xb0, 0xd0, 0xf0) changes: {t (host s), step,
w: [32-bit words]}.  No sleep in the loop (a read is a few tens of microseconds), plus the effect buffer word of v18poll so that the record
can be placed against the effect."""
import json
import os
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v13drive  # noqa: E402
import v15drive  # noqa: E402
import v18poll  # noqa: E402

PAL = 0x4512d4
ENTRIES = (0x08, 0x20, 0x40, 0x60, 0x90, 0xb0, 0xd0, 0xf0)
OUT = None
for i, x in enumerate(sys.argv):
    if x == '--out':
        OUT = sys.argv[i + 1]


class PalOrig(v18poll.PollOrig):
    def __init__(self, *a, **k):
        super().__init__(*a, **k)
        self.palf = open(OUT + '.pal.jsonl', 'a')
        self.pth2 = threading.Thread(target=self._pal, daemon=True)
        self.pth2.start()

    def _pal(self):
        last = None
        t0 = time.perf_counter()
        nread = 0
        while not self.pstop.is_set():
            try:
                w = tuple(self.m.u32(PAL + 4 * e) for e in ENTRIES) + (self.m.u32(v18poll.BUF[v18poll.GAME]),)
            except Exception:
                time.sleep(0.01)
                continue
            nread += 1
            if w != last:
                self.palf.write(json.dumps(dict(t=round(time.perf_counter() - t0, 5), step=self.step, w=list(w), n=nread)) + '\n')
                self.palf.flush()
                last = w


v13drive.Orig = PalOrig

if __name__ == '__main__':
    v15drive.main()
