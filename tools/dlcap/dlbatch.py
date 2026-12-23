#!/usr/bin/env python3
"""Record the display lists of MANY FS1 battle steps (tools/origfarm/mkt1.py targeted-spell layout) in the original, then replay them in the port.

dlbattle.py records one step per DOSBox start (about 14 s per step: start + restore 5 s, prepare 2.8 s, cast, 1.5 s tail).  Here every worker keeps
ONE DOSBox (the dlbattle snapshot with the patched exe) and loads a level-2 state per step in place (the state saved right after CastRun.prepare,
built once and cached next to the snapshot, as tools/origfarm/run.py --l2), so a step costs about 0.5 s load + the cast itself.

  python tools/dlcap/dlbatch.py --steps 4,8,18 --out out/dl/batch --workers 4          # original
  python tools/dlcap/dlbatch.py --steps 4,8,18 --out out/dl/batch --port --workers 8   # port (one process per step, in parallel)
Outputs out/dl/batch/b<N>.dl, b<N>_plan.json, b<N>_port.dl (compare with tools/dlcap/unitcmp.py)."""
import argparse
import concurrent.futures as cf
import json
import os
import pickle
import shutil
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
for p in (HERE, os.path.join(ROOT, 'tools', 'origfarm'), os.path.join(ROOT, 'tools', 'origtrace'), os.path.join(ROOT, 'tools')):
    sys.path.insert(0, p)


def worker(args):
    wid, steps, out, tail_ms, sfile, game, lay, close_exp = args
    smart = tail_ms < 0
    import dlbattle
    import dlread
    import dlconv
    import dlsnap
    import farm
    import castrun
    import v15drive as D
    import run as farmrun
    dlbattle.set_layout(game, lay)
    dlbattle.use_patched_exe(game)
    name = dlsnap.snap_name(game, dlbattle.GAME[game]['inj'], dlbattle.purpose(game))
    snapdir = os.path.join(farm.SNAPS, name)
    meta = json.load(open(os.path.join(snapdir, 'snap.json')))
    res = []
    t0 = time.time()
    I = farm.Inst.from_snapshot(960 + wid, name, keep=False)
    try:
        assert I.attach(cache=meta['pt'], writable=True, modew=D.G[game]['modew']), 'attach failed'
        cr = castrun.CastRun(I, os.path.join(dlbattle.LAY, sfile), dlbattle.lay_save(game), park=meta['park'])
        cr.clk = meta.get('clock')
        restore = time.time() - t0
        for n in steps:
            t1 = time.time()
            sname = cr.steps[n - 1]['name']
            task = dict(snapshot=name, step=sname)
            sav, js = farmrun.l2_paths(name, sname)
            built = False
            if not os.path.exists(js):
                farmrun.l2_build(I, cr, task, snapdir)
                built = True
            t_build = time.time() - t1
            shutil.copyfile(sav, os.path.join(I.savedir, '1.sav'))
            if not I.load_state():
                res.append(dict(step=n, ok=False, error='l2 load failed'))
                continue
            time.sleep(0.2)
            p = dlread.DLPoller(I.mem, game=game, head=dlbattle.ring_head(game))
            p.start()
            mark = len(p.recs)
            t2 = time.time()
            r = cr.run(n, tail_ms=0 if smart else tail_ms, pl=farmrun.l2_plan(js))
            if smart:
                # smart tail: the number display is mode word 1 (FS1 0x45de6c set by 0x418c7e, FS2 0x47020c); stop once it has been 1 and changed (the EXP box), 8 s at most
                t_end, seen = time.time() + 8.0, False
                while time.time() < t_end:
                    v = I.mem.u16(D.G[game]['modew'])
                    if v == 1:
                        seen = True
                    elif seen:
                        time.sleep(0.15)
                        break
                    time.sleep(0.02)
            recs = p.stop()
            t_run = time.time() - t2
            # V37: the original applies LevelUp (stats, HP / MP refill) only when the EXP box is closed by a key; the port closes it by itself.
            # Wait for the EXP count to settle; if a unit's EXP has passed its level (a level-up is pending), press ENTER before reading the outcome.
            import struct

            def exps():
                return [struct.unpack_from('<hH', cr.o.unit(sl), 0x2c)[0] for sl in range(50)]
            t_s, last, stable = time.time(), exps(), 0
            while time.time() - t_s < 3.0 and stable < 4:
                time.sleep(0.1)
                cur = exps()
                stable = stable + 1 if cur == last else 0
                last = cur
            pending = False
            for sl in range(50):
                rec = cr.o.unit(sl)
                lv, ex = struct.unpack_from('<H', rec, 4)[0], struct.unpack_from('<h', rec, 0x2c)[0]
                if struct.unpack_from('<H', rec, 0)[0] and 0 < lv < 99 and ex >= lv * 100:
                    pending = True
            if pending or close_exp:
                cr.o.keys('ENTER')
                time.sleep(1.5)
            base = os.path.join(out, 'b%d' % n)
            pickle.dump(recs[mark:], open(base + '.pkl', 'wb'))
            txt, _ = dlconv.convert(recs[mark:], game)
            open(base + '.dl', 'w', encoding='utf-8').write(txt)
            plan = dict(r.get('plan') or {})
            plan['rng'] = cr.steps[n - 1]['rng']
            plan['id'] = cr.steps[n - 1]['id']
            # unit outcome after the cast (docs/engine/battle.md 3: +0x10 state, +0x26 HP, +0x2a MP, +0x2c EXP): compared with the port's SEQ lines by outcmp.py
            import struct
            plan['after'] = {}
            for sl in range(50):
                rec = cr.o.unit(sl)
                if struct.unpack_from('<H', rec, 0)[0]:
                    plan['after'][sl] = dict(st=struct.unpack_from('<H', rec, 0x10)[0], hp=struct.unpack_from('<h', rec, 0x26)[0],
                                             mp=struct.unpack_from('<h', rec, 0x2a)[0], exp=struct.unpack_from('<h', rec, 0x2c)[0])
            plan['rng_after'] = list(cr.o.rng_get())
            json.dump(plan, open(base + '_plan.json', 'w'))
            res.append(dict(step=n, ok=bool(r.get('ok')), refused=r.get('refused'), clicks=r.get('clicks'), window_ms=r.get('window_ms'), recs=len(recs) - mark, lost=p.lost,
                            l2_build_s=round(t_build, 1) if built else 0, run_s=round(t_run, 1), wall_s=round(time.time() - t1, 1)))
    finally:
        I.stop()
    return dict(worker=wid, restore_s=round(restore, 1), steps=res)


