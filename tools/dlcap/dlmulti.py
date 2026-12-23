#!/usr/bin/env python3
"""Record several ORIGINAL scenes on ONE boot of Win95 (display-list capture, docs/testing/display-list.md).

  python tools/dlcap/dlmulti.py --game 1 --events 4,7,12,25,28 --out out/dl/m1 [--inst 3]

Every event N is injected before the boot as SAVE<k>.DAT (port-written save of N's `begin`, tools/origtrace/mkinject.py) with the patched FS.EXE; the first
scene loads slot 1 from the launcher's list, later ones press F1 (load) in the idle battle that ended the previous scene.  Each scene is driven by the ring
itself like dlrun.py.  Writes <out>_<N>.pkl (raw records) and <out>_<N>.dl (display list) per scene and prints the measured cost."""
import argparse
import os
import pickle
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(HERE, '..', 'origtrace'))
sys.path.insert(0, HERE)
import inst as instmod            # noqa: E402
from guestmem import GuestMem     # noqa: E402
import multi                      # noqa: E402
import dlpatch                    # noqa: E402
import dlread                     # noqa: E402
import dlconv                     # noqa: E402


def build_inject(events, outdir, port_exe, env, game):
    shutil.rmtree(outdir, ignore_errors=True)
    os.makedirs(outdir)
    for k, n in enumerate(events, 1):
        tmp = os.path.join(outdir, '_t%d' % n)
        subprocess.run([sys.executable, os.path.join(ROOT, 'tools', 'origtrace', 'mkinject.py'), str(n), tmp, '--port-exe', port_exe, '--game', str(game)],
                       env=env, check=True, stdout=subprocess.DEVNULL)
        shutil.copyfile(os.path.join(tmp, 'SAVE30.DAT'), os.path.join(outdir, 'SAVE%02d.DAT' % k))
        ev = 'EVENT%02d.DAT' % n
        shutil.copyfile(os.path.join(tmp, ev), os.path.join(outdir, ev))
        shutil.rmtree(tmp)


