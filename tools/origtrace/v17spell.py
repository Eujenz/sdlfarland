"""V17 / V11: when does the ORIGINAL end a spell effect that is gated by its WAV?  (v13drive.py with a 200 Hz side poller)

  python v17spell.py --inst 101 --steps out/v17/l14_steps.json --layout out/v17/l14_SAVE30.DAT --out out/v17/o14 --only 1,4,5

Same arguments as v13drive.py (it IS v13drive.main with a poller thread added to its Orig class).  The poller logs a record whenever one of
  spell wave buffer pointer (FS2 0x47010c; non-zero from the effect setup 0x422e3f until the end gate 0x428b11 releases it),
  battle mode word 0x47020c, `ui()`, step number
changes, with the host time (perf_counter): <out>.poll.jsonl.  The spell effect window of a step = first record with buf != 0 to the
first later record with buf == 0.  The end gate keeps the spell alive while the buffer is still playing (status & DSBSTATUS_PLAYING)."""
import json
import os
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v13drive  # noqa: E402

BUF = 0x47010c
MODEW = 0x47020c


class PollOrig(v13drive.Orig):
    def __init__(self, *a, **k):
        super().__init__(*a, **k)
        out = None
        for i, x in enumerate(sys.argv):
            if x == '--out' and i + 1 < len(sys.argv):
                out = sys.argv[i + 1]
        self.pf = open(out + '.poll.jsonl', 'a')
        self.pstop = threading.Event()
        self.pth = threading.Thread(target=self._poll, daemon=True)
        self.pth.start()

    def _poll(self):
        last = None
        t0 = time.perf_counter()
        while not self.pstop.is_set():
            try:
                rec = (self.step, self.m.u32(BUF), self.m.u16(MODEW))
            except Exception:
                time.sleep(0.02)
                continue
            if rec != last:
                self.pf.write(json.dumps(dict(t=round(time.perf_counter() - t0, 4), step=rec[0], buf=rec[1], mode=rec[2])) + '\n')
                self.pf.flush()
                last = rec
            time.sleep(0.004)

    def close(self):
        self.pstop.set()
        super().close()


v13drive.Orig = PollOrig

if __name__ == '__main__':
    v13drive.main()