def port_one(args):
    n, out, mode, game, lay = args
    import dlbattle
    dlbattle.set_layout(game, lay)
    t = time.time()
    dlbattle.port_replay(n, os.path.join(out, 'b%d' % n), data_dir=os.path.join(ROOT, 'out', 'dl', 'bat_data%s_%d' % ('' if game == 1 else '2', n)), mode=mode, game=game)
    return n, round(time.time() - t, 1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--steps', required=True, help='comma list of t1 step numbers (1 based), or "all"')
    ap.add_argument('--out', required=True)
    ap.add_argument('--workers', type=int, default=4)
    ap.add_argument('--port', action='store_true')
    ap.add_argument('--layout', default=None, help='layout prefix in out/origfarm/lay (default t<game>; t2b = t2 with bows, tools/origfarm/mkw1.py --game 2)')
    ap.add_argument('--game', type=int, default=1, help='1: t1 layout, 2: t2 layout (FS2, V13 targeted spells; w2_steps.json weapons)')
    ap.add_argument('--steps-file', default=None, help='step list in out/origfarm/lay: t<game>_steps.json spells (default), w<game>_steps.json weapons (V37, tools/origfarm/mkw1.py)')
    ap.add_argument('--tail-ms', type=int, default=-1, help='original: fixed tail after the release; -1 = until the numbers end (EXP box)')
    ap.add_argument('--close-exp', action='store_true', help='original: always press ENTER on the EXP box before reading the outcome (default: only when a level-up is pending; LevelUp applies on close)')
    ap.add_argument('--turbo', action='store_true', help='port: --turbo instead of --vclock (turbo shortens the effect logic and skips the per-entry reactions)')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    a.steps_file = a.steps_file or 't%d_steps.json' % a.game
    shutil.copyfile(os.path.join(ROOT, 'out', 'origfarm', 'lay', a.steps_file), os.path.join(a.out, '_steps.json'))   # step names for numcmp / outcmp / unitsweep
    if a.steps == 'all':
        steps = list(range(1, len(json.load(open(os.path.join(ROOT, 'out', 'origfarm', 'lay', a.steps_file)))) + 1))
    else:
        steps = [int(s) for s in a.steps.split(',')]
    t0 = time.time()
    if a.port:
        with cf.ProcessPoolExecutor(a.workers) as ex:
            for n, s in ex.map(port_one, [(n, a.out, '--turbo' if a.turbo else '--vclock', a.game, a.layout) for n in steps]):
                print('port step %d %.1f s' % (n, s), flush=True)
    else:
        import dlbattle
        dlbattle.set_layout(a.game, a.layout)
        dlbattle.ensure_snapshot(a.game)
        w = max(1, min(a.workers, len(steps)))
        chunks = [steps[i::w] for i in range(w)]
        with cf.ProcessPoolExecutor(w) as ex:
            for r in ex.map(worker, [(i, c, a.out, a.tail_ms, a.steps_file, a.game, a.layout, a.close_exp) for i, c in enumerate(chunks)]):
                print(json.dumps(r), flush=True)
    print('wall %.1f s for %d steps (%.2f s per step)' % (time.time() - t0, len(steps), (time.time() - t0) / len(steps)), flush=True)


if __name__ == '__main__':
    main()
