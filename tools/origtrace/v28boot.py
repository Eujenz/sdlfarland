"""V28: serve.py with retries.  The hidden Win95 sometimes stops at 'While initializing device IOS: Windows protection error' right after the
previous instance was killed (about every second boot); this boots until the injected layout really is in the guest.

  python v28boot.py <inst> <game> <SAVE30.DAT of the layout> [--slot 30] [--tries 4]  ->  prints the pid of a working instance"""
import json
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import inst as instmod  # noqa: E402
from guestmem import GuestMem  # noqa: E402


def ok(n, game):
    try:
        pid = json.load(open(os.path.join(instmod.OUT, 'inst%d' % n, 'inst.json')))['pid']
        m = GuestMem(pid)
        if not m.locate(instmod.EXE[game]):
            return None
        time.sleep(3)
        units = 0x463840 if game == 1 else 0x477360
        return pid if m.u16(units) else None
    except Exception:
        return None


def main():
    n, game, save = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3]
    slot = int(sys.argv[sys.argv.index('--slot') + 1]) if '--slot' in sys.argv else 30
    tries = int(sys.argv[sys.argv.index('--tries') + 1]) if '--tries' in sys.argv else 4
    for t in range(tries):
        subprocess.run([sys.executable, os.path.join(HERE, 'serve.py'), '--stop', str(n)], capture_output=True)
        r = subprocess.run([sys.executable, os.path.join(HERE, 'serve.py'), '--inst', str(n), '--game', str(game), '--save', save, '--slot', str(slot)],
                           capture_output=True, text=True)
        pid = ok(n, game)
        if pid:
            print(pid)
            return
        print('boot %d failed (%s)' % (t + 1, r.stdout.strip()[-80:]), file=sys.stderr)
    sys.exit(1)


if __name__ == '__main__':
    main()
