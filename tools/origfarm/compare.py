"""Compare the port with the reference DB (out/origdb/) - NO emulator, no original game running.

  python tools/origfarm/compare.py jobs.json [--exe build3/farland.exe] [--tol 0.05] [--port-log 1=path.log 2=path.log] [--only id,id] [--real]

For every step of the job that has a DB entry (run.py wrote it from the original): the step plan the original really used (actor, tile,
dummy placements, hp / state sets, RNG) is replayed in the port (`v13port.py`, `--turbo 0 --vclock` run with FARLAND_FXTRACE: real-time game logic on the virtual clock, docs/testing/vclock.md; `--real` = the old real-time run) and the
port's effect window (STAGE 2 -> STAGE 4) is printed next to the original's window (guest ms: min / median / max over the DB runs).
Verdict: `within` = port inside [min - tol, max + tol]; `LONG` / `SHORT` otherwise.  `--port-log` reuses an existing v13port log instead
of running the port (a log of the same steps).
"""
import argparse
import json
import os
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import farm                                          # noqa: E402
sys.path.insert(0, os.path.join(farm.REPO, 'tools', 'origtrace'))
import v19table                                      # noqa: E402
import portphases                                    # noqa: E402


def abspath(p):
    return p if os.path.isabs(p) else os.path.join(farm.REPO, p)


def junction(link, target):
    if not os.path.exists(link):
        subprocess.run(['cmd', '/c', 'mklink', '/J', link, target], capture_output=True)


def port_data_dir(game, part=0):
    """scratch data dir: junctions to every folder of the data tree except SAVE (the port writes its layout there), FS.EXE copied"""
    src = os.path.join(farm.BASE, 'extracted', 'TGL', 'FS2' if game == 2 else 'FS')
    d = os.path.join(farm.OUT, 'portdata%d_%d' % (game, part))
    os.makedirs(d, exist_ok=True)
    for n in os.listdir(src):
        p = os.path.join(src, n)
        if n.upper() == 'SAVE':
            continue
        if os.path.isdir(p):
            junction(os.path.join(d, n), p)
        elif not os.path.exists(os.path.join(d, n)):
            import shutil
            shutil.copyfile(p, os.path.join(d, n))
    return d


