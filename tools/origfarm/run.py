"""origfarm runner: declarative jobs on snapshots, run in parallel, results into the reference DB.

  python tools/origfarm/run.py jobs.json [--workers N] [--only id,id] [--out results.json] [--no-db] [--fast] [--dry]

jobs.json (see tools/origfarm/jobs_v28v29.json):

  {"name": "...",
   "defaults": {"repeat": 3, "fast": false, "record": ["length"]},
   "snapshots": {"fs1-battle": {"game": 1, "layout": "out/..../l1_SAVE30.DAT", "steps": "out/..../l1_steps.json"}},
   "steps": [{"id": "fs1-c31", "snapshot": "fs1-battle", "step": "c31-a", "repeat": 5,
              "record": ["length", {"frames_ms": [0, 500, 1000]}, "avi"]}]}

 * every snapshot that does not exist yet is built first (mksnap.py: the one slow boot per game);
 * every (step, repeat) is one task: copy the snapshot's c.img, start DOSBox, load the state (~2 s), run the step, kill DOSBox;
 * `--workers N` runs N tasks at once (default: from the machine, capped at 2 while a foreign DOSBox runs);
 * record: "length" = the effect window (wave buffer set -> released) in GUEST milliseconds; {"frames_ms": [...]} = screenshots at those
   guest times after the effect started; "avi" = DOSBox's own video + audio capture of the whole run;
 * results: out/origfarm/results/<name>-<time>.json and the reference DB out/origdb/<step id>.json (git-ignored): the original is measured once,
   compare.py checks the port against the DB with no emulator.
"""
import argparse
import concurrent.futures as cf
import json
import multiprocessing as mp
import os
import shutil
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)


def _abs(p):
    import farm
    return p if os.path.isabs(p) else os.path.join(farm.REPO, p)


def norm_record(rec):
    out = {'length': False, 'frames_ms': [], 'avi': False, 'wav': False, 'watch': {}, 'tail_ms': 0}
    for r in rec or []:
        if r == 'length':
            out['length'] = True
        elif r == 'avi':
            out['avi'] = True
        elif r == 'wav':
            out['wav'] = True       # DOSBox's sound-only capture (Ctrl+F6): no video encoding, so the guest timing is not disturbed like with 'avi'
        elif isinstance(r, dict) and 'frames_ms' in r:
            out['frames_ms'] = list(r['frames_ms'])
        elif isinstance(r, dict) and 'watch' in r:
            # {"watch": {"name": ["u32", "0x4512f4"], ...}}: extra guest words polled together with the guest clock; every change is kept
            out['watch'].update({k: (v[0], int(v[1], 16) if isinstance(v[1], str) else int(v[1])) for k, v in r['watch'].items()})
        elif isinstance(r, dict) and 'tail_ms' in r:
            out['tail_ms'] = int(r['tail_ms'])      # keep polling this long after the effect window closed (palette restore, result phase)
    return out


def worker_init():
    pass


