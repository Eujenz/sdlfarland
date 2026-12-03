"""Run a command and print the host CPU it used (machine-wide busy seconds / wall) - to see what a DOSBox setting costs.

  python tools/origfarm/cpuwrap.py -- python tools/origfarm/run.py jobs.json ...
"""
import subprocess
import sys
import time

import psutil


def main():
    cmd = sys.argv[sys.argv.index('--') + 1:]
    a = psutil.cpu_times()
    t0 = time.time()
    rc = subprocess.call(cmd)
    w = time.time() - t0
    b = psutil.cpu_times()
    busy = (b.user - a.user) + (b.system - a.system)
    print('CPU: wall %.1f s, machine busy %.1f cpu-s = %.2f cores on average (%d logical)' % (w, busy, busy / w, psutil.cpu_count()))
    return rc


if __name__ == '__main__':
    sys.exit(main())
