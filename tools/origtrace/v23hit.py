"""V23 item 3 / V5: measure HitRoll / MagicHit of the ORIGINAL directly.  A 60-byte stub in the zero padding after .text (same cave as v3lib's command hook; the
host writes the code once, then only data words) calls the exe's own success-roll function N times in a loop with the attacker / defender pointers of two
live battle units and counts the successes.  The host runs it with a real VK_END key press (the wndproc's jump-table case for ignored keys, state-trace.md 11).
The function draws from the exe's own Wichmann-Hill generator, so the loop is exactly "the original's odds" - no UI, no animation, 20000 rolls per configuration.

  python v23hit.py --inst 182 --game 1 [--n 20000] [--out out/v23/hit1.json]

Configurations poke: the defender's facing (+0x06) and state (+0x10), the base words +0x32 WIS / +0x34 MGR / +0x36 AGR of both units (the equipment words are
read from the ITEM table and subtracted, so the totals A and D are exactly the wanted numbers), the base percentage, and the function (weapon HitRoll or MagicHit).
Expected chance (docs/battle.md 6.5):  p = max(base, 1); defender state in {1 3 4 5 8 (FS2: + 9)}: p *= 3, else same facing: p *= 2, else facing != defender ^ 3:
p += p / 2;  chance = max(1, p * A / D) (integer division);  success = rand(100) < chance.   Needs a served instance with a battle loaded (serve.py)."""
import argparse
import json
import math
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from v3lib import Orig  # noqa: E402

# per game: HitRoll, MagicHit, ITEM table pointer word, state set that triples, the roll's label argument, `res` = a free word in the .bss tail (the
# result store must go to the writable .data section: the cave itself is a code page, a guest store there crashes the game)
G = {
    1: dict(hit=0x4074f4, magic=0x40780b, items=0x462de0, disabled=(1, 3, 4, 5, 8), lab=0x44d218, res=0x46dd40),
    2: dict(hit=0x407c47, magic=0x407f23, items=0x475408, disabled=(1, 3, 4, 5, 8, 9), lab=0x45e250, res=0x481cc0),
}


def stub(c, var, dflt, res):
    """machine code; data words (read only by the stub) at var + 0x10..0x28: n att def base lab fnptr; the result word `res` is in .data"""
    n, att, dfn, base, lab, fn = [var + 0x10 + 4 * i for i in range(6)]
    go = res + 4                                                           # one-shot flag (a busy host delivers END as typematic repeats: the stub clears it)
    code = bytes([0xA1]) + struct.pack('<I', go) + bytes([0x85, 0xC0, 0x75, 0x05])   # mov eax,[go]; test eax,eax; jnz +5
    code += bytes([0xE9]) + struct.pack('<i', dflt - (c + len(code) + 5))             # jmp default (nothing requested)
    code += bytes([0x60])                                                  # pushad
    code += bytes([0x8B, 0x35]) + struct.pack('<I', n)                    # mov esi,[n]
    code += bytes([0x31, 0xFF])                                           # xor edi,edi
    loop = len(code)
    for w in (lab, base, dfn, att):                                       # push dword [w]
        code += bytes([0xFF, 0x35]) + struct.pack('<I', w)
    code += bytes([0xFF, 0x15]) + struct.pack('<I', fn)                   # call dword [fn]
    code += bytes([0x83, 0xC4, 0x10, 0x85, 0xC0, 0x74, 0x01, 0x47, 0x4E])  # add esp,16; test eax,eax; jz +1; inc edi; dec esi
    rel = loop - (len(code) + 2)
    code += bytes([0x75, rel & 0xFF])                                     # jnz loop
    code += bytes([0x89, 0x3D]) + struct.pack('<I', res)                  # mov [res],edi
    code += bytes([0xC7, 0x05]) + struct.pack('<I', go) + bytes(4)        # mov dword [go],0
    code += bytes([0x61])                                                 # popad
    jmp_at = c + len(code)
    code += bytes([0xE9]) + struct.pack('<i', dflt - (jmp_at + 5))        # jmp default (return 0)
    return code, dict(n=n, att=att, dfn=dfn, base=base, lab=lab, fn=fn, res=res, go=go)


