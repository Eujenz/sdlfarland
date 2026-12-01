"""V3-V5 helpers for driving the ORIGINAL in a served instance (serve.py): guest-memory pokes, the tile cursor words, real keys.

Per game (FS1 / FS2 addresses; cursor words found by a2_match.py reversed, RNG from the Wichmann-Hill code 0x43d0c8 / 0x452b6):
"""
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
from origstate import Reader, A1, A2  # noqa: E402
from sampler import Sampler     # noqa: E402

ADDR = {
    1: dict(cur=0x45d008, rng=0x44efb8, ui=0x45cfdc, units=0x463840),
    2: dict(cur=0x46f200, rng=0x4605f4, ui=0x46f1d8, units=0x477360),
}


class Orig:
    def __init__(self, inst, game, out=None):
        self.game = game
        self.a = ADDR[game]
        info = json.load(open(os.path.join(instmod.OUT, 'inst%d' % inst, 'inst.json')))
        self.d = hd.Desktop('x')
        self.d.name = info['desktop']
        self.d.attach(info['pid'])
        self.m = GuestMem(info['pid'], writable=True)
        modew = 0x47020c if game == 2 else 0x45de6c
        for _ in range(10):
            if self.m.locate(instmod.EXE[game]):
                ok = False
                for i in range(len(self.m.cands)):
                    self.m.use(i)
                    if self.m.u16(modew) in range(1, 10):
                        ok = True
                        break
                if ok:
                    break
            time.sleep(2)
        self.r = Reader(self.m, game)
        self.step = 0
        self.last = {}
        self.s = None
        self.stop_ev = threading.Event()
        if out:
            orig_sample = self.r.sample

            def sample():
                x = orig_sample()
                if self.step:
                    x['step'] = self.step
                return x
            self.r.sample = sample
            self.s = Sampler(self.r, out, relocate=lambda: self.m.locate(instmod.EXE[game]))
            self.th = threading.Thread(target=self._loop, daemon=True)
            self.th.start()

    def _loop(self):
        nxt = time.time()
        while not self.stop_ev.is_set():
            smp, ch = self.s.step()
            if smp is not None:
                self.last['s'] = smp
            nxt += 1 / 30.0
            dl = nxt - time.time()
            if dl > 0:
                time.sleep(dl)
            else:
                nxt = time.time()

    def close(self):
        self.stop_ev.set()
        if self.s:
            self.th.join(2)
            self.s.close()

    # --- memory ---------------------------------------------------------------------------------------------
    def ui(self):
        return self.m.u16(self.a['ui'])

    def unit(self, slot):
        return self.m.read(self.a['units'] + 0x7c * slot, 0x7c)

    def uw(self, slot, off, v, fmt='<h'):
        self.m.write(self.a['units'] + 0x7c * slot + off, struct.pack(fmt, v))

    def rng_get(self):
        return struct.unpack('<3i', self.m.read(self.a['rng'], 12))

    def rng_set(self, x, y, z):
        self.m.write(self.a['rng'], struct.pack('<3i', x, y, z))

    def cursor(self, x, y):
        self.m.write(self.a['cur'], struct.pack('<ii', x, y))

    def snap(self):
        """per slot: (id, hp, mp, exp, level, state, x, y) like the port's SEQ lines"""
        out = {}
        for k in range(50):
            b = self.unit(k)
            uid, race, lv, fc = struct.unpack_from('<4H', b, 0)
            if not uid:
                continue
            x, y = struct.unpack_from('<2i', b, 8)
            st = struct.unpack_from('<H', b, 0x10)[0]
            mhp, hp, mmp, mp, exp = struct.unpack_from('<5h', b, 0x24)
            out[k] = (uid, hp, mp, exp, lv, st, x, y)
        return out

    def restore(self):
        """same restore as the port's seq_update: HP/MP full, state 0 (not 9 / 10), buffs 0, moved / acted 0"""
        for k in range(50):
            b = self.unit(k)
            uid = struct.unpack_from('<H', b, 0)[0]
            mhp, hp, mmp, mp, exp = struct.unpack_from('<5h', b, 0x24)
            if not uid or mhp <= 0:
                continue
            st = struct.unpack_from('<H', b, 0x10)[0]
            if not hasattr(self, 'exp0'):
                self.exp0 = {}
            if k in self.exp0:
                self.uw(k, 0x2c, self.exp0[k])
                self.m.write(self.a['units'] + 0x7c * k + 0x04, self.base0[k][:2])      # level
                self.m.write(self.a['units'] + 0x7c * k + 0x24, self.base0[k][2:4])     # max HP
                self.m.write(self.a['units'] + 0x7c * k + 0x28, self.base0[k][4:6])     # max MP
                self.m.write(self.a['units'] + 0x7c * k + 0x2e, self.base0[k][6:16])    # STR DEF WIS MGR AGR
            else:
                self.exp0[k] = exp
                if not hasattr(self, 'base0'):
                    self.base0 = {}
                self.base0[k] = b[4:6] + b[0x24:0x24 + 2] + b[0x28:0x28 + 2] + b[0x2e:0x2e + 10]
            self.uw(k, 0x26, mhp)
            self.uw(k, 0x2a, mmp)
            if st not in (9, 10):
                self.uw(k, 0x10, 0, '<H')
            self.m.write(self.a['units'] + 0x7c * k + 0x4c, bytes(10))
            self.m.write(self.a['units'] + 0x7c * k + 0x5c, bytes(4))
            self.m.write(self.a['units'] + 0x7c * k + 0x60, bytes(4))

    # --- command injection (state-trace.md 11) -------------------------------------------------------------------
    HOOK = {1: dict(jt=0x4185ee, dflt=0x41675f, post=0x44b274, cave=0x44ae00, var=0x44af00),
            2: dict(jt=0x41f84b, dflt=0x41d92d, post=0x45c290, cave=0x45d900, var=0x45da00)}

    def hook_install(self):
        """patch the wndproc's WM_KEYDOWN jump table so that VK_END (case 6 = ignored keys) runs a stub that does
        PostMessage(hwnd, WM_COMMAND, [var], 0): the same message the popup menu sends (5000 + spell, 6000 + item)"""
        h = self.HOOK[self.game]
        c = h['cave']
        code = bytes([0xA1]) + struct.pack('<I', h['var']) + bytes([0x6A, 0x00, 0x50, 0x68]) + struct.pack('<I', 0x111)             + bytes([0xFF, 0x75, 0x08, 0xFF, 0x15]) + struct.pack('<I', h['post'])
        jmp = c + len(code)
        code += bytes([0xE9]) + struct.pack('<i', h['dflt'] - (jmp + 5))
        self.m.write(c, code)
        self.m.write(h['var'], bytes(4))
        self.m.write(h['jt'], struct.pack('<I', c))

    def post_cmd(self, cmd):
        h = self.HOOK[self.game]
        self.m.write(h['var'], struct.pack('<I', cmd))
        self.d.keys('END')

    # --- keys -----------------------------------------------------------------------------------------------
    def keys(self, k):
        self.d.keys(k)

    def idle(self):
        s = self.last.get('s')
        return s is not None and s['mode'] == 'battle' and s.get('phase') == 'player' and s['ui'] == 0 and self.ui() == 0

    def wait_idle(self, timeout=40, stable=1.0):
        t0 = time.time()
        t_ok = None
        while time.time() - t0 < timeout:
            if self.idle():
                if t_ok is None:
                    t_ok = time.time()
                if time.time() - t_ok >= stable:
                    return True
            else:
                t_ok = None
            time.sleep(0.1)
        return False

    def readable(self, timeout=6.0):
        """the guest memory reads as zeros while a popup menu / dialog runs its modal loop: wait until it is readable"""
        modew = 0x47020c if self.game == 2 else 0x45de6c
        t = time.time()
        while time.time() - t < timeout:
            if self.m.u16(modew):
                return True
            time.sleep(0.1)
        return False