def run_port(game, steps_file, layout, plans, park, only, exe, tag, part=0, vclock=False):
    """v13port.py with PLAN lines rebuilt from the DB"""
    odir = os.path.join(farm.OUT, 'cmp')
    os.makedirs(odir, exist_ok=True)
    steps = json.load(open(steps_file))
    olog = os.path.join(odir, '%s_o.log' % tag)
    with open(olog, 'w') as f:
        for n, pl in sorted(plans.items()):
            st = steps[n - 1]
            f.write('PLAN %d %s\n' % (n, json.dumps(dict(actor=pl['actor'], id=st['id'], tx=pl['tx'], ty=pl['ty'], place=pl['place'], sets=pl['sets'],
                                                          rng=st['rng'], kind=st['kind']))))
    pk = os.path.join(odir, '%s_park.json' % tag)
    json.dump(park, open(pk, 'w'))
    out = os.path.join(odir, tag)
    env = dict(os.environ, FARLAND_FXTRACE='1')
    cmd = [sys.executable, os.path.join(farm.REPO, 'tools', 'origtrace', 'v13port.py'), '--steps', steps_file, '--olog', olog, '--park', pk,
           '--layout', layout, '--data', port_data_dir(game, part), '--exe', exe, '--out', out, '--only', ','.join(str(n) for n in sorted(plans)),
           '--game', str(game), '--trace', '--turbo', '0'] + (['--vclock'] if vclock else [])
    subprocess.run(cmd, env=env, check=True, capture_output=True, text=True, timeout=3600)
    return out + '.log'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('job')
    ap.add_argument('--exe', default='build3/farland.exe')
    ap.add_argument('--tol', type=float, default=0.05, help='seconds')
    ap.add_argument('--port-log', nargs='*', default=[], help='GAME=log')
    ap.add_argument('--only')
    ap.add_argument('--jobs', type=int, default=0, help='port processes at once (steps are split between them); 0 = vclock: one per step up to the CPU count, --real: 8')
    ap.add_argument('--real', action='store_true', help='real-time port run (the old way, ~75 s) instead of the virtual clock')
    ap.add_argument('--db', default=farm.DB)
    ap.add_argument('--phases', action='store_true', help='V34: also print the port event timeline per step (ms from BUFSET: Q = STAGE 2 / POSE / S3 / CLOCK / first wave / wave idle / S4)')
    a = ap.parse_args()
    job = json.load(open(a.job))
    only = set(a.only.split(',')) if a.only else None
    logs = {int(x.split('=')[0]): x.split('=', 1)[1] for x in a.port_log}
    rows = []
    vclock = not a.real
    jobs = a.jobs or ((os.cpu_count() or 4) if vclock else 8)
    t_start = time.time()
    games = []
    tasks = []                                       # (game, k, steps_f, layout, {n: plan}, park, [n])
    for game in sorted({sn['game'] for sn in job['snapshots'].values()}):
        sns = {k: v for k, v in job['snapshots'].items() if v['game'] == game}
        steps_f = abspath(next(iter(sns.values()))['steps'])
        layout = abspath(next(iter(sns.values()))['layout'])
        steps = json.load(open(steps_f))
        idx = {s['name']: i for i, s in enumerate(steps, 1)}
        db, plans = {}, {}
        for st in job['steps']:
            if st['snapshot'] not in sns or (only and st['id'] not in only):
                continue
            p = os.path.join(a.db, st['id'] + '.json')
            if not os.path.exists(p):
                continue
            e = json.load(open(p))
            runs = [r for r in e['runs'] if r.get('window_ms') is not None and r.get('plan')]
            if not runs:
                continue
            n = idx[st['step']]
            db[n] = (st['id'], e)
            plans[n] = runs[0]['plan']
            plans[n] = dict(plans[n], tx=plans[n]['tx'], ty=plans[n]['ty'])
        if not db:
            continue
        games.append((game, db))
        if game not in logs:
            snap = json.load(open(os.path.join(farm.SNAPS, next(iter(sns)), 'snap.json')))
            nsteps = sorted(plans)
            for k, ch in enumerate([nsteps[i::jobs] for i in range(min(jobs, len(nsteps)))]):
                tasks.append((game, k, steps_f, layout, {n: plans[n] for n in ch}, snap['park'], ch))
    import concurrent.futures as cf
    pws = {g: {} for g, _ in games}
    phs = {g: {} for g, _ in games}
    if tasks:
        with cf.ThreadPoolExecutor(max_workers=len(tasks)) as ex:
            futs = [(t, ex.submit(run_port, t[0], t[2], t[3], t[4], t[5], set(t[6]), abspath(a.exe), 'g%d_%d' % (t[0], t[1]), t[1], vclock)) for t in tasks]
            for t, f in futs:
                lg = f.result()
                pws[t[0]].update(v19table.port_windows(lg, sorted(t[6])))
                phs[t[0]].update(portphases.parse(lg))
    for game, db in games:
        pw = v19table.port_windows(logs[game], sorted(db)) if game in logs else pws[game]
        for n, (sid, e) in sorted(db.items()):
            w = [r['window_ms'] / 1000.0 for r in e['runs'] if r.get('window_ms') is not None]
            p = pw.get(n)
            lo, hi, med = min(w), max(w), sorted(w)[len(w) // 2]
            if p is None:
                v = 'port: no window'
            elif lo - a.tol <= p <= hi + a.tol:
                v = 'within'
            else:
                v = 'LONG' if p > hi else 'SHORT'
            rows.append(dict(id=sid, game=game, n_runs=len(w), orig_min=lo, orig_med=med, orig_max=hi, port=p, delta_med=None if p is None else round(p - med, 3), verdict=v,
                             ph=portphases.rel(phs[game][n]) if n in phs.get(game, {}) else None))
    print('%-12s %2s %5s %7s %7s %7s %7s %7s  %s' % ('step', 'g', 'runs', 'min', 'median', 'max', 'port', 'd(med)', 'verdict'))
    for r in rows:
        print('%-12s %2d %5d %7.3f %7.3f %7.3f %7s %7s  %s' % (r['id'], r['game'], r['n_runs'], r['orig_min'], r['orig_med'], r['orig_max'],
                                                              '%7.3f' % r['port'] if r['port'] is not None else '-', '%+7.3f' % r['delta_med'] if r['delta_med'] is not None else '-', r['verdict']))
    if a.phases:
        print('port timeline, ms from BUFSET (STAGE 2 + load pause + 50 ms):')
        for r in rows:
            print('%-12s %s' % (r['id'], r['ph']))
    outp = os.path.join(farm.OUT, 'results', 'compare-%s.json' % time.strftime('%Y%m%d-%H%M%S'))
    os.makedirs(os.path.dirname(outp), exist_ok=True)
    json.dump(rows, open(outp, 'w'), indent=1)
    print('->', outp)
    print('wall %.1f s (%s, %d port processes)' % (time.time() - t_start, 'vclock' if vclock else 'real time', len(tasks)))


if __name__ == '__main__':
    main()
