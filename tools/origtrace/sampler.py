"""~30 Hz sampler: polls the original's memory and appends a JSONL record whenever the state changed.

    s = Sampler(reader, 'out.jsonl'); s.run(seconds, on_sample=callback)

on_sample(sample, now) may return False to stop; it is the hook the driver uses (auto-advance dialogue, press keys)."""
import json
import time


def _cmp_key(s):
    return json.dumps(s, sort_keys=True, separators=(',', ':'))


class Sampler:
    def __init__(self, reader, path, hz=30.0, relocate=None):
        self.errors = self.fail_run = 0
        self.last_err = ''
        self.relocate = relocate
        self.r = reader
        self.f = open(path, 'w', encoding='utf-8')
        self.period = 1.0 / hz
        self.hz = hz
        self.n = self.written = 0
        self.t0 = time.time()
        self.last = None
        self.last_s = None
        self.tmax = 0.0
        self.ev_cur = None
        self.ev_t0 = 0.0

    def step(self):
        """One poll; returns (sample, changed)."""
        now = time.time()
        try:
            s = self.r.sample()
        except Exception as e:             # a torn read during a level load: skip this poll
            self.errors += 1
            self.last_err = repr(e)
            self.fail_run += 1
            if self.fail_run % 90 == 0 and self.relocate:        # stuck: the page table moved (new process / reload)
                try:
                    self.relocate()
                except Exception:
                    pass
            return None, False
        self.fail_run = 0
        self.n += 1
        for k in [k for k in s if k.startswith('_')]:
            del s[k]
        k = _cmp_key(s)
        changed = k != self.last
        if changed:
            rec = dict(s)
            if s.get('ev') != self.ev_cur:               # evt = ms since the current event file started (host clock)
                self.ev_cur, self.ev_t0 = s.get('ev'), now
            rec['t'] = int((now - self.t0) * 1000)
            rec['evt'] = int((now - self.ev_t0) * 1000)
            self.f.write(json.dumps(rec, separators=(',', ':'), ensure_ascii=True) + '\n')
            self.written += 1
            self.f.flush()
            self.last = k
        self.last_s = s
        return s, changed

    def run(self, seconds, on_sample=None, on_fail=None):
        end = time.time() + seconds
        nxt = time.time()
        while time.time() < end:
            s, ch = self.step()
            if s is None and on_sample and hasattr(on_sample, 'fail'):
                on_sample.fail(time.time() - self.t0)      # unreadable (modal dialog / torn state): let the driver act anyway
            if s is None and on_fail and self.fail_run and self.fail_run % int(8 * self.hz) == 0:
                if on_fail(time.time() - self.t0) is False:     # modal Win32 dialog (shop, confirm...) = the reader sees no game
                    break
            if s is not None and on_sample:
                if on_sample(s, time.time() - self.t0) is False:
                    break
            elif s is None and on_sample is not None and hasattr(on_sample, 'fail'):
                on_sample.fail(time.time() - self.t0)       # unreadable state (e.g. a Win32 confirm box is open)
            nxt += self.period
            d = nxt - time.time()
            if d > 0:
                time.sleep(d)
            else:
                nxt = time.time()
        self.f.flush()

    def close(self):
        self.f.flush()
        self.f.close()