def execute_task(task):
    """runs in a worker process: restore -> step -> kill.  Returns the result dict (never raises)."""
    import farm
    import castrun
    sys.path.insert(0, os.path.join(farm.REPO, 'tools', 'origtrace'))
    ident = mp.current_process()._identity
    tag = farm.TAGBASE + (ident[0] if ident else 0)
    res = dict(id=task['id'], snapshot=task['snapshot'], step=task['step'], rep=task['rep'], fast=task['fast'], tag=tag)
    t0 = time.time()
    I = None
    try:
        I = farm.Inst.from_snapshot(tag, task['snapshot'], conf_edits=task.get('conf'))
        res['restore_s'] = round(time.time() - t0, 2)
        res['copy_img_s'] = round(I.t.get('copy_img', 0), 2)
        res['load_state_s'] = round(I.t.get('load_state', 0), 2)
        if task['fast']:
            I.fast(True)
        rec = task['record']
        if rec['avi']:
            I.desk.key('C+A+F5')                 # before a unit is selected: Ctrl+Alt+F5 also reaches the guest as F5 (cast question)
            time.sleep(0.3)
        t1 = time.time()
        snap = json.load(open(os.path.join(farm.SNAPS, task['snapshot'], 'snap.json')))
        import v15drive
        I.attach(writable=True, cache=snap.get('pt'), modew=v15drive.G[I.game]['modew'])
        r = castrun.CastRun(I, _abs(task['steps']), _abs(task['layout']), park=snap.get('park'))
        r.clk = snap.get('clock')
        res['attach_s'] = round(time.time() - t1, 2)
        if rec['wav']:
            g_a = I.mem.phys_u32(r.clk)
            I.desk.key('C+F6')
            res['wav_key_ms'] = [g_a, I.mem.phys_u32(r.clk)]      # guest clock before / after the key press (capture starts in between)
        n = next(i for i, s in enumerate(r.steps, 1) if s['name'] == task['step'])
        t2 = time.time()
        hook = None
        frames = []
        if rec['frames_ms']:
            hook = FrameTrigger(I, rec['frames_ms'], frames, r.clk)
        out = r.run(n, record_hook=hook, extra_watch=rec['watch'], tail_ms=rec['tail_ms'])
        res['run_s'] = round(time.time() - t2, 2)
        res.update({k: v for k, v in out.items() if k != 'rows'})
        res['rows'] = out.get('rows', [])[:60]
        if rec['watch']:
            res['wrows'] = out.get('wrows', [])
        if frames:
            res['frames'] = frames
        if rec['wav']:
            res['wav_stop_ms'] = I.mem.phys_u32(r.clk)
            I.desk.key('C+F6')
            time.sleep(1.0)
            res['wav'] = sorted(os.listdir(I.capture))
        if rec['avi']:
            I.desk.key('C+A+F5')
            time.sleep(1.5)
            res['avi'] = sorted(os.listdir(I.capture))
        res['kept'] = []
        if rec['frames_ms'] or rec['avi'] or rec['wav']:
            dst = os.path.join(farm.DB, 'media', task['id'], 'r%d' % task['rep'])
            os.makedirs(dst, exist_ok=True)
            for f in os.listdir(I.capture):
                shutil.copy2(os.path.join(I.capture, f), dst)
                res['kept'].append(f)
        res['wall_s'] = round(time.time() - t0, 2)
        res['ok'] = bool(out.get('ok'))
    except Exception as e:
        import traceback
        res.update(ok=False, error=repr(e), tb=traceback.format_exc()[-800:], wall_s=round(time.time() - t0, 2))
    finally:
        if I:
            I.stop()
    return res


class FrameTrigger:
    """poller hook: when the wave buffer is set, a thread presses the DOSBox screenshot key at the requested guest times"""
    def __init__(self, inst, times_ms, out, clk):
        import threading
        self.inst, self.times, self.out, self.clk, self.armed = inst, sorted(times_ms), out, clk, False
        self._thr = threading

    def __call__(self, row):
        if self.armed or not row[2].get('buf'):
            return
        self.armed = True
        self._thr.Thread(target=self._go, args=(row[1],), daemon=True).start()

    def _go(self, g0):
        m = self.inst.mem
        for t in self.times:
            while ((m.phys_u32(self.clk) - g0) & 0xffffffff) < t:
                time.sleep(0.0005)
            self.inst.desk.key('C+F5', hold=0.02)
            self.out.append(dict(want_ms=t, got_ms=(m.phys_u32(self.clk) - g0) & 0xffffffff))


def build_snapshots(job, tag):
    import farm
    import mksnap
    for name, sn in job['snapshots'].items():
        d = os.path.join(farm.SNAPS, name)
        if os.path.exists(os.path.join(d, 'snap.json')):
            continue
        print('building snapshot', name, '(boot + game, once) ...', flush=True)
        t = time.time()
        mksnap.make(sn['game'], _abs(sn['layout']), _abs(sn['steps']), name, tag, 6, conf=sn.get('conf'))
        print('  snapshot %s ready in %.0f s' % (name, time.time() - t), flush=True)


