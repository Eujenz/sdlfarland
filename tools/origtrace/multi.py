"""V1-style segments of the ORIGINAL on ONE booted Win95 instance (boot + launch ~100 s once instead of per segment).

  python multi.py --events 28,29,30,31 [--inst 3] [--out out/multi]

Every event N is injected before the boot as `SAVE<k>.DAT` (k = 1..30, the port-written save of N's start, see mkinject.py) next to
its patched EVENTnn.DAT; the first segment loads slot 1 from the launcher's save list, every later one presses F1 (system menu
"load", allowed whenever the UI is idle: docs/engine/system-ui.md 4) in the idle player phase that ended the previous segment and picks the
next row of the same dialog.  Per segment the usual Driver / Sampler (run_orig.py) writes <out>/o<N>.jsonl; the port side
(`--nodraw` turbo, same flags as v1run.py) writes <out>/p<N>.jsonl and diff.py <out>/d<N>.txt.

Limits: battle-start arcs only (`until turn+1`); at most 30 events per boot (save slots 1..30, slot 30 is the autosave slot but
nothing here relies on that); one DOSBox instance."""
import argparse
import os
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
import inst as instmod            # noqa: E402
from guestmem import GuestMem     # noqa: E402
from origstate import Reader, A1, A2  # noqa: E402
from sampler import Sampler       # noqa: E402
import run_orig                   # noqa: E402


def build_inject(events, outdir, port_exe, env):
    shutil.rmtree(outdir, ignore_errors=True)
    os.makedirs(outdir)
    for k, n in enumerate(events, 1):
        tmp = os.path.join(outdir, '_t%d' % n)
        subprocess.run([sys.executable, os.path.join(HERE, 'mkinject.py'), str(n), tmp, '--port-exe', port_exe], env=env, check=True,
                       stdout=subprocess.DEVNULL)
        shutil.copyfile(os.path.join(tmp, 'SAVE30.DAT'), os.path.join(outdir, 'SAVE%02d.DAT' % k))
        ev = 'EVENT%02d.DAT' % n
        shutil.copyfile(os.path.join(tmp, ev), os.path.join(outdir, ev))
        shutil.rmtree(tmp)


def port_trace(n, out, port_exe, env):
    gd = os.path.join(instmod.BASE, 'gamedata', 'FS')
    p = os.path.join(out, 'p%d.jsonl' % n)
    subprocess.run([port_exe, gd, '--event', str(n), '--label', 'begin', '--play', '--autoplay', '--turbo', '--nodraw', '--end-turn',
                    '--max-ms', '900000', '--trace', p], env=env, timeout=600, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return p


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--events', required=True)
    ap.add_argument('--inst', type=int, default=3)
    ap.add_argument('--out', default=os.path.join(REPO, 'out', 'multi'))
    ap.add_argument('--after-keys', default='F10 WAIT700 ENTER')
    ap.add_argument('--until', default='turn+1')
    ap.add_argument('--secs', type=float, default=700)
    ap.add_argument('--adv', type=int, default=800)
    ap.add_argument('--settle', type=float, default=8)
    ap.add_argument('--port-exe', default=os.path.join(REPO, 'build3', 'farland.exe'))
    ap.add_argument('--no-port', action='store_true')
    a = ap.parse_args()
    events = [int(x) for x in a.events.split(',')]
    if len(events) > 30:
        sys.exit('at most 30 events per boot')
    os.makedirs(a.out, exist_ok=True)
    env = dict(os.environ, SDL_VIDEODRIVER='offscreen', PATH='C:/msys64/ucrt64/bin;' + os.environ['PATH'], PYTHONIOENCODING='utf-8')
    t_start = time.time()
    inj = os.path.join(a.out, 'inject')
    build_inject(events, inj, a.port_exe, env)
    if not a.no_port:
        for n in events:
            port_trace(n, a.out, a.port_exe, env)
    t_port = time.time()
    print('port side + injection: %.0f s' % (t_port - t_start), flush=True)
    I = instmod.Instance(a.inst, game=1, inject_dir=inj)
    I.prepare()
    times = []
    try:
        t0 = time.time()
        I.boot()
        I.launch_game()
        print('booted + launcher after %.0f s' % (time.time() - t0), flush=True)
        m = None
        for k, n in enumerate(events):
            ts = time.time()
            if k == 0:
                I.load_slot(1)
            else:
                I.desk.keys('F1')
                time.sleep(2.5)
                I.load_slot(k + 1)
            time.sleep(a.settle)
            if m:
                m.close()
            m = GuestMem(I.pid, writable=True)
            ok = False
            for _ in range(10):
                if m.locate(instmod.EXE[1]) and m.u16(A1['mode']) < 20:
                    ok = True
                    break
                time.sleep(2)
            if not ok:
                print('event %d: could not locate the game after the load' % n, flush=True)
                break
            r = Reader(m, 1)
            o = os.path.join(a.out, 'o%d.jsonl' % n)
            s = Sampler(r, o, relocate=lambda: m.locate(instmod.EXE[1]))
            drv = run_orig.Driver(I.desk, a.adv, a.after_keys, a.until, m, True, 1, r, False, '')
            s.run(a.secs, drv)
            s.close()
            times.append(time.time() - ts)
            print('event %d: segment %.0f s (%d samples)' % (n, times[-1], s.written), flush=True)
            if not a.no_port:
                with open(os.path.join(a.out, 'd%d.txt' % n), 'w', encoding='utf-8') as f:
                    subprocess.run([sys.executable, os.path.join(HERE, 'diff.py'), o, os.path.join(a.out, 'p%d.jsonl' % n)], env=env, stdout=f)
        print('total original side: %.0f s for %d segments (segment times %s)' % (time.time() - t0, len(times), ' '.join('%.0f' % x for x in times)), flush=True)
    finally:
        I.stop()


if __name__ == '__main__':
    main()