def drive_scene(I, p, start, adv, max_s, log, turn=False):
    """Drive one scene; returns the index (into p.recs) where it ends."""
    t0 = time.time()
    seen, last_ev, last_press, stall = start, time.time(), 0, 0
    script_seen, nonscript_since, shop_t = False, None, 0
    turn_state, turn_t, turn_mode_seen, last_mode, last_mode_t = 0, 0, False, 0, 0
    n_press = 0
    while time.time() - t0 < max_s:
        time.sleep(0.1)
        n = len(p.recs)
        now = time.time()
        for r in p.recs[seen:n]:
            if r[1] in (3, 4, 7) and not (r[1] == 3 and r[2][2] < 8):
                last_ev = now
            if r[1] == 3 and r[2][2] < 8:
                shop_t = now
            if r[1] == 1:
                mode = r[2][3] & 0xffff
                if mode != last_mode:
                    last_mode, last_mode_t = mode, now
                if mode == 4:
                    script_seen, nonscript_since = True, None
                elif script_seen and nonscript_since is None:
                    nonscript_since = now
        seen = n
        if script_seen and nonscript_since and now - nonscript_since > 6 and now - last_ev > 3 and not turn:
            return n, n_press
        if turn and script_seen and nonscript_since and now - nonscript_since > 6 and now - last_ev > 3 and turn_state == 0:
            I.desk.keys('F10 WAIT700 ENTER')       # end the player phase once: the enemy phase is the battle part of the scene
            turn_state, turn_t, turn_mode_seen = 1, now, False
            continue
        if turn_state:
            for r in p.recs[max(start, n - 400):n]:
                pass
            if now - turn_t > 3 and last_mode != 1:
                turn_mode_seen = True
            if turn_mode_seen and last_mode == 1 and now - turn_t > 8 and now - last_ev > 4 and now - last_mode_t > 4:
                return n, n_press
            if now - turn_t > 120:
                log('turn timed out')
                return n, n_press
            continue
        if now - last_ev > adv and last_press < last_ev:
            I.desk.keys('ENTER')
            last_press = now
            n_press += 1
        elif now - last_ev > 4 and now - last_press > 4:
            stall += 1
            last_press = now
            I.desk.keys('ESC WAIT300 A+R WAIT600 A+Y' if now - shop_t < 30 else 'ENTER')
        elif nonscript_since and now - last_press > 3:
            I.desk.keys('ENTER')                    # battle intro states wait for a key
            last_press = now
    log('scene timed out')
    return len(p.recs), n_press


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--game', type=int, default=1)
    ap.add_argument('--events', required=True)
    ap.add_argument('--inst', type=int, default=3)
    ap.add_argument('--out', required=True)
    ap.add_argument('--adv', type=float, default=0.8)
    ap.add_argument('--max-scene', type=float, default=240)
    ap.add_argument('--turn', default='', help='events whose battle is played one enemy phase (F10) after the story')
    ap.add_argument('--snap', action='store_true', help='start from a booted-guest snapshot (built on first use, tools/dlcap/dlsnap.py) instead of a cold boot')
    ap.add_argument('--settle', type=float, default=8)
    a = ap.parse_args()
    events = [int(x) for x in a.events.split(',')]
    env = dict(os.environ, SDL_VIDEODRIVER='offscreen', PATH='C:/msys64/ucrt64/bin;' + os.environ['PATH'], PYTHONIOENCODING='utf-8')
    inj = a.out + '_inj'
    t_start = time.time()
    build_inject(events, inj, os.path.join(ROOT, 'build3', 'farland.exe'), env, a.game)
    head, _, _ = dlpatch.build(instmod.EXE[a.game], os.path.join(inj, 'FS.EXE'), a.game)
    if a.snap:
        import dlsnap
        name = dlsnap.snap_name(a.game, inj)
        if not dlsnap.exists(name):
            dlsnap.make(a.game, inj)
        I = dlsnap.restore(name, tag=a.inst + 960)
    else:
        I = instmod.Instance(a.inst, game=a.game, inject_dir=inj)
        I.prepare()
    log = lambda s: print(s, flush=True)
    costs = []
    try:
        t0 = time.time()
        if not a.snap:
            I.boot()
            I.launch_game()
        log('booted + launcher after %.0f s' % (time.time() - t0))
        m = GuestMem(I.pid)
        for _ in range(10):
            if m.locate(os.path.join(inj, 'FS.EXE')):
                break
            time.sleep(2)
        else:
            raise SystemExit('could not locate the game')
        poller = dlread.DLPoller(m, game=a.game, head=head)   # started before the first load: nothing the game draws can be older than the poller
        poller.start()
        for k, n in enumerate(events):
            ts = time.time()
            mark = len(poller.recs)
            if k == 0:
                I.load_slot(1)
            else:
                I.desk.keys('F1')
                time.sleep(2.5)
                I.load_slot(k + 1)
            time.sleep(a.settle)
            end, npress = drive_scene(I, poller, mark, a.adv, a.max_scene, log, str(n) in a.turn.split(','))
            recs = poller.recs[mark:end]
            pickle.dump(recs, open('%s_%d.pkl' % (a.out, n), 'wb'))
            txt, scr = dlconv.convert(recs, a.game)
            open('%s_%d.dl' % (a.out, n), 'w', encoding='utf-8').write(txt)
            costs.append(time.time() - ts)
            log('event %d: %d records, %d frames, %d Enter presses, segment %.0f s' % (n, len(recs), txt.count('\nF '), npress, costs[-1]))
        poller.stop()
        log('total original side: %.0f s (boot %.0f s, segments %s), lost %d records (max backlog %d of %d, longest poll gap %.0f ms)' % (
            time.time() - t0, costs and (time.time() - t0 - sum(costs)), ' '.join('%.0f' % c for c in costs), poller.lost, poller.max_backlog, dlread.N, poller.max_gap * 1000))
    finally:
        I.stop()


if __name__ == '__main__':
    main()
