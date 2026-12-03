"""V28: v18poll.py (self-centred spells / items, FS1 + FS2) with DOSBox's own AVI capture around every step.

  python v28rec.py --game 1 --inst 284 --steps S --layout L --out OUT [--only 7,14]      (same arguments as v18poll.py;
  --targeted: the FS2 targeted steps of v13scen.py through v13drive.py, as v19poll.py)

DOSBox-Daum records `Ctrl+Alt+F5` as a ZMBV video (70.01 fps = the emulated VGA frame clock, so frame k is at k / 70.01 s of EMULATED
time) with the mixer output as 44.1 kHz stereo PCM audio.  The capture works on the hidden desktop and needs no audible output, so it
is the evidence for effect frames and sounds.

One AVI per run: it starts before the first step (nothing selected) and stops in close().
`<out>.rec.jsonl`: {step, avi, t_start, t_buf_set, t_buf_release, t_stop} in host seconds since the start of the run, plus the poller's
usual `<out>.poll.jsonl`.  The AVI files stay in the instance's capture folder (out/origtrace/inst<N>/capture/, git-ignored)."""
import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v18poll  # noqa: E402
import v13drive  # noqa: E402
import v15drive  # noqa: E402
import inst as instmod  # noqa: E402

OUT = None
INST = None
for i, x in enumerate(sys.argv):
    if x == '--out':
        OUT = sys.argv[i + 1]
    if x == '--inst':
        INST = int(sys.argv[i + 1])
CAP = os.path.join(instmod.OUT, 'inst%d' % INST, 'capture')


class RecOrig(v18poll.PollOrig):
    """ONE AVI for the whole run.  Ctrl+Alt+F5 is also delivered to the guest, where F5 (with a unit selected) opens the cast question, so the
    toggle is only pressed while no unit is selected: before the first step (nothing selected yet) and after the last one (close)."""
    def __init__(self, *a, **k):
        self._step = 0
        self.recf = open(OUT + '.rec.jsonl', 'a')
        self.t00 = time.perf_counter()
        self.before = set(os.listdir(CAP))
        self.marks = []
        super().__init__(*a, **k)
        self.d.key('C+A+F5')
        time.sleep(0.3)
        self.t_start = time.perf_counter() - self.t00
        self.recording = True

    @property
    def step(self):
        return self._step

    @step.setter
    def step(self, v):
        if v != getattr(self, '_step', None):
            self.marks.append((v, round(time.perf_counter() - self.t00, 3)))
        self._step = v

    def close(self):
        if getattr(self, 'recording', False):
            self.recording = False
            self.d.key('C+A+F5')
            time.sleep(1.5)
            new = sorted(set(os.listdir(CAP)) - self.before)
            self.recf.write(json.dumps(dict(avi=new, t_start=round(self.t_start, 3), marks=self.marks)) + '\n')
            self.recf.flush()
            try:
                self.d.keys('A')       # F5 reached the guest: answer the cast question (if it opened) with "no"
            except Exception:
                pass
        super().close()


v13drive.Orig = RecOrig

if __name__ == '__main__':
    if '--targeted' in sys.argv:     # the FS2 targeted steps of v13scen.py (v13drive.py main), like v19poll.py
        sys.argv.remove('--targeted')
        v13drive.main()
    else:
        v15drive.main()
