"""python v1all.py 28 29 26:start 30:complete ... : v1run.py for each event[:label] in turn (one DOSBox at a time), one retry if the original failed."""
import os, subprocess, sys
here = os.path.dirname(os.path.abspath(__file__))
for a in sys.argv[1:]:
    n, _, label = a.partition(':')
    tag = n if not label else '%s_%s' % (n, label)
    for attempt in (1, 2):
        r = subprocess.run([sys.executable, os.path.join(here, 'v1run.py'), n] + ([label] if label else []), timeout=1500)
        o = os.path.join(os.path.dirname(os.path.dirname(here)), 'out', 'v1', 'o%s.jsonl' % tag)
        if r.returncode == 0 and os.path.exists(o) and os.path.getsize(o) > 20000:
            break
        print('event %s attempt %d failed (rc %s)' % (a, attempt, r.returncode), flush=True)
