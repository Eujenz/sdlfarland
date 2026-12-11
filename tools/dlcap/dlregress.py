#!/usr/bin/env python3
"""V37 battle regression in one command: replay every recorded display-list batch in the port, compare what a player sees (damage / heal
digits, the outcome of every unit, hit marks), re-record the original (up to --reps times) for each step that differs, and sort the differences into

  real    - the original gives the same result every time and the port differs: a port bug to look at
  random  - the original itself changes between runs with the same RNG words (timing inside the guest), or one of its runs gives what the
            port gives: not a port bug

Status-only outcome differences are counted apart: the harness writes states into guest memory, so the original does not show them
(docs/archive/verify/v37-batch-display-list.md section 2).  Pixel-level appearance (unitsweep) is not part of this: its differences are mostly
harness artefacts and sub-frame timing (sections 7 / 8), not something a player notices.

  python tools/dlcap/dlregress.py                     # all batches, port replay + re-record of suspects
  python tools/dlcap/dlregress.py --batches wpn,w2w   # some batches
  python tools/dlcap/dlregress.py --no-rerec          # compare only (no original runs)
  python tools/dlcap/dlregress.py --no-port           # reuse the port recordings already in out/dl/<batch>
  python tools/dlcap/dlregress.py --no-port --no-rerec --poses   # plus the pose / effect-frame differences (posecmp.py)

The originals must have been recorded once with dlbatch.py (out/dl/<batch>/b<N>.dl + b<N>_plan.json); re-records go to
out/dl/<batch>_rerec<N>.  Output: one line per real / random difference and a summary line per batch; exit 1 when a real difference is found."""
import argparse
import collections
import json
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
DL = os.path.join(ROOT, 'out', 'dl')
KNOWN = {k: v for k, v in json.load(open(os.path.join(HERE, 'dlregress_known.json'), encoding='utf-8')).items() if not k.startswith('_')}

# name: (game, layout or None, steps file in out/origfarm/lay)
BATCHES = collections.OrderedDict([
    ('batch', (1, None, 't1_steps.json')),   # FS1 targeted spells
    ('wpn', (1, None, 'w1_steps.json')),     # FS1 weapons, every party slot at distance 1 / 2
    ('w1c', (1, None, 'w1c_steps.json')),    # FS1 charged attacks
    ('w1m', (1, None, 'w1m_steps.json')),    # FS1 bow misses
    ('f2', (2, None, 't2_steps.json')),      # FS2 targeted spells
    ('w2', (2, None, 'w2_steps.json')),      # FS2 weapons (slots 0 / 1; slots 2 - 6 are unarmed in t2)
    ('w2c', (2, None, 'w2c_steps.json')),    # FS2 charged attacks
    ('w2w', (2, 't2w', 'w2w_steps.json')),   # FS2 slots 2 - 6 armed (layout t2w, mkw1.py --game 2)
    ('l1', (1, 'l1', 'l1_steps.json')),      # FS1 battle items and self-centred spells (layout l1, v15scen.py)
    ('l2', (2, 'l2', 'l2_steps.json')),      # FS2 battle items and self-centred spells (layout l2)
])


def numbers(path):
    """NUMBER.APD patterns drawn before the EXP box (W 160 300): the damage / heal digits and MISS!"""
    s = set()
    if not os.path.exists(path):
        return None
    for ln in open(path, encoding='utf-8', errors='replace'):
        if ln.startswith('W 160 300 '):
            break
        if ln.startswith('S ') and 'NUMBER' in ln and 'NUMBER' in ln.split()[2].split('|'):
            s.add(int(ln.split()[3]))
    return s


def hitmarks(path):
    """world positions (and flip) where a HITMARK is drawn"""
    sc = (0, 0)
    pend = []
    out = set()
    if not os.path.exists(path):
        return None
    for ln in open(path, encoding='utf-8', errors='replace'):
        if ln.startswith('M '):
            sc = tuple(map(int, ln.split()[2:4]))
        elif ln.startswith('S ') and 'HITMARK' in ln:
            v = ln.split()
            if 'HITMARK' in v[2].split('|'):   # the original names a sprite by every APD of its signature (FS2: HITMARK|NPC_18)
                pend.append((int(v[4]), int(v[5]), v[6]))
        elif ln.startswith('F '):
            for x, y, fl in pend:
                out.add((x + sc[0], y + sc[1], fl))
            pend = []
    return out


def orig_after(d, k):
    p = os.path.join(d, 'b%d_plan.json' % k)
    if not os.path.exists(p):
        return None
    return json.load(open(p)).get('after')