def update_db(results, job, dbdir, fast, contended):
    os.makedirs(dbdir, exist_ok=True)
    by = {}
    for r in results:
        by.setdefault(r['id'], []).append(r)
    for sid, rs in by.items():
        p = os.path.join(dbdir, sid + '.json')
        db = json.load(open(p)) if os.path.exists(p) else dict(id=sid, runs=[])
        sn = job['snapshots'][rs[0]['snapshot']]
        db.update(game=sn['game'], step=rs[0]['step'], kind='effect-window', unit='ms (guest clock)')
        for r in rs:
            if not r.get('ok'):
                continue
            db['runs'].append(dict(window_ms=r.get('window_ms'), refused=r.get('refused'), plan=r.get('plan'), fast=r['fast'],
                                   contended=contended, when=time.strftime('%Y-%m-%d %H:%M:%S'), job=job.get('name')))
        w = [x['window_ms'] for x in db['runs'] if x['window_ms'] is not None and not x.get('contended')]
        if w:
            db['stats'] = dict(n=len(w), min=min(w), max=max(w), mean=round(sum(w) / len(w), 1), median=sorted(w)[len(w) // 2])
        json.dump(db, open(p, 'w'), indent=1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('job')
    ap.add_argument('--workers', type=int, default=0)
    ap.add_argument('--only')
    ap.add_argument('--out')
    ap.add_argument('--no-db', action='store_true')
    ap.add_argument('--fast', action='store_true', help='override: fast forward every run')
    ap.add_argument('--conf', action='append', default=[], help='DOSBox conf override key=value (e.g. nosound=true), all runs')
    ap.add_argument('--repeat', type=int, default=0, help='override the repeat count')
    ap.add_argument('--dry', action='store_true')
    a = ap.parse_args()
    import farm
    job = json.load(open(a.job))
    dfl = dict(repeat=1, fast=False, record=['length'])
    dfl.update(job.get('defaults', {}))
    only = set(a.only.split(',')) if a.only else None
    for kv in a.conf:
        dfl.setdefault('conf', {})[kv.split('=')[0]] = kv.split('=', 1)[1]
    tasks = []
    for st in job['steps']:
        if only and st['id'] not in only:
            continue
        sn = job['snapshots'][st['snapshot']]
        rep = a.repeat or st.get('repeat', dfl['repeat'])
        for k in range(rep):
            tasks.append(dict(id=st['id'], snapshot=st['snapshot'], step=st['step'], rep=k, steps=sn['steps'], layout=sn['layout'],
                              fast=bool(a.fast or st.get('fast', dfl['fast'])), conf=dict(dfl.get('conf', {}), **st.get('conf', {})), record=norm_record(st.get('record', dfl['record']))))
    foreign = farm.foreign_dosbox()
    ncpu = os.cpu_count() or 4
    workers = a.workers or max(1, min(ncpu // 2, len(tasks)))
    contended = bool(foreign)
    if foreign:
        workers = min(workers, 2)
        print('foreign DOSBox running (pids %s): at most %d workers, timings marked contended' % ([p for p, _ in foreign], workers))
    print('%d tasks, %d workers' % (len(tasks), workers), flush=True)
    if a.dry:
        return
    ctx = mp.get_context('spawn')
    build_snapshots(job, farm.TAGBASE)
    t0 = time.time()
    results = []
    with cf.ProcessPoolExecutor(max_workers=workers, mp_context=ctx) as ex:
        futs = [ex.submit(execute_task, t) for t in tasks]
        for f in cf.as_completed(futs):
            r = f.result()
            results.append(r)
            print('%-12s rep %d  %s  window %s ms  (restore %.1fs run %.1fs wall %.1fs)%s' % (
                r['id'], r['rep'], 'ok ' if r.get('ok') else 'ERR', r.get('window_ms'), r.get('restore_s', 0), r.get('run_s', 0), r.get('wall_s', 0),
                '' if r.get('ok') else ' ' + str(r.get('error'))), flush=True)
    wall = time.time() - t0
    for r in results:
        r.pop('tb', None) if r.get('ok') else None
    outp = a.out or os.path.join(farm.OUT, 'results', '%s-%s.json' % (job.get('name', 'job'), time.strftime('%Y%m%d-%H%M%S')))
    os.makedirs(os.path.dirname(outp), exist_ok=True)
    json.dump(dict(job=job.get('name'), workers=workers, tasks=len(tasks), wall_s=round(wall, 1), contended=contended, results=results),
              open(outp, 'w'), indent=1)
    print('wall %.1f s for %d tasks (%.1f s per task); results %s' % (wall, len(tasks), wall / max(1, len(tasks)), outp))
    if not a.no_db:
        update_db(results, job, farm.DB, a.fast, contended)


if __name__ == '__main__':
    main()
