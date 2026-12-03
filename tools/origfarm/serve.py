"""Start an instance from a snapshot and leave it running (for the old origtrace drivers / manual probing), or stop it.

  python tools/origfarm/serve.py --snapshot fs1-battle --tag 910 [--fast]     # prints the pid; the drivers find it as --inst 910
  python tools/origfarm/serve.py --stop 910                                   # kills OUR pid of that instance only and removes its folder
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import farm  # noqa: E402


def stop(tag):
    d = os.path.join(farm.RUNS, 'inst%d' % tag)
    try:
        pid = json.load(open(os.path.join(d, 'inst.json')))['pid']
    except Exception:
        pid = None
    if pid:
        cl = subprocess.run(['powershell', '-NoProfile', '-Command', "(Get-CimInstance Win32_Process -Filter 'ProcessId=%d').CommandLine" % pid],
                            capture_output=True, text=True).stdout
        if os.path.normcase(os.path.normpath(d)) in os.path.normcase(cl.replace('/', os.sep)):
            subprocess.run(['taskkill', '/PID', str(pid), '/F'], capture_output=True)
            print('killed', pid)
        else:
            print('pid %s is not ours (%r): not killed' % (pid, cl[:80]))
    time.sleep(1.0)
    shutil.rmtree(d, ignore_errors=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--snapshot')
    ap.add_argument('--tag', type=int, default=farm.TAGBASE + 10)
    ap.add_argument('--fast', action='store_true')
    ap.add_argument('--stop', type=int)
    a = ap.parse_args()
    if a.stop is not None:
        stop(a.stop)
        return
    I = farm.Inst.from_snapshot(a.tag, a.snapshot, keep=True)
    if a.fast:
        I.fast(True)
    print('pid %d desktop %s restored in %.1f s' % (I.pid, I.desk.name, I.t['restore_total']), flush=True)


if __name__ == '__main__':
    main()
