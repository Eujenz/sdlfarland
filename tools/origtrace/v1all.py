"""python v1all.py 28 29 ... : v1run.py for each event in turn (one DOSBox at a time), one retry if the original failed."""
import os, subprocess, sys
here = os.path.dirname(os.path.abspath(__file__))
for n in sys.argv[1:]:
    for attempt in (1, 2):
        r = subprocess.run([sys.executable, os.path.join(here, 'v1run.py'), n], timeout=1500)
        o = os.path.join(os.path.dirname(os.path.dirname(here)), 'out', 'v1', 'o%s.jsonl' % n)
        if r.returncode == 0 and os.path.exists(o) and os.path.getsize(o) > 50000:
            break
        print('event %s attempt %d failed (rc %s)' % (n, attempt, r.returncode), flush=True)
