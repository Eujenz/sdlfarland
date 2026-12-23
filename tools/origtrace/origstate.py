"""State reader for the ORIGINAL game: turns guest memory of a running FS.EXE into one trace record (docs/testing/state-trace.md).

All addresses are FS1 virtual addresses (FS.EXE image base 0x400000); FS2 has its own table (A2) where known.
`Reader.sample()` returns a dict with exactly the schema the port emits with `farland --trace`."""
import glob
import os
import struct
import sys
import time
import zlib

from apdnames import ApdIndex

# ---- FS1 globals (docs/testing/state-trace.md lists the source of each) --------------------------------------------------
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
# Additions to the FS1 table (found live / from code: docs/testing/state-trace.md section 3)
A1.update(
    sel=0x45cca8,         # u32 pointer to the selected unit (battle UI), 0 none
    actor=0x4509a4,       # u32 pointer to the acting unit while an action runs (set 0x4020b7, cleared 0x407cfc)
    act_word=0x45c7d8,    # i32 the PLAYER's chosen action: 0 weapon, n spell id, 1000+n item
    res=0x450120,         # 0x1c-byte result entries of the running action: +0 target unit pointer, +0x14 value
    res_n=0x450990,       # i32 entry count
    pal_from=0x450ad0,    # 256 x 4 bytes: palette the fade started from
    pal_master=0x450ed0,  # 256 x 4: master palette
    pal_to=0x4512d4,      # 256 x 4: fade target
    pal_lvl=0x44d300,     # u16 fade level 0..128 (fader 0x408bc1)
)

# FS2 (found by matching code windows against FS1: tools/origtrace/a2_match.py; the rest from docs/engine/fs2.md).
A2 = dict(
    mode=0x47020c,        # u16: 1 field/battle UI, 2/3 battle, 4 script, 8 scene, 9 TOWN MAP
    ev=0x46f184,          # u16 EPISODE number (Flag[0]); the EVENT file number is derived from the buffer
    turn=0x45e6d4,        # i16 battle turn (-1 in the hub)
    ui=0x46f1d8,          # i32 battle phase (same codes as FS1)
    pc=0x466304,
    buf=0x466308,
    cur_face=0x465e8c,
    box_top=0x465ea8,
    line=0x4662c0,
    vars=0x481140,        # 100 x i16 Flag[]
    bgm=0x45e6d8,
    gold=0x46018c,
    scroll=0x46f0e0,
    map=0x46f188,
    enemy_it=0x465d98,
    units=0x477360,
    spr_tab=0x4711bc,
    apd_tab=0x4711b8,
    wait_until=0x465e44,
    hourglass=0x465e3c,
    sel=0x46f0d8,
    actor=0x4628fc,
    act_word=0x46ecc8,
    res=0x462078,
    res_n=0x4628e8,
    pal_from=0x462a28,
    pal_master=0x462e28,
    pal_to=0x46322c,
    pal_lvl=0x45e33c,
    town_en=0x45fd40,     # 16 x i32 SYS 4 location enables
    town_all=0x45fcec,    # i32 all-names toggle
    town_night=0x45fd90, town_lamp=0x45fd94, town_dark=0x45fd98,
    town_hover=0x460020,  # i32 hovered location, -1 none
    town_tab=0x45fda0,    # 15 x 0x28: rect, balloon rect, label ptr (+0x20), name ptr (+0x24)
)
UNIT = 0x7c
NSLOT = 50
SPR = 0x60
PAL_CLASSES = ((0x10, 0x20), (0x20, 0x90), (0x90, 0xd0), (0xd0, 0xf0))

MODE_NAME = {1: 'battle', 2: 'battle', 3: 'battle', 4: 'script', 8: 'scene'}

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import fsroot  # noqa: E402  (data root: FS_BASE, walk up, or the main checkout of a worktree)
BASE = fsroot.base()


def event_fingerprints(game):
    """{first 200 bytes of the file: event number} of gamedata/FS2/DATA/event*.dat (read only).  FS2 keeps no 'current event
    number' word (RunEvent 0x410460 only loads the file), so the number is recovered from the buffer's label table."""
    out = {}
    for p in glob.glob(os.path.join(BASE, 'gamedata', 'FS2' if game == 2 else 'FS', 'DATA', 'event*.dat')):
        n = os.path.basename(p)[5:-4]
        if n.isdigit():
            out[open(p, 'rb').read(200)] = int(n)
    return out


