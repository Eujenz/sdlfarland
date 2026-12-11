#!/usr/bin/env python3
"""Record the display list of ONE injected spell cast of the original (FS1 battle: caster, spell wave, effect sprites, damage numbers) and replay the same plan in the port.

  python tools/dlcap/dlbattle.py --step 4 --out out/dl/b4          # original: snapshot (built once), cast, ring -> out/dl/b4.dl, out/dl/b4_plan.json
  python tools/dlcap/dlbattle.py --step 4 --out out/dl/b4 --port   # port: the same plan through FARLAND_TEST_SEQ (RNG words, unit positions, sets) -> out/dl/b4_port.dl

Steps are those of tools/origfarm/mkt1.py (FS1 targeted spells: out/origfarm/lay/t1_steps.json, layout t1_SAVE30.DAT).  The cast is driven the way tools/origfarm/castrun.py
does (injected WM_COMMAND, units / dummies placed by guest memory writes, the RNG words written before the cast), so the damage numbers of both sides come from the
same random numbers.  The booted guest comes from a snapshot with the patched FS.EXE (dlsnap.py) and the layout save in its disk image."""
import argparse
import json
import os
import pickle
import shutil
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, 'tools', 'origfarm'))
sys.path.insert(0, os.path.join(ROOT, 'tools', 'origtrace'))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import dlpatch   # noqa: E402
import dlread    # noqa: E402
import dlconv    # noqa: E402
import dlsnap    # noqa: E402
import farm      # noqa: E402
import inst as instmod   # noqa: E402

LAY = os.path.join(ROOT, 'out', 'origfarm', 'lay')
PATCHED = os.path.join(ROOT, 'out', 'dl', 'bat_inj', 'FS.EXE')


def use_patched_exe():
    """every locate() of the tools below compares guest pages with this file: the patched copy (hooked pages differ from the original)"""
    instmod.EXE[1] = PATCHED
    farm.GAME_EXE[1] = PATCHED


def inject_dir():
    d = os.path.join(ROOT, 'out', 'dl', 'bat_inj')
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    shutil.copyfile(os.path.join(LAY, 't1_SAVE30.DAT'), os.path.join(d, 'SAVE30.DAT'))
    dlpatch.build(instmod.EXE[1] if instmod.EXE[1] != PATCHED else os.path.join(farm.BASE, 'gamedata', 'FS', 'FS.EXE'), PATCHED, 1)
    return d


def build_snapshot(name, inj, tag=950):
    import mksnap
    import guest
    import v15drive as D
    from v13drive import park_tiles
    use_patched_exe()
    sd = json.load(open(os.path.join(LAY, 't1_steps.json')))
    for attempt in range(4):
        I = dlsnap.InjInst(tag, 1, inj, keep=True)
        I.prepare()
        I.boot(62)
        I.launch_game()
        I.load_slot(30)
        I.write_info()
        time.sleep(3)
        o = mksnap.drive_to_idle(I, 1, os.path.join(I.dir, 'idle.jsonl'))
        if not o:
            I.stop()
            continue
        miss = [k for k in sd[0]['base'] if not struct.unpack_from('<H', o.unit(int(k)), 0)[0]]
        if miss:
            o.close()
            I.stop()
            continue
        o.hook_install()
        grid = D.Grid(o, 1)
        base = {int(k): tuple(v) for k, v in sd[0]['base'].items()}
        park = park_tiles(o, grid, base, len(sd[0]['pool']))
        o.close()
        I.attach(modew=D.G[1]['modew'])
        meta = dict(park=park, pt=I.pt_cache(), clock=guest.find_clock(I.mem))
        time.sleep(1.0)
        d = I.snapshot(name)
        m = json.load(open(os.path.join(d, 'snap.json')))
        m.update(meta)
        json.dump(m, open(os.path.join(d, 'snap.json'), 'w'))
        I.stop()
        return
    raise SystemExit('no working boot for the battle snapshot')


# FS1 0x409d6d: the sound buffer status (IDirectSoundBuffer::GetStatus); answering 0 ("not playing") opens every wave gate at once, so the
# effects run on the guest clock only and fast forward shortens them (the display list compares states, not timing)
NOGATE = {1: (0x409d6d, bytes([0x33, 0xC0, 0xC3]))}


