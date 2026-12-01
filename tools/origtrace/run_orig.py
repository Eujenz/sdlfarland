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
    def __init__(self, desk, adv_ms, after_keys, until, mem=None, skip_waits=False, force_win=''):
        self.mem, self.skip = mem, skip_waits
        self.fw_keys, self.fw_done, self.fw_ev = force_win, not force_win, None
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

    def on_fail(self, t):
        # the reader got no consistent game state for 8 s: a modal dialog is up. FS1 EVENT03 opens the shop (item catalog,
        # 走出商店(R) + the confirmation 是(Y)); tests skip shopping, so leave it. Anything else: print for the log.
        if getattr(self, 'last_mode', None) != 4:        # a shop is opened by a script op: only then
            return True
        print('no game state at t=%.0f s: pressing A+R, Y (leave shop)' % t, file=sys.stderr)
        if not self.busy:
            self._press('A+R WAIT1200 Y')
        if getattr(self, 'n_fail', 0) > 20:
            return False
        self.n_fail = getattr(self, 'n_fail', 0) + 1
        return True

    def __call__(self, s, t):
        self.last_mode = s['mode_raw']
        key = (s['mode_raw'], s.get('pc'), s['ui'], s['turn'], s['ev'], s.get('say'))
        if key != getattr(self, 'stall_key', None):
            self.stall_key, self.stall_t = key, t
        elif t - self.stall_t > 150:
            print('STALL: no state change for 150 s at mode %s ev %s pc %s' % (s['mode_raw'], s['ev'], s.get('pc')),
                  file=sys.stderr)
            return False
        if self.ev0 is None and s['ev']:
            self.ev0 = s['ev']
            self.turn0 = s['turn']
        if self.skip and s['mode_raw'] == 4 and s.get('op') == 1:
            self.mem.write(0x453e70, bytes(4))      # speed-up: expire the script WAIT deadline (timing only, no logic)
        if self.busy:
            return True
        if s['mode_raw'] == 4:                    # a SAY page, or any other op that stays put for 3 s (HOURGLASS click wait without text)
            if s['pc'] != self.say_pc:
                self.say_pc, self.say_since = s['pc'], t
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
        if not self.fw_done:
            # force-win through the original's own debug menu: set the debug word 0x45cfcc (adds "偵錯模式" to the F8 popup),
            # F8 opens the popup, D opens the submenu, C = 強制過關 (jump to `complete`); the sampler goes on into the
            # post-battle story and the next event, whose own first battle is handled by after_keys / until below
            if s['mode'] == 'battle' and s.get('phase') == 'player' and s['ui'] == 0 and s['units']:
                self.t_player = self.t_player or t
                if t - self.t_player > 2.0:
                    self.mem.write(0x45cfcc, (1).to_bytes(2, 'little'))
                    for i in range(10):          # a battle resumed from an END-time autosave (FS1 EVENT25) has every party unit
                        b = 0x463840 + 0x7c * i  # flagged moved+acted: F8 then finds no unit ("沒有可行動的角色"); clear the flags
                        if self.mem.u16(b):
                            self.mem.write(b + 0x5c, bytes(4))
                            self.mem.write(b + 0x60, bytes(4))
                    self.fw_done, self.fw_ev, self.t_player = True, s['ev'], None
                    self._press(self.fw_keys)
            else:
                self.t_player = None
            return True
        if self.fw_ev is not None:
            if s['mode'] == 'script':
                # the won battle left the UI word at its last value (the force-win is issued from a popup): clear it so the
                # next PLAYER_PHASE starts with the player turn, as after a win made by an ordinary player action
                self.mem.write(0x45cfdc, bytes(2))
                self.mem.write(0x45cfcc, bytes(2))
                self.fw_ev = None
            elif s['ev'] == self.fw_ev and s['mode'] == 'battle':
                return True             # still the won battle's own screen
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
    ap.add_argument('--force-win', action='store_true', help="win the loaded battle at once through the debug menu (F8 D C) and trace on into the next event")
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
            time.sleep(8)
            print('game started after %.0f s' % (time.time() - t0), file=sys.stderr)
            desk, pid = I.desk, I.pid
        except Exception:
            I.stop()
            raise
    try:
        m = GuestMem(pid, writable=a.skip_waits or bool(a.force_win))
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
        drv = Driver(desk, a.adv, a.after_keys, a.until, m, a.skip_waits, 'F8 WAIT600 D WAIT600 C' if a.force_win else '')
        s.run(limit, drv, drv.on_fail)
        s.close()
        print('samples %d written %d errors %d (%s), %.1f s, %d advance presses' % (s.n, s.written, s.errors, s.last_err,
              time.time() - s.t0, drv.pressed),
              file=sys.stderr)
    finally:
        if I:
            I.stop()


if __name__ == '__main__':
    main()
