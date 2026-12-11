"""One measured step (self-centred spell `c` or battle item `i` of tools/origtrace/v15scen.py) on a restored battle snapshot.

This is v15drive.py's per-step logic (same restore / placement / select / sets / RNG / injected WM_COMMAND / cast-dialog answers) cut
into `prepare` + `fire`, with the waits that only existed to settle the next step removed (every run starts from a snapshot and ends
when the effect is over), and with GUEST timestamps from guest.Poller instead of host perf_counter.

  r = CastRun(inst, steps, layout)       # attaches (needs a restored, idle battle)
  r.run(n, poller_factory)               # -> dict(window_ms, ... )
"""
import json
import os
import struct
import sys
import time

import farm
sys.path.insert(0, os.path.join(farm.REPO, 'tools', 'origtrace'))
import v13drive as V                                    # noqa: E402
import v15drive as D                                    # noqa: E402
from v13drive import snapb, park_tiles                  # noqa: E402
from v3drive import seq_lines, wait_ui                  # noqa: E402
import guest                                            # noqa: E402

MAGR = {g: {i: dict(rmin=V.v3tables.w(r, 0x1e), rmax=V.v3tables.w(r, 0x20), shape=V.v3tables.w(r, 0x32), side=V.v3tables.w(r, 0x30)) for i, r in enumerate(V.v3tables.magic(g))} for g in (1, 2)}
BUF = {1: 0x45de54, 2: 0x47010c}        # spell wave buffer (set at the effect setup, released at the end gate): v18poll.py