def record(step, out, nogate=False, fast=False):
    import castrun
    import v15drive as D
    use_patched_exe()
    inj = os.path.join(ROOT, 'out', 'dl', 'bat_inj')
    if not os.path.exists(PATCHED):
        inj = inject_dir()
    name = dlsnap.snap_name(1, inj, 'battle')
    if not dlsnap.exists(name):
        t0 = time.time()
        build_snapshot(name, inj)
        dlsnap.prune(name)
        print('battle snapshot built in %.0f s' % (time.time() - t0), flush=True)
    t0 = time.time()
    I = farm.Inst.from_snapshot(952, name, keep=False)
    meta = json.load(open(os.path.join(farm.SNAPS, name, 'snap.json')))
    try:
        assert I.attach(cache=meta['pt'], writable=True, modew=D.G[1]['modew']), 'attach failed'
        print('restored %s and attached in %.1f s' % (name, time.time() - t0), flush=True)
        if nogate:
            va, code = NOGATE[1]
            assert I.mem.write(va, code), 'nogate patch failed'
        if fast:
            I.fast(True)
        t_run = time.time()
        head = 0x472000
        p = dlread.DLPoller(I.mem, game=1, head=head)
        p.start()
        cr = castrun.CastRun(I, os.path.join(LAY, 't1_steps.json'), os.path.join(LAY, 't1_SAVE30.DAT'), park=meta['park'])
        mark = len(p.recs)
        t_p = time.time()
        pl = cr.prepare(step)
        t_p = time.time() - t_p
        t_f = time.time()
        res = cr.run(step, tail_ms=1500, pl=pl)
        print('prepare %.1f s, fire..release+tail %.1f s' % (t_p, time.time() - t_f), flush=True)
        time.sleep(0.5)
        recs = p.stop()
        print('cast step %d: ok %s refused %s window %s ms; %d records, lost %d; run %.1f s host' % (step, res.get('ok'), res.get('refused'), res.get('window_ms'), len(recs) - mark, p.lost, time.time() - t_run))
        pickle.dump(recs[mark:], open(out + '.pkl', 'wb'))
        txt, _ = dlconv.convert(recs[mark:], 1)
        open(out + '.dl', 'w', encoding='utf-8').write(txt)
        plan = dict(res.get('plan') or {})
        plan['rng'] = cr.steps[step - 1]['rng']
        plan['id'] = cr.steps[step - 1]['id']
        json.dump(plan, open(out + '_plan.json', 'w'))
        print('plan', plan)
    finally:
        I.stop()


def port_replay(step, out, data_dir=None, mode='--turbo'):
    """the same plan in the port: layout as SAVE30 in a scratch data dir, FARLAND_TEST_SEQ with the RNG words / positions / sets of the original's plan"""
    plan = json.load(open(out + '_plan.json'))
    steps = json.load(open(os.path.join(LAY, 't1_steps.json')))
    st0 = steps[0]
    pool, base = st0['pool'], {int(k): tuple(v) for k, v in st0['base'].items()}
    data = data_dir or os.path.join(ROOT, 'out', 'dl', 'bat_data')
    shutil.rmtree(data, ignore_errors=True)
    os.makedirs(os.path.join(data, 'SAVE'))
    gd = os.path.join(farm.BASE, 'gamedata', 'FS')
    for sub in os.listdir(gd):
        if sub.upper() == 'SAVE':
            continue
        src = os.path.join(gd, sub)
        if os.path.isdir(src):
            subprocess.run(['cmd', '/c', 'mklink', '/J', os.path.join(data, sub), src], check=True, stdout=subprocess.DEVNULL)
        else:
            shutil.copyfile(src, os.path.join(data, sub))
    lay = bytearray(open(os.path.join(LAY, 't1_SAVE30.DAT'), 'rb').read())
    hdr = struct.unpack_from('<I', lay, 0)[0]
    park = json.load(open(os.path.join(farm.SNAPS, dlsnap.snap_name(1, os.path.join(ROOT, 'out', 'dl', 'bat_inj'), 'battle'), 'snap.json')))['park']
    for sl, (x, y) in zip(pool, park):
        struct.pack_into('<ii', lay, hdr + 0x7c * sl + 8, x, y)
        struct.pack_into('<h', lay, hdr + 0x7c * sl + 0x34, st0['pool_mgr'])
    open(os.path.join(data, 'SAVE', 'SAVE30.DAT'), 'wb').write(lay)
    pos = {sl: tuple(base[sl]) for sl in base}
    for sl, xy in zip(pool, park):
        pos[sl] = tuple(xy)
    for sl, xy in plan['place'].items():
        pos[int(sl)] = tuple(xy)
    sets = []
    for sl, (x, y) in sorted(pos.items()):
        sets += ['%d:x=%d' % (sl, x), '%d:y=%d' % (sl, y)]
    sets += plan['sets']
    r = plan['rng']
    line = '%d %d %d %d %d %d %d %s' % (r[0], r[1], r[2], plan['actor'], plan['id'], plan['tx'], plan['ty'], ' '.join(sets))
    seq = out + '_seq.txt'
    open(seq, 'w').write(line + '\n')
    env = dict(os.environ, SDL_VIDEODRIVER='offscreen', SDL_AUDIODRIVER='dummy', FARLAND_TEST_SEQ=seq,
               FARLAND_SAVE_DIR=os.path.join(data, 'SAVE'), FARLAND_DL=out + '_port.dl')
    env['PATH'] = 'C:/msys64/ucrt64/bin;' + env['PATH']
    if mode == '--vclock':
        env['FARLAND_VCLOCK_DRAW'] = '1'  # vclock implies --nodraw; the display list needs the draws
    exe = os.path.join(ROOT, 'build3', 'farland.exe')
    r = subprocess.run([exe, data, '--load', '30', mode, '--max-ms', '25000'], env=env, capture_output=True, text=True, timeout=300)
    open(out + '_port_seq.log', 'w').write(chr(10).join(l for l in (r.stderr + r.stdout).splitlines() if l.startswith('SEQ')))
    print((r.stderr + r.stdout).count('SEQ'), 'SEQ lines; port log', out + '_port.dl')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--step', type=int, required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--port', action='store_true')
    ap.add_argument('--nogate', action='store_true', help='original: wave status always "stopped" (no sound gate)')
    ap.add_argument('--fast', action='store_true', help='original: DOSBox fast forward during the cast')
    a = ap.parse_args()
    if a.port:
        port_replay(a.step, a.out)
    else:
        record(a.step, a.out, a.nogate, a.fast)


if __name__ == '__main__':
    main()
