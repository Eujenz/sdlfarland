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
    def __init__(self, desk, adv_ms, after_keys, until):
        self.d, self.adv, self.after, self.until = desk, adv_ms / 1000.0, after_keys, until
        self.say_pc = None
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

    def __call__(self, s, t):
        if self.ev0 is None and s['ev']:
            self.ev0 = s['ev']
            self.turn0 = s['turn']
        if self.busy:
            return True
        if s['mode_raw'] == 4 and ('say' in s or s.get('op') in (4, 5)):
            if s['pc'] != self.say_pc:
                self.say_pc, self.say_since = s['pc'], t
            elif t - self.say_since >= (self.adv if 'say' in s else 3.0):
                self.say_since = t + 0.5          # next press no sooner than adv + 0.5 s
                self._press('ENTER')
                self.pressed += 1
        else:
            self.say_pc = None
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
    ap.add_argument('--keep', action='store_true')
    a = ap.parse_args()
    limit = a.secs or (float(a.until) if a.until.replace('.', '').isdigit() else 900)

    I = None
    if a.attach:
        desk = hd.Desktop('x')
        desk.name = a.attach[0]
        desk.attach(int(a.attach[1]))
        pid = int(a.attach[1])
    else:
        I = instmod.Instance(a.inst, game=a.game, save=a.save, keep=a.keep)
        I.prepare()
        try:
            t0 = time.time()
            I.boot()
            I.launch_game()
            if a.new:
                I.new_game()
            else:
                I.load_slot(a.slot)
            print('game started after %.0f s' % (time.time() - t0), file=sys.stderr)
            desk, pid = I.desk, I.pid
        except Exception:
            I.stop()
            raise
    try:
        m = GuestMem(pid)
        ok = False
        for _ in range(10):
            if m.locate(instmod.EXE[a.game]) and m.u16(0x45cf8c) < 100:
                ok = True
                break
            time.sleep(2)
        if not ok:
            raise SystemExit('could not locate the game in guest memory')
        r = Reader(m, a.game)
        s = Sampler(r, a.out)
        drv = Driver(desk, a.adv, a.after_keys, a.until)
        s.run(limit, drv)
        s.close()
        print('samples %d written %d, %.1f s, %d advance presses' % (s.n, s.written, time.time() - s.t0, drv.pressed),
              file=sys.stderr)
    finally:
        if I:
            I.stop()


if __name__ == '__main__':
    main()
