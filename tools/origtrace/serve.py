"""Start ONE instance of the original (boot, launch the game, new game or load a slot) and leave it running, so that several
probe / sampler runs can attach to it (`run_orig.py --attach ot_iN PID`).  Writes inst.json next to the instance copy.

  python serve.py --inst 7 --game 2 --new            # boot, FS2 icon, new game
  python serve.py --inst 7 --game 2 --save S.DAT --slot 30
  python serve.py --stop 7                           # kill OUR pid of that instance and delete its copy

The pid is recorded and verified against the DOSBox command line before it is killed."""
import argparse
import json
import os
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import inst as instmod  # noqa: E402


def cmdline(pid):
    out = subprocess.run(['powershell', '-NoProfile', '-Command',
                          "(Get-CimInstance Win32_Process -Filter 'ProcessId=%d').CommandLine" % pid],
                         capture_output=True, text=True).stdout
    return out.strip()


def stop(n):
    d = os.path.join(instmod.OUT, 'inst%d' % n)
    try:
        info = json.load(open(os.path.join(d, 'inst.json')))
    except Exception:
        info = {}
    pid = info.get('pid')
    if pid:
        cl = cmdline(pid)
        if d.lower().replace('/', '\\') in cl.lower().replace('/', '\\'):
            subprocess.run(['taskkill', '/PID', str(pid), '/F'], capture_output=True)
            print('killed', pid)
        else:
            print('pid %s does not belong to %s (%r): not killed' % (pid, d, cl[:100]))
    time.sleep(1.5)
    shutil.rmtree(d, ignore_errors=True)
    print('removed', d)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, default=7)
    ap.add_argument('--game', type=int, default=1)
    ap.add_argument('--new', action='store_true')
    ap.add_argument('--title', action='store_true', help='stop at the title / save list (no slot loaded)')
    ap.add_argument('--save')
    ap.add_argument('--slot', type=int, default=30)
    ap.add_argument('--stop', type=int)
    a = ap.parse_args()
    if a.stop is not None:
        stop(a.stop)
        return
    I = instmod.Instance(a.inst, game=a.game, save=a.save, keep=True)
    I.prepare()
    t0 = time.time()
    I.boot()
    I.launch_game()
    if a.title:
        pass
    elif a.new:
        I.new_game()
    else:
        I.load_slot(a.slot)
    json.dump(dict(pid=I.pid, desktop=I.desk.name, game=a.game), open(os.path.join(I.dir, 'inst.json'), 'w'))
    print('pid %d desktop %s ready after %.0f s' % (I.pid, I.desk.name, time.time() - t0))
    sys.stdout.flush()


if __name__ == '__main__':
    main()
