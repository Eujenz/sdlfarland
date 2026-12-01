"""Run the ORIGINAL game on a private hidden desktop and write a state trace (JSONL, schema = docs/state-trace.md).

  python run_orig.py --inst 0 --new --out t.jsonl --until battle              # FS1 new game, story through to the first battle
  python run_orig.py --inst 1 --save Save30.dat --after-keys "F10 WAIT700 ENTER" --until turn+1 --out t.jsonl
  python run_orig.py --attach ot_i0 PID --out t.jsonl --secs 20               # sample a running instance of ours

--until: battle (player phase reached) | turn+N (turn counter grows by N after the keys) | event+N | SECS
         | win:0 (battle save: end turn once, then inject RunEvent(ev, "complete"), stop in the hub or at the next battle)
         | seg:M (FS2 V1 segments: like turn+1, and also stops in the town hub once the episode Flag[0] >= M for 3 s)
Dialogue is advanced by Enter once a SAY op has been shown for --adv ms (default 800, same rule as the port's --autoplay)."""
import argparse
import json
import os
import struct
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hd                       # noqa: E402
import inst as instmod          # noqa: E402
from guestmem import GuestMem   # noqa: E402
from origstate import Reader, A1, A2, BASE  # noqa: E402
from sampler import Sampler     # noqa: E402


def event_labels(game):
    """{event number: set of lower-case labels} from gamedata/<game>/DATA/event*.dat (label table = name\0 + u32 ... 0xFF)."""
    out = {}
    d = os.path.join(BASE, 'gamedata', 'FS2' if game == 2 else 'FS', 'DATA')
    for f in os.listdir(d):
        if f.lower().startswith('event') and f.lower().endswith('.dat') and f[5:-4].isdigit():
            raw = open(os.path.join(d, f), 'rb').read(4096)
            labs, i = set(), 0
            while i < len(raw) - 5 and raw[i] != 0xFF:
                j = raw.find(b'\0', i)
                if j < 0:
                    break
                labs.add(raw[i:j].decode('latin1').lower())
                i = j + 5
            out[int(f[5:-4])] = labs
    return out


