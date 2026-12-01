"""State reader for the ORIGINAL game: turns guest memory of a running FS.EXE into one trace record (docs/state-trace.md).

All addresses are FS1 virtual addresses (FS.EXE image base 0x400000); FS2 has its own table (A2) where known.
`Reader.sample()` returns a dict with exactly the schema the port emits with `farland --trace`."""
import struct
import time

# ---- FS1 globals (docs/state-trace.md lists the source of each) --------------------------------------------------
A1 = dict(
    mode=0x45de6c,        # u16 game mode: 1 field/battle UI, 2 battle, 3 battle anim, 4 script, 8 credits
    ev=0x45cf8c,          # u16 current EVENT number
    turn=0x45cf90,        # u16 stage / battle turn counter
    pc=0x4542e8,          # u32 script pointer (absolute, inside the event buffer)
    buf=0x4542ec,         # u32 event file buffer base
    cur_face=0x453e74,    # i32 id of the last FACE op
    box_top=0x454298,     # i32 1 = top box
    line=0x4542a4,        # i32 SAY line counter
    vars=0x46d240,        # 26 x i16 script variables a..z
    bgm=0x44d4f0,         # i16 current BGM
    gold=0x44eb94,        # i32
    scroll=0x45ccb0,      # i32 x, i32 y (0x45ccb4)
    map=0x45cfb8,         # i32 map number
    ui=0x45cfdc,          # u16 battle UI state (0 idle ... 7 enemy phase)
    enemy_it=0x453df0,    # i32 enemy-phase iterator (slot of the acting enemy)
    units=0x463840,       # 50 x 0x7c
    spr_tab=0x45ee14,     # ptr to sprite instances (0x60 bytes each, handle-1)
    apd_tab=0x45ee10,     # ptr to loaded-APD rows (0xe bytes)
    wait_until=0x453e70,  # u32 script wait deadline
    hourglass=0x453e68,
    tick_base=0,
)
UNIT = 0x7c
NSLOT = 50
SPR = 0x60

MODE_NAME = {1: 'battle', 2: 'battle', 3: 'battle', 4: 'script', 8: 'scene'}