def port_after(d, k):
    import re
    lg = os.path.join(d, 'b%d_port_seq.log' % k)
    if not os.path.exists(lg):
        return None
    out = {}
    for ln in open(lg, encoding='utf-8', errors='replace'):
        m = re.match(r'SEQ \d+ slot (\d+) id \d+ hp \d+>(-?\d+) mp \d+>(-?\d+) exp \d+>(-?\d+) lv \S+ st \d+>(\d+)', ln)
        if m:
            sl, hp, mp, ex, st = map(int, m.groups())
            out[str(sl)] = dict(st=st, hp=hp, mp=mp, exp=ex)
    return out


def outcome_diff(o, p):
    """(visible, status_only) lists of 'slot N hp a/b ...' between two outcomes (o = the original's 'after', p = the other side)"""
    vis, sto = [], []
    if o is None or p is None:
        return vis, sto
    for sl, pv in sorted(p.items(), key=lambda kv: int(kv[0])):
        ov = o.get(sl)
        if not ov:
            continue
        dd = {key: (ov[key], pv[key]) for key in ('hp', 'mp', 'exp', 'st') if ov.get(key) != pv.get(key)}
        if not dd:
            continue
        txt = 'slot %s %s' % (sl, ' '.join('%s %d/%d' % (key, a, b) for key, (a, b) in dd.items()))
        (sto if list(dd) == ['st'] else vis).append(txt)
    return vis, sto


def step_view(d, k, port):
    """what a player sees of step k: numbers, hit marks, outcome (port: from the port files of d, else the original's)"""
    dl = os.path.join(d, 'b%d%s.dl' % (k, '_port' if port else ''))
    num, hm = numbers(dl), hitmarks(dl)
    # sorted lists, so a view stored in _orig_runs.json compares the same after the JSON round trip
    return dict(num=None if num is None else sorted(num), hm=None if hm is None else sorted([list(h) for h in hm]),
                after=port_after(d, k) if port else orig_after(d, k))


def compare(a, b):
    """visible differences between two views (a = the original's), and the status-only ones"""
    diffs = []
    if a['num'] is not None and b['num'] is not None and a['num'] != b['num']:
        diffs.append('numbers %s/%s' % (a['num'][:8], b['num'][:8]))
    if a['hm'] is not None and b['hm'] is not None and a['hm'] != b['hm']:
        diffs.append('hitmark %d/%d' % (len(a['hm']), len(b['hm'])))
    vis, sto = outcome_diff(a['after'], b['after'])
    diffs += vis
    return diffs, sto


def run(cmd, log):
    with open(log, 'w') as fh:
        return subprocess.run(cmd, cwd=ROOT, stdout=fh, stderr=subprocess.STDOUT).returncode


def batch_steps(name):
    p = os.path.join(DL, name, '_steps.json')
    if not os.path.exists(p):
        p = os.path.join(ROOT, 'out', 'origfarm', 'lay', BATCHES[name][2])
    return json.load(open(p))