class Driver:
    def __init__(self, desk, adv_ms, after_keys, until, mem=None, skip_waits=False, game=1, reader=None):
        self.mem, self.skip = mem, skip_waits
        self.game, self.reader = game, reader
        self.A = A2 if game == 2 else A1
        self.labs = event_labels(2) if game == 2 else {}
        self.tried, self.clicks = set(), {}
        self.town_t = None
        self.modal_pc, self.modal_since = None, 0
        self.stuck_pc, self.stuck_since = None, 0
        self.fast, self.holding = False, False
        self.picks = []
        self.d, self.adv, self.after, self.until = desk, adv_ms / 1000.0, after_keys, until
        self.say_pc = None
        self.say_since = 0
        self.pressed = 0
        self.keys_sent = False
        self.t_player = None
        self.turn0 = None
        self.ev0 = None
        self.busy = False
        self.win_done = self.win_script = False
        self.fail_since = None

    def _press(self, keys):
        def run():
            try:
                self.d.keys(keys)
            finally:
                self.busy = False
        self.busy = True
        threading.Thread(target=run, daemon=True).start()

    def fail(self, t):
        """Unreadable samples for > 2.5 s right after a script state: the SYS 8 confirm box (nested message loop) leaves the script
        pointer unreadable, so the normal path never sees it; answer it blind (Alt+Y = yes, like the port's autoplay)."""
        if self.fail_since is None:
            self.fail_since = t
        elif t - self.fail_since > 2.5 and not self.busy and self.game == 2:
            self.fail_since = t
            self.fail_n = getattr(self, 'fail_n', 0) + 1
            # SYS 8 confirm: Alt+Y.  Shop item list: Alt+R (走出商店) opens a yes/no box, then Alt+Y.  Reward EXP split dialog
            # (分配經驗值, SYS 9): Alt+B (均衡分配) then Tab Tab Space (決定).  Tried in turn while the state stays unreadable.
            k = ('A+Y', 'A+R', 'A+Y', 'A+B WAIT400 TAB TAB SPACE')[(self.fail_n - 1) % 4]
            print('unreadable state at %.1f s: %s' % (t, k), file=sys.stderr)
            self._press(k)

    def __call__(self, s, t):
        self.fail_since = None
        self.fail_n = 0
        if self.ev0 is None and s['ev']:
            self.ev0 = s['ev']
            self.turn0 = s['turn']
        if self.skip and s['mode_raw'] == 4 and s.get('op') == 1:
            self.mem.write(self.A['wait_until'], bytes(4))      # speed-up: expire the script WAIT deadline (timing only)
        if self.fast:                 # Ctrl fast-text: the exe polls GetAsyncKeyState(VK_CONTROL) in its script step and
            want = s['mode_raw'] == 4  # sends itself a click while a click wait (hourglass) runs (0x40c5af); a HELD key works
            if want != self.holding:
                (self.d.hold if want else self.d.release)('CTRL')
                self.holding = want
        if self.busy:
            return True
        if self.game == 2:
            self.fs2_hooks(s, t)
        if s['mode_raw'] == 4 and ('say' in s or s.get('op') in (4, 5) or (self.game == 2 and s.get('op') == 8)):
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
            if self.keys_sent and (self.until == 'chg' or self.until.startswith('seg:')) and s['turn'] >= self.turn_at_keys + 1 and stable:
                return False
            if self.until.startswith('win:'):
                if self.keys_sent and not self.win_done and s['turn'] >= self.turn_at_keys + 1 and stable:
                    # victory: what the port's battle-end does = RunEvent(event, "complete"); same injection as a town pick
                    self.win_done = True
                    self.win_script = False
                    ev = s['ev'] or s['vars'][0]       # a loaded battle save has no event buffer: use the episode (= event no.)
                    print('inject complete (event %d) at %.1f s' % (ev, t), file=sys.stderr)
                    self.town_go('complete', ev)
                elif self.win_done and self.win_script and stable:
                    return False                         # the next battle has started
        else:
            self.t_player = None
        if self.until.startswith('win:'):
            if self.win_done and s['mode_raw'] == 4:
                self.win_script = True
            if self.win_done and self.win_script and s['mode_raw'] != 4:    # script over: hub (9) or the exe's post-battle state (7)
                self.hub_ep = getattr(self, 'hub_ep', t)
                if t - self.hub_ep > 2.0:
                    return False
            else:
                self.hub_ep = t
        if self.until == 'chg' and s['mode_raw'] == 9:
            key = (s['vars'][0], s['vars'][2])
            self.hub_first = getattr(self, 'hub_first', key)
            if key != self.hub_first:               # the first hub visit that differs from the saved state (episode, Flag[2])
                self.hub_ep = getattr(self, 'hub_ep', t)
                if t - self.hub_ep > 0.6:
                    return False
                return True
        if self.until == 'chg':
            self.hub_ep = t
        if self.until.startswith('seg:') and s['mode_raw'] == 9 and s['vars'][0] >= int(self.until[4:]):
            self.hub_ep = getattr(self, 'hub_ep', t)
            if t - self.hub_ep > 0.6:
                return False
        elif self.until.startswith('seg:'):
            self.hub_ep = t
        if self.until.startswith('event+') and self.ev0 and s['ev'] >= self.ev0 + int(self.until[6:]):
            return False
        return True


