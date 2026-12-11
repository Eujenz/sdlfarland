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
    wid, steps, out, tail_ms, sfile = args
    smart = tail_ms < 0
    import dlbattle
    import dlread
    import dlconv
    import dlsnap
    import farm
    import castrun
    import v15drive as D
    import run as farmrun
    dlbattle.use_patched_exe()
    name = dlsnap.snap_name(1, os.path.join(ROOT, 'out', 'dl', 'bat_inj'), 'battle')
    snapdir = os.path.join(farm.SNAPS, name)
    meta = json.load(open(os.path.join(snapdir, 'snap.json')))
    res = []
    t0 = time.time()
    I = farm.Inst.from_snapshot(960 + wid, name, keep=False)
    try:
        assert I.attach(cache=meta['pt'], writable=True, modew=D.G[1]['modew']), 'attach failed'
        cr = castrun.CastRun(I, os.path.join(dlbattle.LAY, sfile), os.path.join(dlbattle.LAY, 't1_SAVE30.DAT'), park=meta['park'])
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
            p = dlread.DLPoller(I.mem, game=1, head=0x472000)
            p.start()
            mark = len(p.recs)
            t2 = time.time()
            r = cr.run(n, tail_ms=0 if smart else tail_ms, pl=farmrun.l2_plan(js))
            if smart:
                # smart tail: the number display is mode word 1 (0x45de6c, set by 0x418c7e); stop once it has been 1 and changed (the EXP box), 8 s at most
                t_end, seen = time.time() + 8.0, False
                while time.time() < t_end:
                    v = I.mem.u16(0x45de6c)
                    if v == 1:
                        seen = True
                    elif seen:
                        time.sleep(0.15)
                        break
                    time.sleep(0.02)
            recs = p.stop()
            t_run = time.time() - t2
            base = os.path.join(out, 'b%d' % n)
            pickle.dump(recs[mark:], open(base + '.pkl', 'wb'))
            txt, _ = dlconv.convert(recs[mark:], 1)
            open(base + '.dl', 'w', encoding='utf-8').write(txt)
            plan = dict(r.get('plan') or {})
            plan['rng'] = cr.steps[n - 1]['rng']
            plan['id'] = cr.steps[n - 1]['id']
            # unit outcome after the cast (docs/battle.md 3: +0x10 state, +0x26 HP, +0x2a MP, +0x2c EXP): compared with the port's SEQ lines by outcmp.py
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
    n, out, mode = args
    import dlbattle
    t = time.time()
    dlbattle.port_replay(n, os.path.join(out, 'b%d' % n), data_dir=os.path.join(ROOT, 'out', 'dl', 'bat_data_%d' % n), mode=mode)
    return n, round(time.time() - t, 1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--steps', required=True, help='comma list of t1 step numbers (1 based), or "all"')
    ap.add_argument('--out', required=True)
    ap.add_argument('--workers', type=int, default=4)
    ap.add_argument('--port', action='store_true')
    ap.add_argument('--steps-file', default='t1_steps.json', help='step list in out/origfarm/lay (same t1 layout): t1_steps.json spells, w1_steps.json weapons (V37)')
    ap.add_argument('--tail-ms', type=int, default=-1, help='original: fixed tail after the release; -1 = until the numbers end (EXP box)')
    ap.add_argument('--turbo', action='store_true', help='port: --turbo instead of --vclock (turbo shortens the effect logic and skips the per-entry reactions)')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    if a.steps == 'all':
        steps = list(range(1, len(json.load(open(os.path.join(ROOT, 'out', 'origfarm', 'lay', a.steps_file)))) + 1))
    else:
        steps = [int(s) for s in a.steps.split(',')]
    t0 = time.time()
    if a.port:
        with cf.ProcessPoolExecutor(a.workers) as ex:
            for n, s in ex.map(port_one, [(n, a.out, '--turbo' if a.turbo else '--vclock') for n in steps]):
                print('port step %d %.1f s' % (n, s), flush=True)
    else:
        w = max(1, min(a.workers, len(steps)))
        chunks = [steps[i::w] for i in range(w)]
        with cf.ProcessPoolExecutor(w) as ex:
            for r in ex.map(worker, [(i, c, a.out, a.tail_ms, a.steps_file) for i, c in enumerate(chunks)]):
                print(json.dumps(r), flush=True)
    print('wall %.1f s for %d steps (%.2f s per step)' % (time.time() - t0, len(steps), (time.time() - t0) / len(steps)), flush=True)


if __name__ == '__main__':
    main()