def dlbatch_args(name, steps, out, port, workers):
    game, lay, sf = BATCHES[name]
    cmd = [sys.executable, os.path.join(HERE, 'dlbatch.py'), '--game', str(game), '--steps-file', sf, '--steps', steps, '--out', out,
           '--workers', str(workers)]
    if lay:
        cmd += ['--layout', lay]
    if port:
        cmd.append('--port')
    return cmd


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--batches', default=','.join(BATCHES), help='comma list of: ' + ', '.join(BATCHES))
    ap.add_argument('--workers', type=int, default=12, help='port replays in parallel')
    ap.add_argument('--rerec-workers', type=int, default=5, help='original re-records in parallel (one DOSBox each)')
    ap.add_argument('--no-port', action='store_true', help='reuse the port recordings already there')
    ap.add_argument('--no-rerec', action='store_true', help='do not re-record the original: differences stay "suspect"')
    ap.add_argument('--reps', type=int, default=2, help='original re-records per suspect step (default 2)')
    ap.add_argument('--poses', action='store_true', help='also list pose / effect-frame differences (posecmp.py, informational)')
    ap.add_argument('-v', '--verbose', action='store_true', help='also list the random differences one per line')
    a = ap.parse_args()
    t0 = time.time()
    total = collections.Counter()
    for name in [b.strip() for b in a.batches.split(',') if b.strip()]:
        if name not in BATCHES:
            print('unknown batch %s' % name)
            return 2
        d = os.path.join(DL, name)
        if not os.path.isdir(d):
            print('%-6s no original recordings in %s (record them once with dlbatch.py)' % (name, d))
            continue
        if not a.no_port:
            rc = run(dlbatch_args(name, 'all', d, True, a.workers), os.path.join(d, '_regress_port.log'))
            if rc:
                print('%-6s port replay failed (rc %d, see %s)' % (name, rc, os.path.join(d, '_regress_port.log')))
                total['fail'] += 1
                continue
        steps = batch_steps(name)
        sus = {}
        nsto = 0
        nstep = 0
        for k in range(1, len(steps) + 1):
            if not os.path.exists(os.path.join(d, 'b%d.dl' % k)):
                continue
            nstep += 1
            diffs, sto = compare(step_view(d, k, False), step_view(d, k, True))
            nsto += bool(sto)
            if diffs:
                sus[k] = diffs
        real, rand = {}, {}
        # every original outcome seen so far for a step (the first recording and all re-records, kept across runs in _orig_runs.json):
        # a coin-flip step stays random once the original has shown two outcomes or the port's outcome
        seen_p = os.path.join(d, '_orig_runs.json')
        seen = json.load(open(seen_p)) if os.path.exists(seen_p) else {}

        # steps that differ only in a trailing -repN (the same inputs recorded several times) pool their original outcomes
        def group(k):
            import re
            base = re.sub(r'-rep\d+$', '', steps[k - 1]['name'])
            if base == steps[k - 1]['name']:
                return [k]
            return [j for j in range(1, len(steps) + 1) if re.sub(r'-rep\d+$', '', steps[j - 1]['name']) == base]

        def is_random(k):
            runs = []
            for j in group(k):
                runs += seen.get(str(j), [step_view(d, j, False)] if os.path.exists(os.path.join(d, 'b%d.dl' % j)) else [])
            pv = step_view(d, k, True)
            return any(compare(runs[0], r)[0] for r in runs[1:]) or any(not compare(r, pv)[0] for r in runs)

        for k in sus:
            seen.setdefault(str(k), [step_view(d, k, False)])
        known = KNOWN.get(name, {})
        kn = {k: sus.pop(k) for k in list(sus) if str(k) in known}
        if sus and not a.no_rerec:
            left = {k: v for k, v in sus.items() if not is_random(k)}
            rand.update({k: v for k, v in sus.items() if k not in left})
            for r in range(1, a.reps + 1):
                if not left:
                    break
                rd = d + '_rerec%d' % r
                os.makedirs(rd, exist_ok=True)
                run(dlbatch_args(name, ','.join(map(str, sorted(left))), rd, False, min(a.rerec_workers, len(left))),
                    os.path.join(rd, '_regress_orig.log'))
                for k in list(left):
                    if os.path.exists(os.path.join(rd, 'b%d.dl' % k)):
                        seen[str(k)].append(step_view(rd, k, False))
                    if is_random(k):
                        rand[k] = left.pop(k)
            for k, diffs in left.items():
                real[k] = diffs
            json.dump(seen, open(seen_p, 'w'))
        elif sus:
            for k, v in sus.items():
                (rand if is_random(k) else real)[k] = v
        for k, diffs in sorted(real.items()):
            print('%-6s %-8s step %2d %-18s %s' % (name, 'suspect' if a.no_rerec else 'REAL', k, steps[k - 1]['name'], '; '.join(diffs)))
        if a.verbose:
            for k in sorted(kn):
                print('%-6s %-8s step %2d %-18s %s' % (name, 'known', k, steps[k - 1]['name'], known[str(k)]))
            for k, diffs in sorted(rand.items()):
                print('%-6s %-8s step %2d %-18s %s' % (name, 'random', k, steps[k - 1]['name'], '; '.join(diffs)))
        if a.poses:
            # V37: poses / effect frames one side shows for >= 20 frames that the other never draws (posecmp.py); informational, not counted:
            # random outcomes, statuses the harness writes and blank effect frames show up here too (docs/archive/verify/v37-batch-display-list.md 11)
            import posecmp
            for k in range(1, len(steps) + 1):
                if k in rand or k in kn or any('st=' in x for x in steps[k - 1].get('sets', [])):
                    continue
                for g, oo, pp in posecmp.step_diffs(d, k, 20):
                    print('%-6s %-8s step %2d %-18s %s orig-only %s port-only %s' % (name, 'pose', k, steps[k - 1]['name'], g[:28], oo[:6], pp[:6]))
        print('%-6s %3d steps: %d real, %d random, %d known, %d status-only (harness)' % (name, nstep, len(real), len(rand), len(kn), nsto))
        total['steps'] += nstep
        total['real'] += len(real)
        total['random'] += len(rand)
        total['known'] += len(kn)
    print('dlregress: %d steps, %d real, %d random, %d known, %.0f s%s' % (total['steps'], total['real'], total['random'], total['known'], time.time() - t0,
                                                                 ', %d batch(es) failed' % total['fail'] if total['fail'] else ''))
    return 1 if total['real'] or total['fail'] else 0


if __name__ == '__main__':
    sys.exit(main())
