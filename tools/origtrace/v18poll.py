"""V18: v15drive.py (self-centred spells / items, FS1 + FS2) with a ~250 Hz poller of the battle's effect buffer, mode word and result-phase words.

  python v18poll.py --game 2 --inst 140 --steps S --layout L --out OUT [--only 1,2]      (same arguments as v15drive.py)

<out>.poll.jsonl gets a record whenever (step, wave buffer pointer, mode word, result state, result count) changes, with perf_counter time
(host seconds).  Wave buffer: FS1 0x45de54, FS2 0x47010c (non-zero from the effect setup until the end gate releases it).
Result words: v15drive.G[game]['rstate'] / 'nres'."""
import json
import os
import struct
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v13drive  # noqa: E402
import v15drive  # noqa: E402

BUF = {1: 0x45de54, 2: 0x47010c}
# V19: the effect entry array (count word, base; 0x18-byte entries: +0 sprite, +4 back sprite, +8 tile x, +0xc tile y, +0x10 start delay ms)
ENT = {1: (0x45d028, 0x45d4e8), 2: (0x46f218, 0x46f7a0)}
GAME = 2
WORDS = [int(x, 16) for x in os.environ.get('V19WORDS', '').split(',') if x]   # V19: extra guest words to log with every record (hex addresses)
for i, x in enumerate(sys.argv):
    if x == '--game':
        GAME = int(sys.argv[i + 1])
GW = v15drive.G[GAME]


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
                rec = (self.step, self.m.u32(BUF[GAME]), self.m.u16(GW['modew']), self.m.u32(GW['rstate']), self.m.u32(GW['nres'])) + tuple(self.m.u32(a) for a in WORDS)
            except Exception:
                time.sleep(0.02)
                continue
            if rec != last:
                self.pf.write(json.dumps(dict(t=round(time.perf_counter() - t0, 4), step=rec[0], buf=rec[1], mode=rec[2], rs=rec[3], nres=rec[4], w=list(rec[5:]))) + '\n')
                self.pf.flush()
                if not WORDS and rec[1] and not (last and last[1]):      # V19: the effect was just set up: dump its entries (tile x, tile y, start delay)
                    try:
                        time.sleep(0.6)                    # the entries are built after the APD load: a few hundred ms after the wave buffer
                        n = self.m.u32(ENT[GAME][0])
                        raw = self.m.read(ENT[GAME][1], 0x18 * min(n, 100))
                        ents = [list(struct.unpack_from('<6i', raw, 0x18 * i)[2:5]) for i in range(min(n, 100))]
                        self.pf.write(json.dumps(dict(t=round(time.perf_counter() - t0, 4), step=rec[0], ents=ents, n=n)) + '\n')
                        self.pf.flush()
                    except Exception:
                        pass
                last = rec
            time.sleep(0.004)

    def close(self):
        self.pstop.set()
        super().close()


v13drive.Orig = PollOrig

if __name__ == '__main__':
    v15drive.main()
