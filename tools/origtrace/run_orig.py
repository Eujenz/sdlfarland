"""Run the ORIGINAL game on a private hidden desktop and write a state trace (JSONL, schema = docs/testing/state-trace.md).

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
    def __init__(self, desk, adv_ms, after_keys, until, mem=None, skip_waits=False, game=1, reader=None, shots=False, force_win=''):
        self.shots, self.shot_log, self.shot_pc = shots, [], None
        self.mem, self.skip = mem, skip_waits
        self.fw_keys, self.fw_done, self.fw_ev = force_win, not force_win, None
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

    def answer_no_key(self, s):
        """ORIG_ANSWER_NO = "ev:pc,..." (pc = the SYS 8 offset) or "all" / "first": the box of state s gets No, each box the first
        time only (as the port's FS2_TEST_ANSWER_NO).  While the box is open the reader may already see the next instruction
        (pc + the string), so a pc up to 64 bytes past the SYS 8 counts.  Returns the box key, or None.
        A box counts as answered only once the script is seen outside that window (no_seen): an Alt+N sent while the
        reader already shows the SYS 8 but the box is not open yet is lost, and the box must still get No afterwards."""
        spec = os.environ.get('ORIG_ANSWER_NO', '')
        done = self.__dict__.setdefault('answered_no', set())
        if not spec or not s or s.get('pc') is None:
            return None
        if spec in ('all', 'first'):
            key = '%s:%s' % (s.get('ev'), s.get('pc'))
            return key if spec == 'all' or key not in done else None
        for it in spec.split(','):
            e, _, p = it.partition(':')
            if e.isdigit() and p.isdigit() and int(e) == s.get('ev') and int(p) <= s['pc'] <= int(p) + 64 and it not in done:
                return it
        return None

    def no_seen(self, s):
        """Confirm the pending No answers whose box the script has left (see answer_no_key)."""
        pend = self.__dict__.setdefault('no_pending', set())
        for it in list(pend):
            e, _, p = it.partition(':')
            if s.get('pc') is not None and (s.get('ev') != int(e) or not int(p) <= s['pc'] <= int(p) + 64):
                pend.discard(it)
                self.answered_no.add(it)

    def fail(self, t):
        """Unreadable samples for > 2.5 s right after a script state: the SYS 8 confirm box (nested message loop) leaves the script
        pointer unreadable, so the normal path never sees it; answer it blind (Alt+Y = yes, like the port's autoplay)."""
        if self.game == 2:
            if self.fail_since is None:
                self.fail_since = t
            elif t - self.fail_since > 2.5 and not self.busy and self.game == 2:
                self.fail_since = t
                self.fail_n = getattr(self, 'fail_n', 0) + 1
                # SYS 8 confirm: Alt+Y.  Shop item list: Alt+R (走出商店) opens a yes/no box, then Alt+Y.  Reward EXP split dialog
                # (分配經驗值, SYS 9): Alt+B (均衡分配) then Tab Tab Space (決定).  Tried in turn while the state stays unreadable.
                k = ('A+Y', 'A+R WAIT700 A+Y', 'A+B WAIT400 TAB TAB SPACE', 'ESC WAIT300 A+R WAIT700 A+Y')[(self.fail_n - 1) % 4]
                ls = self.last_s or {}
                key = self.answer_no_key(ls)
                if k == 'A+Y' and key:
                    k = 'A+N'                                # ORIG_ANSWER_NO: this confirm box gets No (see __call__)
                    self.__dict__.setdefault('no_pending', set()).add(key)
                print('unreadable state at %.1f s: %s' % (t, k), file=sys.stderr)
                self._press(k)

            return
        ls = self.last_s
        if self.game != 1 or self.busy or not ls or ls['mode_raw'] != 4 or 'say' in ls or ls.get('hg') or t - self.t_ok < 3:
            return
        if t - self.pc_t > 8 and t - self.shop_t > 6:
            self.shop_t = t
            print('stall (unreadable): leave shop at t=%.1f pc=%s' % (t, ls['pc']), file=sys.stderr)
            if self.shots:
                self.shot_log.append((ls['ev'], ls['pc'], round(t, 2)))
                self._press('C+F5 WAIT1200 ESC WAIT300 A+R WAIT600 A+Y')
                return
            self._press('ESC WAIT300 A+R WAIT600 A+Y')

    def __call__(self, s, t):
        self.last_s, self.t_ok = s, t
        ge = os.environ.get('ORIG_GRAB_EVERY')   # "secs:dir": PrintWindow frames (no key reaches the guest)
        if ge and t - getattr(self, 'grab_t', -999) >= float(ge.split(':', 1)[0]):
            self.grab_t = t
            d = ge.split(':', 1)[1]
            os.makedirs(d, exist_ok=True)
            try:
                self.d.grab(os.path.join(d, 'g%06d_m%d_pc%s.png' % (int(t * 1000), s['mode_raw'], s.get('pc'))))
            except Exception:
                pass
        wl = os.environ.get('ORIG_WBUF_LOG')     # FS1: the current DirectSound buffer 0x451848 (non-zero while a WAVE is held)
        if wl and self.mem and self.game == 1:
            try:
                k = (s.get('pc'), self.mem.i32(0x451848))
                if k != getattr(self, 'wb_prev', None):
                    self.wb_prev = k
                    with open(wl, 'a') as f:
                        f.write('%.3f %s %d\n' % (t, k[0], k[1]))
            except Exception:
                pass
        key = (s['mode_raw'], s.get('pc'), s['ui'], s['turn'], s['ev'], s.get('say'))
        if key != getattr(self, 'stall_key', None):
            self.stall_key, self.stall_t = key, t
        elif t - self.stall_t > float(os.environ.get("ORIG_STALL", "150")):
            print('STALL: no state change for 150 s at mode %s ev %s pc %s' % (s['mode_raw'], s['ev'], s.get('pc')),
                  file=sys.stderr)
            return False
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
        if s['mode_raw'] == 4 and s.get('pc') is not None and s['pc'] != self.pc_seen:
            self.pc_seen, self.pc_t = s['pc'], t       # last time the script pointer moved (not reset by torn reads)
        if self.busy:
            return True
        if self.game == 2:
            self.fs2_hooks(s, t)
        ev_n = float(os.environ.get('ORIG_SHOT_EVERY', '0'))
        if ev_n and s['mode'] == 'scene' and t - getattr(self, 'scene_shot_t', -999) >= ev_n:
            self.scene_shot_t = t                # timed Ctrl+F5 frames of a scene (ending / staff roll), saved by --shots-dir as ev<E>_pc<seconds>.png
            self.shot_log.append((s['ev'], int(t), round(t, 2)))
            self._press('C+F5')
            return True
        if self.game == 1 and s['mode_raw'] == 4 and 'say' not in s and not s.get('hg') and t - self.pc_t > 8 and t - self.shop_t > 6:
            self.shop_t = t                          # stuck behind a modal shop (op 0x31): 走出商店(R), 是(Y)
            print('stall: leave shop at t=%.1f pc=%s' % (t, s['pc']), file=sys.stderr)
            if self.shots:                           # capture the modal shop dialog first (ev<N>_pc<P>.png)
                self.shot_log.append((s['ev'], s['pc'], round(t, 2)))
                self._press('C+F5 WAIT1200 ESC WAIT300 A+R WAIT600 A+Y')
                return True
            self._press('ESC WAIT300 A+R WAIT600 A+Y')
            return True
        if self.shots and s['mode_raw'] == 4 and 'say' in s and s['pc'] == self.say_pc and s['pc'] != self.shot_pc and t - self.say_since >= 0.45:
            self.shot_pc = s['pc']                  # Ctrl+F5 screen capture of every dialogue page (saved by --shots-dir)
            self.shot_log.append((s['ev'], s['pc'], round(t, 2)))
            self._press('C+F5')
            return True
        if s['mode_raw'] == 4 and (self.game == 1 or 'say' in s or s.get('hg') or s.get('op') in (4, 5) or s.get('op') == 8):
            # FS1: a SAY page, or any other op that stays put for 3 s (HOURGLASS click wait without text)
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
            if self.keys_sent and (self.until == 'chg' or self.until.startswith('seg:')) and s['turn'] >= self.turn_at_keys + 1 and stable:
                return False
            if self.until.startswith('win:'):
                if self.keys_sent and not self.win_done and s['turn'] >= self.turn_at_keys + 1 and stable:
                    # victory: what the port's battle-end does = RunEvent(event, "complete"); same injection as a town pick
                    self.win_done = True
                    self.win_script = False
                    ev = s['ev'] or s['vars'][0]       # a loaded battle save has no event buffer: use the episode (= event no.)
                    lab = os.environ.get('ORIG_WIN_LABEL', 'complete')   # e.g. a beat hook label
                    print('inject %s (event %d) at %.1f s' % (lab, ev, t), file=sys.stderr)
                    self.town_go(lab, ev)
                elif self.win_done and self.win_script and stable:
                    lab2 = os.environ.get('ORIG_WIN_LABEL2')     # optional: a hook label run once in the next battle
                    if lab2 and not getattr(self, 'win2_done', False):
                        self.win2_done = True
                        self.win_script = False
                        ev = s['ev'] or s['vars'][0]
                        print('inject %s (event %d) at %.1f s' % (lab2, ev, t), file=sys.stderr)
                        self.town_go(lab2, ev)
                        return True
                    return False                         # the next battle has started
        else:
            self.t_player = None
        if self.until.startswith('win:'):
            if self.win_done and s['mode_raw'] == 4:
                self.win_script = True
                self.msg_seen_t = None
            pending2 = os.environ.get('ORIG_WIN_LABEL2') and not getattr(self, 'win2_done', False)
            if self.win_done and self.win_script and s['mode_raw'] == 7 and os.environ.get('ORIG_WIN_MSG'):
                # ORIG_WIN_MSG=1: a mode-7 wait inside the story is a script message box (SYS 37 give item...): Enter, go on
                if getattr(self, 'msg_seen_t', None) is None:
                    self.msg_seen_t = self.msg_key_t = t     # first sighting: leave the box up 1.5 s (ORIG_SHOT_MODE7 grabs it)
                elif t - self.msg_key_t > 1.5 and not self.busy:
                    self.msg_key_t = t
                    self._press('ENTER')
                self.hub_ep = t
            elif self.win_done and self.win_script and s['mode_raw'] != 4 and not pending2:    # script over: hub (9) or post-battle (7)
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
        xp = os.environ.get('ORIG_EXP_PC')                # pc shown while the SYS 9 EXP split dialog is up: 均衡分配, 決定
        if xp and raw == 4 and s.get('pc') == int(xp) and not self.busy:
            if getattr(self, 'xp_since', None) is None:
                self.xp_since = t
            elif t - self.xp_since > 3 and not getattr(self, 'xp_done', False):
                self.xp_done = True
                self._press('A+B WAIT400 TAB TAB SPACE')
                return
        else:
            self.xp_since = None
        if self.shots and raw == 7 and os.environ.get('ORIG_SHOT_MODE7') and not self.busy and                 getattr(self, 'm7_shot', None) != (s['ev'], s.get('turn')):
            self.m7_shot = (s['ev'], s.get('turn'))      # the 0x44690e modal box (objective text) runs in mode 7
            d = os.environ['ORIG_SHOT_MODE7']
            os.makedirs(d, exist_ok=True)
            for k in range(4):                           # PrintWindow: no key reaches the guest (a key closes the box)
                time.sleep(0.15)
                self.d.grab(os.path.join(d, 'm7_ev%d_%d.png' % (s['ev'], k)))
            return
        self.no_seen(s)
        nokey = self.answer_no_key(s) if raw == 4 else None
        if raw == 4 and (s.get('op') in (0x3e, 0x3b, 0x33, 0) or (nokey and s.get('op') == 0x27)) and not self.busy:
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
                if self.shots and s.get('op') in (0x3e, 0x3b):     # capture the objective / title box first
                    self.shot_log.append((s['ev'], pc, round(t, 2)))
                    self._press('C+F5 WAIT800 ENTER')
                    return
                # SYS 8 is a Win32 confirm box whose default button is No: answer yes (Alt+Y), like the port's autoplay
                # ORIG_ANSWER_NO="ev:pc,..." (or "all"): answer No (Alt+N) there, like the port's FS2_TEST_ANSWER_NO
                no = bool(nokey)
                if no:
                    self.__dict__.setdefault('no_pending', set()).add(nokey)
                self._press(('A+N' if no else 'A+Y') if s.get('op') in (0, 0x27) else 'ENTER')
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
        hp = os.environ.get('ORIG_HUB_PICK')      # "ev:label": run this label instead of a town location (once), e.g. 17:comp_sornvice
        if hp and not getattr(self, 'hub_pick_done', False):
            self.hub_pick_done = True
            e, lab = hp.split(':', 1)
            return (-1, lab, int(e))
        en = s['town']['en']
        episode = s['vars'][0]
        labels = self.reader.hot_labels()
        picks = [p for p in os.environ.get('ORIG_HUB_PICKS', '').split(',') if p]   # as the port's FS2_TEST_PICKS
        while getattr(self, 'picks_used', 0) < len(picks):
            self.picks_used = getattr(self, 'picks_used', 0) + 1
            want = picks[self.picks_used - 1].lower()
            for i in range(15):
                if (en >> i) & 1 and labels[i] and labels[i].lower() == want:
                    self.clicks[i] = self.clicks.get(i, 0) + 1
                    return (i, labels[i], episode)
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
    ap.add_argument('--inject-dir', help='mkinject.py output dir: save + patched EVENT file copied into the guest')
    ap.add_argument('--shots-dir', help='save a screen capture of every dialogue page here (pageNN_evE_pcP.png)')
    ap.add_argument('--keep', action='store_true')
    ap.add_argument('--fast-text', action='store_true', help='hold Ctrl during script mode (click-through of dialogue; changes evt timing)')
    ap.add_argument('--settle', type=float, default=8, help='seconds between starting the game and the first sample (FS2 opening: use 2)')
    ap.add_argument('--force-win', action='store_true', help="win the loaded battle at once through the debug menu (F8 D C) and trace on into the next event")
    ap.add_argument('--dl', metavar='OUT', help='display-list capture (tools/dlcap): needs FS.EXE patched by dlpatch.py in --inject-dir; raw records to OUT')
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
            time.sleep(a.settle)
            print('game started after %.0f s' % (time.time() - t0), file=sys.stderr)
            desk, pid = I.desk, I.pid
        except Exception:
            I.stop()
            raise
    try:
        m = GuestMem(pid, writable=a.skip_waits or a.game == 2 or bool(a.force_win))
        ok = False
        exe_loc = os.path.join(a.inject_dir, 'FS.EXE') if a.dl else instmod.EXE[a.game]   # the hooked code pages differ from the original file
        for _ in range(10):
            if m.locate(exe_loc) and m.u16((A2 if a.game == 2 else A1)['mode']) < 20:
                ok = True
                break
            time.sleep(2)
        if not ok:
            raise SystemExit('could not locate the game in guest memory')
        r = Reader(m, a.game)
        s = Sampler(r, a.out, relocate=lambda: m.locate(exe_loc))
        poller = None
        if a.dl:
            sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'dlcap'))
            import dlread
            poller = dlread.DLPoller(m)
            poller.start()
        drv = Driver(desk, a.adv, a.after_keys, a.until, m, a.skip_waits, a.game, r, bool(a.shots_dir),
                    'F8 WAIT600 D WAIT600 C' if a.force_win else '')
        drv.fast = a.fast_text
        s.run(limit, drv)
        s.close()
        if poller:
            import pickle
            recs = poller.stop()
            pickle.dump(recs, open(a.dl, 'wb'))
            print('dl records %d lost %d polls %d' % (len(recs), poller.lost, poller.polls), file=sys.stderr)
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