class CastRun:
    def __init__(self, inst, steps, layout, park=None, trace=False):
        self.inst = inst
        self.game = inst.game
        self.trace = trace
        self.steps = json.load(open(steps)) if isinstance(steps, str) else steps
        V.MODEW = D.G[self.game]['modew']
        self.o = o = self._orig(inst)
        self.fails = []
        o.uw = self._uw_checked
        d = open(layout, 'rb').read()
        hdr = struct.unpack_from('<I', d, 0)[0]
        o.exp0, o.base0 = {}, {}
        st0 = self.steps[0]
        for k in range(50):
            b = bytearray(d[hdr + 0x7c * k: hdr + 0x7c * (k + 1)])
            if not struct.unpack_from('<H', b, 0)[0]:
                continue
            if k in st0['pool']:
                struct.pack_into('<h', b, 0x34, st0['pool_mgr'])
            o.exp0[k] = struct.unpack_from('<h', b, 0x2c)[0]
            o.base0[k] = bytes(b[4:6]) + bytes(b[0x24:0x26]) + bytes(b[0x28:0x2a]) + bytes(b[0x2e:0x38])
        self.inv0 = [(it, 9) for it in st0.get('inv', [])] + [(0, 0)] * (80 - len(st0.get('inv', [])))
        self.base = {int(k): tuple(v) for k, v in st0['base'].items()}
        self.pool = st0['pool']
        self.grid = V.Grid(o) if self.steps[0]['kind'] == 's' and self.game == 2 else D.Grid(o, self.game)       # 's' = targeted spell steps (v13scen.py; FS1 t1 layout: mkt1.py)
        self.park = [tuple(p) for p in park] if park else park_tiles(o, self.grid, self.base, len(self.pool))
        self.log = []

    @staticmethod
    def _orig(inst):
        """v13drive.Orig on an already attached (writable) Inst: no sampler thread, no second page-table search"""
        import hd
        o = object.__new__(V.Orig)
        o.game = inst.game
        o.a = __import__('v3lib').ADDR[inst.game]
        o.d = hd.Desktop('x')
        o.d.name = inst.desk.name
        o.d.attach(inst.pid)
        o.m = inst.mem
        o.r = None
        o.step = 0
        o.last = {}
        o.s = None
        import threading
        o.stop_ev = threading.Event()
        return o

    # --- pokes that stick ---------------------------------------------------------------------------------------------
    def _wr(self, va, data):
        o = self.o
        for _ in range(8):
            o.m.write(va, data)
            if o.m.read(va, len(data)) == bytes(data):
                return True
            time.sleep(0.05)
        self.fails.append(va)
        return False

    def _uw_checked(self, slot, off, v, fmt='<h'):
        self._wr(self.o.a['units'] + 0x7c * slot + off, struct.pack(fmt, v))

    def L(self, s):
        self.log.append(s)

    # --- state ------------------------------------------------------------------------------------------------------
    def ready(self, timeout=30.0, stable=0.5):
        """idle player phase: guest memory readable, UI 0, unit 0 present"""
        o = self.o
        t0, t_ok = time.time(), None
        while time.time() - t0 < timeout:
            try:
                ok = bool(o.m.u16(V.MODEW)) and o.ui() == 0 and struct.unpack_from('<H', o.unit(0), 0)[0] != 0
            except Exception:
                ok = False
            if ok:
                t_ok = t_ok or time.time()
                if time.time() - t_ok >= stable:
                    return True
            else:
                t_ok = None
            time.sleep(0.05)
        return False

    def _reset_units(self):
        o, game = self.o, self.game
        o.restore()
        for k in range(50):
            if k in o.exp0:
                o.m.write(o.a['units'] + 0x7c * k + 0x64, bytes(8))
                mhp, = struct.unpack_from('<h', o.base0[k], 2)
                mmp, = struct.unpack_from('<h', o.base0[k], 4)
                o.uw(k, 0x26, mhp)
                o.uw(k, 0x2a, mmp)
        for k, (x, y) in self.base.items():
            o.uw(k, 8, x, '<i')
            o.uw(k, 0xc, y, '<i')
        for sl, (x, y) in zip(self.pool, self.park):
            o.uw(sl, 8, x, '<i')
            o.uw(sl, 0xc, y, '<i')
        for k, (it, c) in enumerate(self.inv0):
            self._wr(D.G[game]['inv'] + 4 * k, struct.pack('<hh', it, c))

    def prepare(self, n):
        """everything up to (not including) the cast command: units restored, dummies / friends placed, caster selected (UI 1),
        sets poked, RNG words not yet.  Returns the plan dict or None."""
        o, game, st = self.o, self.game, self.steps[n - 1]
        game_g = D.G[game]
        if st['kind'] == 's':
            return self._prepare_s(n)
        if not self.ready():
            self.L('step %d: not idle' % n)
            return None
        self._reset_units()
        time.sleep(0.15)
        ai = st['actor']
        ax, ay = self.base[ai]
        place = {}
        who = {'C': [ai], 'U': [ai], 'F': sorted(self.base), 'E': []}
        taken = set(self.base.values())
        fc = struct.unpack_from('<H', o.unit(ai), 6)[0]
        tile = (ax, ay)
        pool = self.pool
        if st['kind'] == 'c':
            for i, p in enumerate(st['place']):
                t = D.find_tile(self.grid, ax, ay, p['d'], p['dir'], fc, taken, i)
                if t is None:
                    self.L('step %d: no free tile for %s' % (n, p))
                    continue
                taken.add(t)
                place[pool[i]] = t
                who['D%d' % i] = [pool[i]]
            who['E'] = list(place)
            if st['shape'] == 5 and pool[0] in place:
                tile = place[pool[0]]
        else:
            tk = st['tkind']
            party_slots = sorted(self.base)
            if tk == 'self':
                who['T'] = [ai]
            else:
                tgt = pool[0] if tk == 'dummy' else st.get('target_slot', [k for k in party_slots if k != ai][(n * 3) % (len(party_slots) - 1)])
                td = st.get('tdist', 1)
                adj = None
                if td == 1:
                    h0 = (self.grid.cell(ax, ay) or (0,))[0]
                    for dx, dy in ((0, 1), (1, 0), (-1, 0), (0, -1)):
                        c = (ax + dx, ay + dy)
                        hc = (self.grid.cell(*c) or (0,))[0]
                        # V37: a weapon cannot strike across a height step > 4 (rules.c: FS2 w2 slots 2 - 6 were refused on both sides)
                        if st['kind'] == 'w' and abs(hc - h0) > 4:
                            self.L('step %d: skip %s (height %d vs %d)' % (n, c, hc, h0))
                            continue
                        if self.grid.free(*c) and c not in taken:
                            adj = c
                            break
                else:
                    adj = D.find_tile(self.grid, ax, ay, td, 'any', fc, taken, n)
                if adj is None:
                    self.L('step %d: no free tile next to the user' % n)
                    return None
                place[tgt] = adj
                who['T'] = [tgt]
                tile = adj
        sets = D.resolve_sets(st, who, st['sets'])
        if st['kind'] == 'w':       # V37 weapon steps: the target and the sets (a weapon) must be in place before the unit is selected (the attack marks are built then)
            for sl, (x, y) in place.items():
                o.uw(sl, 8, x, '<i')
                o.uw(sl, 0xc, y, '<i')
            D.apply_sets(o, sets)
            time.sleep(0.2)
        for _try in range(3):
            o.cursor(ax, ay)
            o.keys('ENTER')
            wait_ui(o, 1, 12.0)
            if o.ui() == 1:
                break
            time.sleep(1.0)
        if o.ui() != 1:
            self.L('step %d: unit not selected (ui %d)' % (n, o.ui()))
            return None
        for sl, (x, y) in place.items():
            o.uw(sl, 8, x, '<i')
            o.uw(sl, 0xc, y, '<i')
        D.apply_sets(o, sets)
        time.sleep(0.2)
        if self.trace:
            self.pre = (o.snap(), snapb(o), D.xsnap(o), D.inv_read(o, game))
        ttile = tile
        if st['kind'] == 'c':
            ttile = place.get(pool[0], (ax, ay)) if st['shape'] == 5 else (ax, ay)
        return dict(actor=ai, tile=tile, place=place, sets=sets, ttile=ttile, ax=ax, ay=ay)

    def _prepare_s(self, n):
        """FS2 targeted spell (v13scen.py kinds e / f / l; v13drive.py main per step): units restored, caster selected, the cast command injected, the
        range map read and the target tile + extras chosen and occupied.  Stops in target mode (UI 3) with the RNG words not yet written."""
        o, st = self.o, self.steps[n - 1]
        if not self.ready():
            self.L('step %d: not idle' % n)
            return None
        self._reset_units()
        time.sleep(0.3)
        ai = st['actor']
        ax, ay = self.base[ai]
        pool, party_slots = self.pool, sorted(self.base)
        for _try in range(3):
            o.cursor(ax, ay)
            o.keys('ENTER')
            wait_ui(o, 1, 12.0)
            if o.ui() == 1:
                break
            time.sleep(1.0)
        if o.ui() != 1:
            self.L('step %d: unit not selected (ui %d)' % (n, o.ui()))
            return None
        o.post_cmd(5000 + st['id'], 3)
        time.sleep(1.5)
        if not (o.m.u16(V.MODEW) and o.ui() == 3):
            self.L('step %d: no target mode (ui %d)' % (n, o.ui()))
            return None
        fr = None
        if st['tkind'] == 'f':       # V35: friend spells (v13drive.py main): a party pair whose distance fits the spell's range; nobody is moved
            fr = V.pick_friend(self.grid, self.base, st, MAGR[self.game][st['id']])
            if fr is None:
                self.L('step %d: no friend pair in range' % n)
                return None
            _, ai2, main_slot, ex_slots = fr
            if ai2 != ai:
                self.L('step %d: caster changed %d -> %d' % (n, ai, ai2))
                return None
        rm = V.range_map(o, self.game)
        occ = V.units_at(o)
        if fr:
            tile, extras = tuple(self.base[main_slot]), [tuple(self.base[k]) for k in ex_slots]
        else:
            main_slot = pool[st.get('pool_main', 0)]
            ex_slots = [x for x in pool if x != main_slot][:st['nex']]
            involved = {main_slot, *ex_slots, ai}
            occ_wo = {k: v for k, v in occ.items() if k not in (main_slot, *ex_slots)}
            tile, extras = V.choose(o, self.grid, st, rm, ax, ay, occ_wo, involved, party_slots)
        if tile is None:
            self.L('step %d: no tile' % n)
            return None
        place = {main_slot: tile}
        for sl, p in zip(ex_slots, extras):
            place[sl] = p
        if st['tkind'] != 'f':
            for sl, (x, y) in place.items():
                o.uw(sl, 8, x, '<i')
                o.uw(sl, 0xc, y, '<i')
        sets = []
        if fr:
            sets += ['%d:hp=10' % sl for sl in place]
        for s_ in st['sets']:
            who, rest = s_.split(':')
            sets.append('%d:%s' % (ai if who == 'C' else main_slot if who == 'T' else ex_slots[0] if ex_slots else main_slot, rest))
        D.apply_sets(o, sets)
        return dict(actor=ai, tile=tile, place=place, sets=sets, ttile=tile, ax=ax, ay=ay)

    def _start_s(self, n, pl, info, timeout=60.0):
        """cursor onto the target tile + ENTER; the cast question (a popup: the mode word reads 0) is answered with C"""
        o, st = self.o, self.steps[n - 1]
        o.cursor(*pl['tile'])
        o.rng_set(*st['rng'])
        o.keys('ENTER')
        t1 = time.time()
        while time.time() - t1 < timeout and o.m.u16(V.MODEW) and o.ui() == 3:
            time.sleep(0.05)
        if not o.m.u16(V.MODEW):
            info['popup'] = True
            o.keys('C')
        elif o.ui() == 3:
            info['refused'] = 'enter refused'

    # --- the measured part ---------------------------------------------------------------------------------------------
    def fire(self, n, pl, poller, timeout=150.0):
        """inject the command and answer the dialogs until the effect has started; returns when the animation is over
        (mode word back to 1 and UI 0 for 1 s) or on timeout."""
        o, game, st = self.o, self.game, self.steps[n - 1]
        MODEW = V.MODEW
        o.rng_set(*st['rng'])
        t_fire = time.perf_counter()
        info = dict(refused=False)
        if st['kind'] == 's':
            self._start_s(n, pl, info)
        elif st['kind'] == 'c':
            o.post_cmd(5000 + st['id'], 3)
            ttile = pl['ttile']
            t_start = time.time()
            last_c = last_e = 0.0
            nc = ne = 0
            started = False
            while time.time() - t_start < timeout and not started:
                time.sleep(0.1)
                try:
                    rd = o.m.u16(MODEW)
                except Exception:
                    rd = 0
                if rd >= 2:
                    started = True
                    break
                if rd and o.ui() == 3:
                    if time.time() - last_e > 3.0 and ne < 4:
                        o.cursor(*ttile)
                        o.keys('ENTER')
                        last_e = time.time()
                        ne += 1
                    elif ne >= 4 and time.time() - last_e > 6.0:
                        o.keys('A')
                        info['refused'] = 'target'
                        break
                    continue
                if not rd:
                    if time.time() - last_c > 3.0:
                        if nc >= 8:
                            o.keys('A')
                            info['refused'] = 'popup'
                            break
                        o.keys('C')
                        last_c = time.time()
                        nc += 1
                    continue
                if nc and rd == 1 and o.ui() == 0 and time.time() - last_c > 8.0:
                    break
        elif st['kind'] == 'w':
            # V37: the unit is in its move / attack mode (UI 1); a click on a marked enemy = path + attack in one Execute(0)
            o.cursor(*pl['tile'])
            o.keys('ENTER')
            t1 = time.time()
            while time.time() - t1 < 4.0 and o.m.u16(MODEW) == 1 and o.ui() == 1:
                time.sleep(0.05)
            if o.m.u16(MODEW) == 1 and o.ui() == 1:
                # one click refused: click a free tile next to the target first (virtual move, marks rebuilt from there), then the target
                tx, ty = pl['tile']
                adj = [(tx + dx, ty + dy) for dx, dy in ((0, 1), (1, 0), (-1, 0), (0, -1))]
                adj = sorted((c for c in adj if self.grid.free(*c)), key=lambda c: (abs(c[0] - pl['ax']) + abs(c[1] - pl['ay']), c[1], c[0]))   # the port's seq walk (start_attack): nearest, then row-major
                info['clicks'] = 2
                # V37 (w2w step 10): the nearest free tile may be out of reach; the port's start_attack only takes reachable ones, so try them in order
                for c in adj:
                    o.cursor(*c)
                    o.keys('ENTER')
                    time.sleep(0.8)
                    o.cursor(tx, ty)
                    o.rng_set(*st['rng'])
                    o.keys('ENTER')
                    t1 = time.time()
                    while time.time() - t1 < 4.0 and o.m.u16(MODEW) == 1 and o.ui() == 1:
                        time.sleep(0.05)
                    if not (o.m.u16(MODEW) == 1 and o.ui() == 1):
                        break
                    info['clicks'] += 2
                if o.m.u16(MODEW) == 1 and o.ui() == 1:
                    info['refused'] = 'attack'
                    o.keys('ESC')
        else:
            o.post_cmd(6000 + st['id'] - 1000, 4)
            time.sleep(0.5)
            if not (o.m.u16(MODEW) and o.ui() == 4):
                info['refused'] = 'no item target mode'
            else:
                o.cursor(*pl['tile'])
                o.keys('ENTER')
                t1 = time.time()
                while time.time() - t1 < 30 and o.m.u16(MODEW) and o.ui() == 4:
                    time.sleep(0.1)
                if not o.m.u16(MODEW):
                    o.keys('A')
                    info['refused'] = 'item popup'
                elif o.ui() == 4:
                    info['refused'] = 'item target'
        # wait for the end: the wave buffer released (or never set) and the mode word back to 1 / UI 0 for 1 s
        t_end0 = time.time()
        ok1 = None
        while time.time() - t_end0 < timeout and not info['refused']:
            try:
                good = o.m.u16(MODEW) == 1 and o.ui() == 0
            except Exception:
                good = False
            if not info['refused'] and self._released(poller):
                break
            if good:
                ok1 = ok1 or time.time()
                if time.time() - ok1 > 1.0:
                    break
            else:
                ok1 = None
            time.sleep(0.05)
        info['t_fire_host'] = t_fire
        return info

    def _released(self, poller):
        b0, rel = self.window(poller)
        return rel is not None

    def window(self, poller):
        """(set_row, release_row) of the wave buffer in the poller rows: first non-zero -> first later zero (readable memory only)"""
        rows = [r for r in poller.rows if r[2].get('mode')]
        b0 = next((r for r in rows if r[2]['buf']), None)
        rel = None
        if b0 is not None:
            rel = next((r for r in rows if r[0] > b0[0] and not r[2]['buf']), None)
        return b0, rel

    def run(self, n, record_hook=None, extra_watch=None, tail_ms=0, pl=None):
        """pl: a plan returned by prepare() earlier (V32 second-level snapshot: the state was saved right after prepare); None = prepare now"""
        pl = pl or self.prepare(n)
        if pl is None:
            return dict(ok=False, error='prepare failed', log=self.log)
        clk = self._clock()
        watch = dict(buf=('u32', BUF[self.game]), mode=('u16', V.MODEW), ui=('u16', self.o.a['ui']))
        watch.update(extra_watch or {})
        p = guest.Poller(self.o.m, clk, watch)
        if record_hook:
            p.hook = record_hook
        p.start()
        g_fire = p.now_ms()
        info = self.fire(n, pl, p)
        time.sleep(0.05 + tail_ms / 1000.0)
        p.stop()
        b0, rel = self.window(p)
        res = dict(ok=True, step=n, name=self.steps[n - 1]['name'], plan=dict(actor=pl['actor'], tx=pl['tile'][0], ty=pl['tile'][1],
                                                                       place={str(k): v for k, v in pl['place'].items()}, sets=pl['sets']),
                   refused=info['refused'], clicks=info.get('clicks', 1), g_fire_ms=g_fire, polls=p.reads, poll_errors=p.errors)
        if b0 and rel:
            res['window_ms'] = (rel[1] - b0[1]) & 0xffffffff
            res['window_host_s'] = round(rel[0] - b0[0], 4)
            res['g_set_ms'], res['g_rel_ms'] = b0[1], rel[1]
        else:
            res['window_ms'] = None
        res['rows'] = [(round(r[0], 4), r[1], r[2]['buf'], r[2]['mode'], r[2]['ui']) for r in p.rows][:400]
        if extra_watch:      # every change of every watched word with its guest ms: [guest_ms, {name: value}]
            res['wrows'] = [(r[1], r[2]) for r in p.rows]
        res['log'] = self.log
        return res

    def _clock(self):
        if not getattr(self, 'clk', None):
            self.clk = guest.find_clock(self.o.m)
        return self.clk
