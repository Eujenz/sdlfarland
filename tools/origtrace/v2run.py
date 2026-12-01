"""V2 driver: load an injected save into the ORIGINAL, then end every player turn (F10 + Alt+Y) so the enemies act, and keep
tracing whatever the game does next (game over, scripted defeat, ...).  Optional guest-memory pokes (documented in the report).

  python v2run.py --inst 9 --game 2 --save ev3b2_SAVE30.DAT --slot 30 --secs 420 --out o.jsonl [--poke-hp TURN] [--no-end]

--end-after N   start ending turns only once the turn counter is >= N (default 0)
--poke-hp T     when the (exe) turn counter reaches T set HP of every party unit (slots 0..9, id != 0, state 0) to 1 ONCE per
                turn change - the only write made (unit table 0x477360 + 0x7c * slot + 0x26)
--poke-slot S   restrict the poke to one slot
--no-end        never press F10 (observe only)
Stops early when the process dies or `--secs` elapse."""
import argparse
import json
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hd                       # noqa: E402,F401
import inst as instmod          # noqa: E402
from guestmem import GuestMem   # noqa: E402
from origstate import Reader, A1, A2  # noqa: E402
from sampler import Sampler     # noqa: E402
import run_orig                 # noqa: E402


class V2Driver(run_orig.Driver):
    def __init__(self, *a, end_after=0, poke_hp=None, poke_slot=None, no_end=False, **k):
        super().__init__(*a, **k)
        self.end_after, self.poke_hp, self.poke_slot, self.no_end = end_after, poke_hp, poke_slot, no_end
        self.last_end = -99
        self.poked_turn = None
        self.log = []

    def __call__(self, s, t):
        r = super().__call__(s, t)
        if self.busy:
            return r
        if s['mode'] == 'battle' and s.get('phase') == 'player' and s['ui'] == 0 and s['units']:
            if self.poke_hp is not None and s['turn'] >= self.poke_hp and self.poked_turn != s['turn']:
                self.poked_turn = s['turn']
                base = self.A['units']
                for u in s['units']:
                    if u['slot'] < 10 and u['st'] == 0 and (self.poke_slot is None or u['slot'] in self.poke_slot):
                        self.mem.write(base + 0x7c * u['slot'] + 0x26, struct.pack('<h', 1))
                        self.log.append('poke hp=1 slot %d id %d turn %d t=%.1f' % (u['slot'], u['id'], s['turn'], t))
            if not self.no_end and s['turn'] >= self.end_after and self.t_player is not None and t - self.t_player > 2.0 \
                    and t - self.last_end > 4.0:
                self.last_end = t
                self.log.append('F10 turn %d t=%.1f' % (s['turn'], t))
                self._press('F10 WAIT700 A+Y')
        return r


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, default=9)
    ap.add_argument('--game', type=int, default=2)
    ap.add_argument('--save')
    ap.add_argument('--slot', type=int, default=30)
    ap.add_argument('--out', required=True)
    ap.add_argument('--secs', type=float, default=420)
    ap.add_argument('--adv', type=int, default=800)
    ap.add_argument('--settle', type=float, default=2)
    ap.add_argument('--end-after', type=int, default=0)
    ap.add_argument('--poke-hp', type=int)
    ap.add_argument('--poke-slot', help='comma list of party slots to poke (default all)')
    ap.add_argument('--no-end', action='store_true')
    ap.add_argument('--keep', action='store_true')
    ap.add_argument('--attach', action='store_true', help='use the served instance --inst (serve.py) instead of booting one')
    a = ap.parse_args()
    if a.attach:
        info = json.load(open(os.path.join(instmod.OUT, 'inst%d' % a.inst, 'inst.json')))
        I = instmod.Instance(a.inst, game=a.game, keep=True)
        I.desk = hd.Desktop('x')
        I.desk.name = info['desktop']
        I.desk.attach(info['pid'])
        I.pid = info['pid']
        I.stop = lambda: None
    else:
        I = instmod.Instance(a.inst, game=a.game, save=a.save, keep=a.keep)
        I.prepare()
    try:
        t0 = time.time()
        if not a.attach:
            I.boot()
            I.launch_game()
            I.load_slot(a.slot)
            time.sleep(a.settle)
        print('game started after %.0f s' % (time.time() - t0), file=sys.stderr)
        m = GuestMem(I.pid, writable=True)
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
        drv = V2Driver(I.desk, a.adv, '', 'x', m, False, a.game, r, end_after=a.end_after, poke_hp=a.poke_hp,
                       poke_slot={int(x) for x in a.poke_slot.split(',')} if a.poke_slot else None, no_end=a.no_end)
        s.run(a.secs, drv)
        s.close()
        print('\n'.join(drv.log), file=sys.stderr)
        print('samples %d written %d errors %d, %.1f s' % (s.n, s.written, s.errors, time.time() - s.t0), file=sys.stderr)
    finally:
        I.stop()


if __name__ == '__main__':
    main()