def expected(att_f, def_f, state, A, D, base, disabled):
    p = max(base, 1)
    if state in disabled:
        p *= 3
    elif att_f == def_f:
        p *= 2
    elif att_f != (def_f ^ 3):
        p += p // 2
    q = int(p * A / D) if D else 0          # C division truncates toward zero, like idiv
    return max(1, q)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, default=182)
    ap.add_argument('--game', type=int, default=1)
    ap.add_argument('--n', type=int, default=20000)
    ap.add_argument('--att', type=int, default=0, help='attacker slot (a party unit)')
    ap.add_argument('--tgt', type=int, default=10, help='defender slot (a dummy enemy)')
    ap.add_argument('--out')
    ap.add_argument('--debug', action='store_true')
    ap.add_argument('--from-cfg', type=int, default=0, help='skip the first N configurations')
    a = ap.parse_args()
    g = G[a.game]
    o = Orig(a.inst, a.game)
    hk = Orig.HOOK[a.game]
    code, w = stub(hk['cave'] + 0x180, hk['var'], hk['dflt'], g['res'])
    o.m.write(hk['cave'] + 0x180, code)
    o.m.write(hk['jt'], struct.pack('<I', hk['cave'] + 0x180))
    ub = o.a['units']
    tbl = o.m.u32(g['items'])

    def item(i, off):
        return struct.unpack('<h', o.m.read(tbl + i * 0x38 + off, 2))[0]

    def equip(slot, off):
        eq = struct.unpack('<4H', o.m.read(ub + 0x7c * slot + 0x14, 8))
        return sum(item(e, off) for e in eq)

    def base_word(slot, off):
        return struct.unpack('<h', o.m.read(ub + 0x7c * slot + off, 2))[0]

    def set_totals(slot, wis=None, mgr=None, agr=None):
        for off, tot, eo in ((0x32, wis, 0x1e), (0x34, mgr, 0x20), (0x36, agr, 0x22)):
            if tot is not None:
                o.uw(slot, off, tot - equip(slot, eo) - base_word(slot, off + 0x1e), '<h')   # the buff words are +0x50 / +0x52 / +0x54

    # clear the buff words of both units, set facings later
    for s in (a.att, a.tgt):
        o.m.write(ub + 0x7c * s + 0x4c, bytes(10))
    saved = {s: o.unit(s) for s in (a.att, a.tgt)}
    results = []

    def live(magic):
        """the facings, defender state and the totals A / D as they are in guest memory right now"""
        def tot(slot, off, eo):
            return base_word(slot, off) + base_word(slot, off + 0x1e) + equip(slot, eo)
        if magic:
            A = tot(a.att, 0x32, 0x1e) + tot(a.att, 0x36, 0x22)
            D = tot(a.tgt, 0x34, 0x20) + tot(a.tgt, 0x36, 0x22)
        else:
            A, D = tot(a.att, 0x36, 0x22), tot(a.tgt, 0x36, 0x22)
        return (struct.unpack('<H', o.m.read(ub + 0x7c * a.att + 6, 2))[0], struct.unpack('<H', o.m.read(ub + 0x7c * a.tgt + 6, 2))[0],
                struct.unpack('<H', o.m.read(ub + 0x7c * a.tgt + 0x10, 2))[0], A, D)

    def run(fn, att_f, def_f, state, A_tot, D_tot, base, magic):
        o.uw(a.att, 0x06, att_f, '<H')
        o.uw(a.tgt, 0x06, def_f, '<H')
        o.uw(a.tgt, 0x10, state, '<H')
        if magic:    # A = wis + agr (attacker), D = mgr + agr (defender): agr 20 / 10, wis / mgr carry the rest
            set_totals(a.att, wis=A_tot - 20, agr=20)
            set_totals(a.tgt, mgr=D_tot - 10, agr=10)
            A, D = A_tot, D_tot
        else:
            set_totals(a.att, agr=A_tot)
            set_totals(a.tgt, agr=D_tot)
            A, D = A_tot, D_tot
        m = o.m
        pre = live(magic)
        m.write(w['n'], struct.pack('<I', a.n))
        m.write(w['att'], struct.pack('<I', ub + 0x7c * a.att))
        m.write(w['dfn'], struct.pack('<I', ub + 0x7c * a.tgt))
        m.write(w['base'], struct.pack('<i', base))
        m.write(w['lab'], struct.pack('<I', g['lab']))
        m.write(w['fn'], struct.pack('<I', fn))
        m.write(w['res'], struct.pack('<I', 0xFFFFFFFF))
        m.write(w['go'], struct.pack('<I', 1))
        o.d.key('END')
        t = time.time()
        while time.time() - t < 20:
            r = m.u32(w['res'])
            if r != 0xFFFFFFFF and m.u32(w['go']) == 0:
                time.sleep(0.3)           # let any typematic repeat of the key arrive (it finds go == 0 and does nothing)
                return r, pre, live(magic)
            time.sleep(0.05)
        raise RuntimeError('stub did not finish')

    # unit ids / names for the log
    cfgs = []
    # weapon HitRoll: attacker faces +y (0); defender facing 3 = front, 0 = behind, 1 = side
    for name, df in (('front', 3), ('behind', 0), ('side', 1)):
        for base in (3, 20):
            for A, D in ((20, 20), (40, 20), (60, 20), (20, 60), (7, 20), (5, 3)):
                cfgs.append(('hit', name, 0, df, 0, A, D, base))
    for st in (1, 3, 4, 5, 8, 9, 2, 6, 7):
        for A, D in ((40, 20), (20, 20)):
            cfgs.append(('hit', 'state%d' % st, 0, 3, st, A, D, 3))
    for base in (0, 1, -4, 3, 50, 100):
        cfgs.append(('hit', 'base%d' % base, 0, 3, 0, 30, 20, base))
    cfgs.append(('hit', 'floor', 0, 3, 0, 1, 90, 3))
    cfgs.append(('hit', 'clamp', 0, 0, 5, 60, 20, 20))
    if g['magic']:
        for name, df in (('front', 3), ('behind', 0), ('side', 1)):
            for base in (30, 20):
                for A, D in ((50, 30), (90, 30), (30, 90)):
                    cfgs.append(('magic', name, 0, df, 0, A, D, base))
        cfgs.append(('magic', 'state5', 0, 3, 5, 50, 30, 30))
    t0 = time.time()
    bad = 0
    for kind, name, af, df, st, A, D, base in cfgs[a.from_cfg:]:
        fn = g['hit'] if kind == 'hit' else g['magic']
        for attempt in range(3):          # a busy host can lose / duplicate the key: a deviating run is repeated (every run is printed)
            try:
                got, pre, post = run(fn, af, df, st, A, D, base, kind == 'magic')
            except RuntimeError:
                print('   stub did not finish, retry')
                continue
            if pre != post or pre != (af, df, st, A, D):
                print('   live words differ: wanted %s, before the stub %s, after %s' % ((af, df, st, A, D), pre, post))
            # expectation from the words the stub really saw (the game itself turns a charmed dummy into silence, state 7 -> 6: both are plain)
            af, df, st, A, D = post
            chance = expected(af, df, st, A, D, base, g['disabled'])
            pe = min(100, chance) / 100.0
            sd = math.sqrt(a.n * pe * (1 - pe))
            if (sd == 0 and got == int(a.n * pe)) or (sd and abs((got - a.n * pe) / sd) < 4.5):
                break
            print('   deviating run (%d of %d), repeating' % (got, a.n))
        chance = expected(af, df, st, A, D, base, g['disabled'])
        pe = min(100, chance) / 100.0
        po = got / a.n
        sd = math.sqrt(a.n * pe * (1 - pe))
        z = 0.0 if sd == 0 else (got - a.n * pe) / sd
        ok = (got == int(a.n * pe) and sd == 0) if sd == 0 else abs(z) < 4.5
        bad += not ok
        results.append(dict(kind=kind, cfg=name, att_f=af, def_f=df, state=st, A=A, D=D, base=base, n=a.n, ok=got, chance=chance, observed=round(100 * po, 2), z=round(z, 2), pass_=bool(ok)))
        print('%-5s %-8s base %3d A %3d D %3d: chance %3d%%  observed %6.2f%%  z %+5.2f  %s' % (kind, name, base, A, D, min(100, chance), 100 * po, z, 'ok' if ok else 'MISMATCH'))
        sys.stdout.flush()
    print('%d configurations, %d mismatches, %.0f s' % (len(cfgs), bad, time.time() - t0))
    for s, b in saved.items():     # leave the units as found (the stats words, facing, state)
        o.m.write(ub + 0x7c * s, b)
    if a.out:
        json.dump(results, open(a.out, 'w'), indent=1)


if __name__ == '__main__':
    main()