def _fs2_methods():
    def fs2_hooks(self, s, t):
        """FS2: modal boxes (objective text op 0x3e, episode title op 0x3b, day title op 0x33, SYS 8 confirm) and the town map.
        The original's town needs the mouse, which does not reach the guest; the pick is made by the same rule as the
        port's --autoplay and run through the exe's own script interpreter: a tiny script `FF 3C ev "label"` (RunEvent(ev,
        label), exactly what the click handler 0x43d7fa calls) is written into the unused 0x4810c0 objective buffer."""
        raw = s['mode_raw']
        if raw == 4 and s.get('op') in (0x3e, 0x3b, 0x33, 0) and not self.busy:
            pc = s.get('pc')
            if s.get('op') == 0:
                try:
                    base = self.mem.u32(self.A['buf'])
                    sysn = self.mem.read(base + pc + 2, 1)[0]
                except Exception:
                    sysn = -1
                if sysn != 8:
                    return
            if pc != self.modal_pc:
                self.modal_pc, self.modal_since = pc, t
            elif t - self.modal_since > 1.5:
                self.modal_since = t
                # SYS 8 is a Win32 confirm box whose default button is No: answer yes (Alt+Y), like the port's autoplay
                self._press('A+Y' if s.get('op') == 0 else 'ENTER')
            return
        if raw == 4 and not self.busy and 'say' not in s:         # any other script state that never moves: nudge with Enter
            if s.get('pc') != self.stuck_pc:
                self.stuck_pc, self.stuck_since = s.get('pc'), t
            elif t - self.stuck_since > 25:
                self.stuck_since = t
                self._press('ENTER')
        if self.skip and raw == 4 and s.get('op') == 0:
            try:
                base = self.mem.u32(self.A['buf'])
                if self.mem.read(base + s['pc'] + 2, 1)[0] == 28:           # SYS 28: wait until stamp 0x465e90 + I s
                    self.mem.write(0x465e90, bytes(4))
            except Exception:
                pass
        if raw != 9:
            self.town_t = None
            return
        if self.town_t is None:
            self.town_t = t
        if t - self.town_t < 1.0 or not self.mem:
            return
        pick = self.fs2_pick(s)
        if pick is None:
            self.town_t = t
            return
        idx, label, ev = pick
        self.picks.append((round(t, 1), idx, label, ev))
        print('town pick %d %s (event %d) at %.1f s' % (idx, label, ev, t), file=sys.stderr)
        self.town_go(label, ev)
        self.town_t = None

    def fs2_pick(self, s):
        en = s['town']['en']
        episode = s['vars'][0]
        labels = self.reader.hot_labels()
        sig = hash((tuple(v for i, v in enumerate(s['vars']) if i != 1), en))
        best = None
        for tier, evn in enumerate((episode, 0)):
            if best is not None:
                break
            known = self.labs.get(evn, set())
            cand = []
            for i in range(15):
                if not (en >> i) & 1 or not labels[i] or labels[i].lower() not in known:
                    continue
                cand.append((((sig, i) in self.tried), self.clicks.get(i, 0), i))
            if cand:
                cand.sort()
                best = (cand[0][2], labels[cand[0][2]], evn)
        if best is None:
            return None
        self.tried.add((sig, best[0]))
        self.clicks[best[0]] = self.clicks.get(best[0], 0) + 1
        return best

    def town_go(self, label, ev):
        m, a = self.mem, self.A
        save = m.read(0x4810c0, 32)
        m.write(0x4810c0, bytes([0xff, 0x3c]) + bytes([ev]) + label.encode('latin1') + b'\0')
        m.write(a['pc'], struct.pack('<I', 0x4810c0))
        m.write(a['mode'], struct.pack('<H', 4))
        end = time.time() + 1.0
        while time.time() < end:
            time.sleep(0.02)
            if m.u32(a['buf']):
                break
        m.write(0x4810c0, save)
        m.write(0x4662ac, struct.pack('<H', 1))      # the click handler leaves mode word 1; RunEvent saved our 4
    return fs2_hooks, fs2_pick, town_go


Driver.fs2_hooks, Driver.fs2_pick, Driver.town_go = _fs2_methods()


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
    ap.add_argument('--fast-text', action='store_true', help='hold Ctrl during script mode (click-through of dialogue; changes evt timing)')
    ap.add_argument('--settle', type=float, default=8, help='seconds between starting the game and the first sample (FS2 opening: use 2)')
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
            time.sleep(a.settle)
            print('game started after %.0f s' % (time.time() - t0), file=sys.stderr)
            desk, pid = I.desk, I.pid
        except Exception:
            I.stop()
            raise
    try:
        m = GuestMem(pid, writable=a.skip_waits or a.game == 2)
        ok = False
        for _ in range(10):
            if m.locate(instmod.EXE[a.game]) and m.u16((A2 if a.game == 2 else A1)['mode']) < 20:
                ok = True
                break
            time.sleep(2)
        if not ok:
            raise SystemExit('could not locate the game in guest memory')
        r = Reader(m, a.game)
        s = Sampler(r, a.out, relocate=lambda: m.locate(instmod.EXE[a.game]))
        drv = Driver(desk, a.adv, a.after_keys, a.until, m, a.skip_waits, a.game, r)
        drv.fast = a.fast_text
        s.run(limit, drv)
        s.close()
        print('samples %d written %d errors %d (%s), %.1f s, %d advance presses' % (s.n, s.written, s.errors, s.last_err,
              time.time() - s.t0, drv.pressed),
              file=sys.stderr)
    finally:
        if I:
            I.stop()


if __name__ == '__main__':
    main()
