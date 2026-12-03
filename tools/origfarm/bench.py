"""Benchmarks for the pipeline levers.

  python tools/origfarm/bench.py restore --snapshot fs1-battle -n 10        # reliability + time of consecutive snapshot restores
  python tools/origfarm/bench.py scale jobs.json --only a,b,c --repeat 4 --workers 1,2,4,8,12,16
                                                                            # wall time and per-step spread against the number of instances
  python tools/origfarm/bench.py boot --game 1 -n 4                         # the OLD way: cold boots, how long, how many hit "Windows protection error"

Everything is written to out/origfarm/results/bench-*.json as well.
"""
import argparse
import hashlib
import json
import os
import shutil
import statistics
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import farm  # noqa: E402


def save(name, data):
    d = os.path.join(farm.OUT, 'results')
    os.makedirs(d, exist_ok=True)
    p = os.path.join(d, 'bench-%s-%s.json' % (name, time.strftime('%Y%m%d-%H%M%S')))
    json.dump(data, open(p, 'w'), indent=1)
    print('->', p)


def cmd_restore(a):
    sys.path.insert(0, os.path.join(farm.REPO, 'tools', 'origtrace'))
    import v15drive
    snap = json.load(open(os.path.join(farm.SNAPS, a.snapshot, 'snap.json')))
    game = snap['game']
    modew, units = v15drive.G[game]['modew'], 0x463840 if game == 1 else 0x477360
    ref, rows, bad = None, [], 0
    for k in range(a.n):
        t0 = time.time()
        rec = dict(k=k)
        I = None
        try:
            I = farm.Inst.from_snapshot(farm.TAGBASE + 20, a.snapshot)
            rec['restore_s'] = round(time.time() - t0, 2)
            ok = I.attach(writable=False, cache=snap.get('pt'), modew=modew)
            m = I.mem
            h = hashlib.md5(m.read(units, 0x7c * 50)).hexdigest()
            rec.update(attached=ok, mode=m.u16(modew), units_md5=h[:8])
            if ref is None:
                ref = h
            rec['same_units'] = (h == ref)
            time.sleep(1.0)
            h2 = hashlib.md5(m.read(units, 0x7c * 50)).hexdigest()
            rec['stable_1s'] = (h2 == h)
            rec['alive'] = I.desk.alive()
            rec['ok'] = bool(ok and rec['same_units'] and rec['alive'] and rec['mode'] in range(1, 10))
        except Exception as e:
            rec.update(ok=False, error=repr(e))
        finally:
            if I:
                I.stop()
        bad += 0 if rec.get('ok') else 1
        rows.append(rec)
        print(rec, flush=True)
    rs = [r['restore_s'] for r in rows if 'restore_s' in r]
    print('%d restores, %d failed, restore %.2f s mean (min %.2f max %.2f)' % (a.n, bad, statistics.mean(rs), min(rs), max(rs)))
    save('restore', dict(snapshot=a.snapshot, n=a.n, failed=bad, rows=rows))


def cmd_scale(a):
    out = []
    for w in [int(x) for x in a.workers.split(',')]:
        p = os.path.join(farm.OUT, 'results', 'scale_w%d.json' % w)
        t0 = time.time()
        subprocess.run([sys.executable, os.path.join(HERE, 'run.py'), a.job, '--only', a.only, '--repeat', str(a.repeat), '--workers', str(w),
                        '--no-db', '--out', p], check=False, capture_output=True, text=True)
        wall = time.time() - t0
        if not os.path.exists(p):
            print('workers', w, 'failed')
            continue
        res = json.load(open(p))
        by = {}
        for r in res['results']:
            if r.get('ok') and r.get('window_ms') is not None:
                by.setdefault(r['id'], []).append(r['window_ms'])
        fails = sum(1 for r in res['results'] if not r.get('ok'))
        spread = {k: dict(n=len(v), mean=round(statistics.mean(v), 1), sd=round(statistics.pstdev(v), 1), min=min(v), max=max(v)) for k, v in by.items()}
        rec = dict(workers=w, tasks=res['tasks'], wall_s=round(wall, 1), per_task_s=round(wall / res['tasks'], 2), failed=fails, contended=res['contended'], spread=spread)
        out.append(rec)
        print('workers %2d: %d tasks in %.0f s (%.2f s/task), failed %d, contended %s' % (w, res['tasks'], wall, wall / res['tasks'], fails, res['contended']))
        for k, v in sorted(spread.items()):
            print('     %-10s n=%d mean %.1f sd %.1f range %d..%d' % (k, v['n'], v['mean'], v['sd'], v['min'], v['max']))
        sys.stdout.flush()
    save('scale', out)


def cmd_boot(a):
    """cold boots (old way): boot + launch + load slot 30 of the layout, success = the battle is reached"""
    sys.path.insert(0, os.path.join(farm.REPO, 'tools', 'origtrace'))
    import mksnap
    rows = []
    for k in range(a.n):
        t0 = time.time()
        I = farm.Inst(farm.TAGBASE + 21, a.game, keep=False, inject_save=a.layout)
        I.prepare()
        I.boot(45)
        I.launch_game()
        I.load_slot(30)
        I.write_info()
        time.sleep(3)
        o = mksnap.drive_to_idle(I, a.game, os.path.join(I.dir, 'idle.jsonl'))
        rec = dict(k=k, ok=bool(o), seconds=round(time.time() - t0, 1))
        if o:
            o.close()
        I.stop()
        rows.append(rec)
        print(rec, flush=True)
    print('%d boots, %d reached the battle, mean %.0f s' % (a.n, sum(r['ok'] for r in rows), statistics.mean(r['seconds'] for r in rows)))
    save('boot', rows)


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest='cmd', required=True)
    p = sub.add_parser('restore')
    p.add_argument('--snapshot', required=True)
    p.add_argument('-n', type=int, default=10)
    p = sub.add_parser('scale')
    p.add_argument('job')
    p.add_argument('--only', required=True)
    p.add_argument('--repeat', type=int, default=4)
    p.add_argument('--workers', default='1,2,4,8')
    p = sub.add_parser('boot')
    p.add_argument('--game', type=int, default=1)
    p.add_argument('--layout', required=True)
    p.add_argument('-n', type=int, default=4)
    a = ap.parse_args()
    foreign = farm.foreign_dosbox()
    if foreign:
        print('WARNING: foreign DOSBox running (pids %s): timing numbers are contended' % [p for p, _ in foreign])
    {'restore': cmd_restore, 'scale': cmd_scale, 'boot': cmd_boot}[a.cmd](a)


if __name__ == '__main__':
    main()