class Reader:
    def __init__(self, mem, game=1):
        self.m = mem
        self.game = game
        self.a = A1
        self._labels = {}
        self.stats = {}

    # ---- script ------------------------------------------------------------------------------------------------
    def labels(self, base):
        """Parse the label table of the event buffer at `base` (name\\0 + u32 offset, ends at an 0xFF byte)."""
        raw = self.m.read(base, 4096)
        key = (base, hash(raw[:256]))      # the buffer address is reused by the next event file
        if key in self._labels:
            return self._labels[key]
        labs, i = [], 0
        while i < len(raw) - 5 and raw[i] != 0xFF:
            j = raw.find(b'\0', i)
            if j < 0 or j + 5 > len(raw):
                break
            labs.append((struct.unpack_from('<I', raw, j + 1)[0], raw[i:j].decode('latin1')))
            i = j + 5
        labs.sort()
        if labs:
            self._labels[key] = labs
        return labs

    def script(self):
        m, a = self.m, self.a
        pc, base = m.u32(a['pc']), m.u32(a['buf'])
        if not base or not (0 <= pc - base < 0x40000):
            return None
        off = pc - base
        raw = m.read(pc, 400)
        op = raw[1] if raw[0] == 0xFF else -1
        label = ''
        for o, n in self.labels(base):
            if o <= off:
                label = n
        r = dict(pc=off, op=op, label=label)
        # A SAY waits for its click with the script pointer already PAST the text (checked live), so the dialogue
        # line on screen is the SAY string that ends exactly at pc.  (op == 6 itself: text about to be drawn.)
        # The click wait is the HOURGLASS op (FF 18 n) that follows the page's SAY ops; pc is already past it.
        say = None
        back = m.read(pc - 600, 600)
        end = len(back)
        if back[end - 3:end - 1] == b'\xff\x18' or back[end - 3] == 0xFF and back[end - 2] == 0x18:
            end -= 3
            lines = []
            while end > 1 and back[end - 1] == 0:
                i = back.rfind(b'\xff\x06', 0, end - 1)
                if i < 0 or back.find(b'\0', i + 2) != end - 1:
                    break
                lines.insert(0, back[i + 2:end - 1])
                end = i
            if lines:
                say = b'\n'.join(lines)
                # face / box of this page = nearest FACE op (FF 04|05 int) before its first SAY; the exe's last-face
                # word 0x453e74 already shows the NEXT page's face while the pointer still waits on that FACE op
                j = max(back.rfind(b'\xff\x04', 0, end + 1), back.rfind(b'\xff\x05', 0, end + 1))
                if j >= 0 and end - j < 200:
                    fv = back[j + 2]
                    r['face'] = struct.unpack_from('<i', back, j + 3)[0] if fv == 0x80 else (fv - 256 if fv > 127 else fv)
                    r['box'] = 'top' if back[j + 1] == 4 else 'bottom'
        if back[-3] == 0xFF and back[-2] == 0x18:
            r['hg'] = 1                           # pointer is right behind a HOURGLASS (click wait), text recognised or not
        if say is not None:
            r['say'] = say.decode('latin1')       # raw Big5 bytes as latin-1 code points (== port)
        return r

    # ---- units ---------------------------------------------------------------------------------------------------
    def units(self):
        m, a = self.m, self.a
        ub = None
        for attempt in range(6):                # double read: a table caught mid-rewrite differs between the two reads;
            strict = attempt < 4                # a page that stays unmapped is a legit demand-zero page (slot 49 tail)
            try:
                ub = m.read(a['units'], UNIT * NSLOT, strict=strict)
                if ub == m.read(a['units'], UNIT * NSLOT, strict=strict):
                    break
            except IOError:
                pass
            time.sleep(0.003)
        else:
            raise RuntimeError('unit table unstable')
        sp = m.u32(a['spr_tab'])
        at = m.u32(a['apd_tab'])
        rows = {}
        out = []
        sprites = None
        for i in range(NSLOT):
            b = ub[i * UNIT:(i + 1) * UNIT]
            uid, race, lvl, fac = struct.unpack_from('<4H', b, 0)
            if not uid:
                continue
            x, y = struct.unpack_from('<2i', b, 8)
            st, md = struct.unpack_from('<2H', b, 0x10)
            mhp, hp, mmp, mp = struct.unpack_from('<4h', b, 0x24)
            moved, acted = struct.unpack_from('<2i', b, 0x5c)
            exp = struct.unpack_from('<h', b, 0x2c)[0]
            apdid, hb, hs, ho = struct.unpack_from('<4i', b, 0x6c)
            u = dict(slot=i, id=uid, race=race, lv=lvl, x=x, y=y, f=fac, st=st, md=md, hp=hp, mhp=mhp, mp=mp, mmp=mmp, exp=exp,
                     moved=moved, acted=acted, vis=0)
            if hb > 0 and sp:
                if sprites is None:
                    sprites = m.read(sp, SPR * 128)
                e = sprites[(hb - 1) * SPR:hb * SPR]
                if len(e) == SPR:
                    flags = e[0x56]
                    u['vis'] = 1 if (flags & 1 and flags & 2) else 0
                    u['sx'], u['sy'] = struct.unpack_from('<2h', e, 0x2e)
                    ganim = struct.unpack_from('<H', e, 0x4e)[0]
                    u['pat'] = struct.unpack_from('<H', e, 0x4c)[0]
                    u['flip'] = 1 if e[0x57] & 0x10 else 0
                    row = apdid - 1
                    if row not in rows and at:
                        rows[row] = struct.unpack_from('<6H', m.read(at + 0xe * row, 12))
                    fb, nf, pb, npt, ab, na = rows.get(row, (0, 0, 0, 0, 0, 0))
                    u['anim'] = ganim - ab
                    u['apd'] = [na, npt]
            out.append(u)
        return out

    # ---- whole record ------------------------------------------------------------------------------------------
    def sample(self):
        """One record; torn reads (level load / mode switch: mode 0, event 0 or a script with no valid pc) are retried."""
        for _ in range(4):
            s = self._sample()
            if s['mode_raw'] and s['ev'] and (s['mode_raw'] != 4 or 'pc' in s):
                return s
        raise RuntimeError('inconsistent state')

    def _sample(self):
        m, a = self.m, self.a
        rawmode = m.u16(a['mode'])
        s = dict(game=self.game, mode=MODE_NAME.get(rawmode, 'other'), mode_raw=rawmode,
                 ev=m.u16(a['ev']), turn=m.u16(a['turn']), ui=m.u16(a['ui']))
        if rawmode == 4:
            sc = self.script()
            if sc:
                s.update(sc)
            s.setdefault('face', m.i32(a['cur_face']))
            s.setdefault('box', 'top' if m.i32(a['box_top']) else 'bottom')
        s['vars'] = list(struct.unpack('<26h', m.read(a['vars'], 52)))
        s['bgm'] = m.i16(a['bgm'])
        s['gold'] = m.i32(a['gold'])
        s['cam'] = list(struct.unpack('<2i', m.read(a['scroll'], 8)))
        s['map'] = m.i32(a['map'])
        if rawmode in (1, 2, 3):
            ui = s['ui']
            s['phase'] = {0: 'player', 1: 'player', 2: 'player', 3: 'player', 4: 'player', 5: 'act', 6: 'busy',
                          7: 'enemy'}.get(ui, 'player')
            if ui == 7:
                s['active'] = m.i32(a['enemy_it'])
        s['units'] = self.units()
        return s