class Reader:
    def __init__(self, mem, game=1):
        self.m = mem
        self.game = game
        self.a = A2 if game == 2 else A1
        self._labels = {}
        self.stats = {}
        self.fp = event_fingerprints(game) if game == 2 else {}
        self.last_ev = 0 if game == 2 else None      # a game loaded into the town hub has no event buffer yet: event 0
        self.apd = ApdIndex(os.path.join(BASE, 'gamedata', 'FS2' if game == 2 else 'FS', 'SPRITE'))
        self.prev_pal = None
        self.hotlabels = None
        self.unit_bytes = b'\0' * (UNIT * NSLOT)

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

    def event_no(self):
        """FS1: the exe's current-event word.  FS2: the event file in the script buffer (last known while no buffer)."""
        m, a = self.m, self.a
        if self.game == 1:
            return m.u16(a['ev'])
        base = m.u32(a['buf'])
        if not base:
            return self.last_ev or m.u16(a['ev'])      # a loaded battle save never loaded an event file: episode = event number
        n = self.fp.get(m.read(base, 200))
        if n is None:
            return self.last_ev or m.u16(a['ev'])
        self.last_ev = n
        return n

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
        self.unit_bytes = ub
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
                    if row < 0:           # script sprites (race 7 in FS2 / 68 in FS1) have no loaded-APD row: nothing to name
                        out.append(u)
                        continue
                    if row not in rows and at:
                        rows[row] = struct.unpack_from('<6H', m.read(at + 0xe * row, 12))
                    fb, nf, pb, npt, ab, na = rows.get(row, (0, 0, 0, 0, 0, 0))
                    if not (ab <= ganim < ab + na) and at:
                        # during an attack / cast the sprite plays the CHAR_xxB / E file while +0x6c still names the A row:
                        # find the loaded row whose anim range holds the sprite's global anim index (V3, the "B.STAND" artefact)
                        for r2 in range(1, 64):
                            if r2 not in rows:
                                rows[r2] = struct.unpack_from('<6H', m.read(at + 0xe * r2, 12))
                            f2 = rows[r2]
                            if f2[5] and f2[4] <= ganim < f2[4] + f2[5]:
                                fb, nf, pb, npt, ab, na = f2
                                break
                    u['anim'] = ganim - ab
                    u['apd'] = [na, npt]
                    nm = self.apd.name(nf, npt, na, u['anim'], race)
                    if nm:
                        u['aname'] = nm
            out.append(u)
        return out

    def unit_id_at(self, ptr):
        """Unit id of the unit-table entry a pointer refers to (0 if it points nowhere valid)."""
        base = self.a['units']
        if not (base <= ptr < base + UNIT * NSLOT) or (ptr - base) % UNIT:
            return 0
        return struct.unpack_from('<H', self.unit_bytes, ptr - base)[0]

    # ---- palette ---------------------------------------------------------------------------------------------------
    def palette(self):
        """-> (crc32 of the live 256 x RGB, changed index runs [[lo, hi]..] since the previous call, grade % per class).
        live(i) = from + (target - from) * level >> 7 for 0xa <= i < 0xf6 while the fader runs (0x408bc1: arrays from /
        target and the level word; level 128 = target = from); the other entries keep `from`.  grade = live / master
        summed over a class of entries (the port: displayed colour of grey 128 / 128)."""
        m, a = self.m, self.a
        fr = m.read(a['pal_from'], 1024)
        to = m.read(a['pal_to'], 1024)
        ms = m.read(a['pal_master'], 1024)
        lvl = min(m.u16(a['pal_lvl']), 128)
        live = bytearray(768)
        for i in range(256):
            for k in range(3):
                f, t = fr[i * 4 + k], to[i * 4 + k]
                if 0xa <= i < 0xf6:
                    d = (t - f) * lvl
                    d = (d + (0x7f if d < 0 else 0)) >> 7
                    v = f + d
                else:
                    v = f
                live[i * 3 + k] = v & 255
        live = bytes(live)
        runs = []
        prev = self.prev_pal
        i = 0

        def same(j):
            return prev is not None and live[j * 3:j * 3 + 3] == prev[j * 3:j * 3 + 3]
        while i < 256:
            if same(i):
                i += 1
                continue
            j = i
            while j + 1 < 256 and not same(j + 1):
                j += 1
            runs.append([i, j])
            i = j + 1
        self.prev_pal = live
        grade = []
        for lo, hi in PAL_CLASSES:
            sl = sum(live[i * 3 + k] for i in range(lo, hi) for k in range(3))
            sm = sum(ms[i * 4 + k] for i in range(lo, hi) for k in range(3))
            grade.append(int(100.0 * sl / sm + 0.5) if sm else 100)
        return zlib.crc32(live), runs, grade

    # ---- town (FS2) --------------------------------------------------------------------------------------------------
    def town(self, rawmode):
        m, a = self.m, self.a
        en = struct.unpack('<16i', m.read(a['town_en'], 64))
        mask = sum(1 << i for i, v in enumerate(en) if v)
        return dict(m=1 if rawmode == 9 else 0, en=mask, all=1 if m.i32(a['town_all']) else 0,
                    night=1 if m.i32(a['town_night']) else 0, dark=1 if m.i32(a['town_dark']) else 0,
                    lamp=1 if m.i32(a['town_lamp']) else 0, hov=m.i32(a['town_hover']) if rawmode == 9 else -1)

    def hot_labels(self):
        """Event label of each of the 15 town locations (pointer at +0x20 of the 0x28-byte hotspot rows)."""
        if self.hotlabels is None:
            m, a = self.m, self.a
            tab = m.read(a['town_tab'], 0x28 * 15)
            labs = []
            for i in range(15):
                p = struct.unpack_from('<I', tab, i * 0x28 + 0x20)[0]
                labs.append(m.cstr(p, 32).decode('latin1') if p else '')
            if all(labs):
                self.hotlabels = labs
            return labs
        return self.hotlabels

    # ---- battle action -----------------------------------------------------------------------------------------------
    def battle_action(self, s):
        """sel = id of the selected unit (battle UI); act = the running action: actor id, the PLAYER's chosen action word
        (AI actions are local variables of the AI step: 'a' is absent for enemy actors), target unit ids."""
        m, a = self.m, self.a
        sel = self.unit_id_at(m.u32(a['sel']))
        s['sel'] = sel
        actor = m.u32(a['actor'])
        if actor:
            uid = self.unit_id_at(actor)
            n = m.i32(a['res_n'])
            if uid and 0 <= n <= 20:
                tgs = []
                ent = m.read(a['res'], 0x1c * n) if n else b''
                for i in range(n):
                    p = struct.unpack_from('<I', ent, i * 0x1c)[0]
                    if p:
                        tgs.append(self.unit_id_at(p))
                act = dict(u=uid, tg=tgs)
                slot = (actor - a['units']) // UNIT
                if slot < 10:                       # party slot = player-controlled: the action word is valid
                    act['a'] = m.i32(a['act_word'])
                s['act'] = act

    # ---- whole record ------------------------------------------------------------------------------------------
    def sample(self):
        """One record; torn reads (level load / mode switch: mode 0, event 0 or a script with no valid pc) are retried."""
        for _ in range(4):
            s = self._sample()
            if s['mode_raw'] and s.get('ev') is not None and (s['mode_raw'] != 4 or 'pc' in s) and \
                    (self.game == 2 or s['ev']):
                return s
        raise RuntimeError('inconsistent state')

    def _sample(self):
        m, a = self.m, self.a
        rawmode = m.u16(a['mode'])
        fs2 = self.game == 2
        ev = self.event_no()
        turn = m.i16(a['turn']) if fs2 else m.u16(a['turn'])
        s = dict(game=self.game, mode=MODE_NAME.get(rawmode, 'town' if rawmode == 9 and fs2 else 'other'), mode_raw=rawmode,
                 ev=ev, turn=max(turn, 0), ui=m.u16(a['ui']))
        if fs2:
            s['ep'] = m.u16(a['ev'])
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
        if rawmode in (1, 2, 3):
            self.battle_action(s)
        crc, runs, grade = self.palette()
        s['pal'] = crc
        s['palr'] = runs
        s['palg'] = grade
        if fs2:
            s['town'] = self.town(rawmode)
            if rawmode == 8:   # scene engine: group (0x477110), sub-scene of group 0 (0x477118), its state (0x47711c)
                s['sgrp'], s['ssub'], s['sst'] = m.i32(0x477110), m.i32(0x477118), m.i32(0x47711c)
                # guest ms: sub-scene start (0x47712c, reset at each sub init) and frame (0x477134 = now - start) relative to
                # the opening's timer origin 0x476034 (0x44e2d8)
                org = m.u32(0x476034)
                s['ssub_t0'] = (m.u32(0x47712c) - org) & 0xffffffff if org else None
                s['ssub_u'] = m.i32(0x477134)
        return s
