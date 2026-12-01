"""Run the ORIGINAL game on a private hidden desktop and write a state trace (JSONL, schema = docs/state-trace.md).

  python run_orig.py --inst 0 --new --out t.jsonl --until battle              # FS1 new game, story through to the first battle
  python run_orig.py --inst 1 --save Save30.dat --after-keys "F10 WAIT700 ENTER" --until turn+1 --out t.jsonl
  python run_orig.py --attach ot_i0 PID --out t.jsonl --secs 20               # sample a running instance of ours

--until: battle (player phase reached) | turn+N (turn counter grows by N after the keys) | event+N | SECS
Dialogue is advanced by Enter once a SAY op has been shown for --adv ms (default 800, same rule as the port's --autoplay)."""
import argparse
import json
import os
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hd                       # noqa: E402
import inst as instmod          # noqa: E402
from guestmem import GuestMem   # noqa: E402
from origstate import Reader    # noqa: E402
from sampler import Sampler     # noqa: E402


class Driver:
    def __init__(self, desk, adv_ms, after_keys, until, mem=None, skip_waits=False, shots=False):
        self.shots, self.shot_log, self.shot_pc = shots, [], None
        self.mem, self.skip = mem, skip_waits
        self.d, self.adv, self.after, self.until = desk, adv_ms / 1000.0, after_keys, until
        self.say_pc = None
        self.stall0 = 0
        self.pc_seen, self.pc_t, self.shop_t = None, 0, 0
        self.last_s, self.t_ok = None, 0
        self.say_since = 0
        self.pressed = 0
        self.keys_sent = False
        self.t_player = None
        self.turn0 = None
        self.ev0 = None
        self.busy = False

    def _press(self, keys):
        def run():
            try:
                self.d.keys(keys)
            finally:
                self.busy = False
        self.busy = True
        threading.Thread(target=run, daemon=True).start()

    def fail(self, t):
        ls = self.last_s
        if self.busy or not ls or ls['mode_raw'] != 4 or 'say' in ls or ls.get('hg') or t - self.t_ok < 3:
            return
        if t - self.pc_t > 8 and t - self.shop_t > 6:
            self.shop_t = t
            print('stall (unreadable): leave shop at t=%.1f pc=%s' % (t, ls['pc']), file=sys.stderr)
            self._press('ESC WAIT300 A+R WAIT600 A+Y')

    def __call__(self, s, t):
        self.last_s, self.t_ok = s, t
        if self.ev0 is None and s['ev']:
            self.ev0 = s['ev']
            self.turn0 = s['turn']
        if self.skip and s['mode_raw'] == 4 and s.get('op') == 1:
            self.mem.write(0x453e70, bytes(4))      # speed-up: expire the script WAIT deadline (timing only, no logic)
        if s['mode_raw'] == 4 and s.get('pc') is not None and s['pc'] != self.pc_seen:
            self.pc_seen, self.pc_t = s['pc'], t       # last time the script pointer moved (not reset by torn reads)
        if self.busy:
            return True
        if s['mode_raw'] == 4 and 'say' not in s and not s.get('hg') and t - self.pc_t > 8 and t - self.shop_t > 6:
            self.shop_t = t                          # stuck behind a modal shop (op 0x31): 走出商店(R), 是(Y)
            print('stall: leave shop at t=%.1f pc=%s' % (t, s['pc']), file=sys.stderr)
            self._press('ESC WAIT300 A+R WAIT600 A+Y')
            return True
        if self.shots and s['mode_raw'] == 4 and 'say' in s and s['pc'] == self.say_pc and s['pc'] != self.shot_pc                 and t - self.say_since >= 0.45:
            self.shot_pc = s['pc']                  # Ctrl+F5 screen capture of every dialogue page (saved by --shots-dir)
            self.shot_log.append((s['ev'], s['pc'], round(t, 2)))
            self._press('C+F5')
            return True
        if s['mode_raw'] == 4 and ('say' in s or s.get('hg')):
            if s['pc'] != self.say_pc:
                self.say_pc, self.say_since, self.stall0 = s['pc'], t, t
            elif t - self.say_since >= (self.adv if 'say' in s else 3.0):
                self.say_since = t + 0.5          # next press no sooner than adv + 0.5 s
                self._press('ENTER')
                self.pressed += 1
        else:
            self.say_pc = None
        if s['mode_raw'] == 7 and s['units']:          # battle intro state: nudge it with Enter every 5 s
            self.m7 = getattr(self, 'm7', t)
            if t - self.m7 > 5:
                self.m7 = t
                self._press('ENTER')
        else:
            self.m7 = t
        in_player = s['mode'] == 'battle' and s.get('phase') == 'player' and s['ui'] == 0 and s['units']
        if in_player:
            if self.t_player is None:
                self.t_player = t
            stable = t - self.t_player > 2.0
            if self.until == 'battle' and stable:
                return False
            if self.after and not self.keys_sent and stable:
                self.keys_sent = True
                self.turn_at_keys = s['turn']
                self._press(self.after)
            if self.keys_sent and self.until.startswith('turn+') and s['turn'] >= self.turn_at_keys + int(self.until[5:]) \
                    and stable:
                return False
        else:
            self.t_player = None
        if self.until.startswith('event+') and self.ev0 and s['ev'] >= self.ev0 + int(self.until[6:]):
            return False
        return True


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, default=0)
    ap.add_argument('--game', type=int, default=1)
    ap.add_argument('--new', action='store_true')
    ap.add_argument('--save')
    ap.add_argument('--slot', type=int, default=30)
    ap.add_argument('--out', required=True)
    ap.add_argument('--until', default='60')
    ap.add_argument('--secs', type=float, default=0, help='hard time limit (s) of the sampling phase')
    ap.add_argument('--adv', type=int, default=800)
    ap.add_argument('--after-keys', default='')
    ap.add_argument('--attach', nargs=2, metavar=('DESKTOP', 'PID'))
    ap.add_argument('--inject-dir', help='mkinject.py output dir: save + patched EVENT file copied into the guest')
    ap.add_argument('--shots-dir', help='save a screen capture of every dialogue page here (pageNN_evE_pcP.png)')
    ap.add_argument('--keep', action='store_true')
    ap.add_argument('--skip-waits', action='store_true', help='clear the script wait deadline (0x453e70) while a WAIT op runs')
    a = ap.parse_args()
    limit = a.secs or (float(a.until) if a.until.replace('.', '').isdigit() else 900)

    I = None
    if a.attach:
        desk = hd.Desktop('x')
        desk.name = a.attach[0]
        desk.attach(int(a.attach[1]))
        pid = int(a.attach[1])
    else:
        I = instmod.Instance(a.inst, game=a.game, save=a.save, keep=a.keep, inject_dir=a.inject_dir)
        I.prepare()
        try:
            t0 = time.time()
            I.boot()
            I.launch_game()
            if a.new:
                I.new_game()
            else:
                I.load_slot(a.slot)
            time.sleep(8)
            print('game started after %.0f s' % (time.time() - t0), file=sys.stderr)
            desk, pid = I.desk, I.pid
        except Exception:
            I.stop()
            raise
    try:
        m = GuestMem(pid, writable=a.skip_waits)
        ok = False
        for _ in range(10):
            if m.locate(instmod.EXE[a.game]) and m.u16(0x45cf8c) < 100:
                ok = True
                break
            time.sleep(2)
        if not ok:
            raise SystemExit('could not locate the game in guest memory')
        r = Reader(m, a.game)
        s = Sampler(r, a.out, relocate=lambda: m.locate(instmod.EXE[a.game]))
        drv = Driver(desk, a.adv, a.after_keys, a.until, m, a.skip_waits, bool(a.shots_dir))
        s.run(limit, drv)
        s.close()
        print('samples %d written %d errors %d (%s), %.1f s, %d advance presses' % (s.n, s.written, s.errors, s.last_err,
              time.time() - s.t0, drv.pressed),
              file=sys.stderr)
    finally:
        if I:
            if a.shots_dir and 'drv' in dir():
                import shutil
                os.makedirs(a.shots_dir, exist_ok=True)
                caps = sorted(os.listdir(I.capture))
                for (ev, pc, t), c in zip(drv.shot_log, caps):
                    shutil.copyfile(os.path.join(I.capture, c), os.path.join(a.shots_dir, 'ev%d_pc%d.png' % (ev, pc)))
            I.stop()


if __name__ == '__main__':
    main()
