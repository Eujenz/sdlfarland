"""One V1 cross-check: python v1run.py N [--no-orig]  -> out/v1/{iN,pN.jsonl,oN.jsonl,dN.txt}
Port trace (--end-turn), save+patched-event injection, original trace (--skip-waits, F10 WAIT700 ENTER), diff."""
import os, subprocess, sys
here = os.path.dirname(os.path.abspath(__file__))
repo = os.path.dirname(os.path.dirname(here))
n = int(sys.argv[1])
out = os.path.join(repo, 'out', 'v1')
os.makedirs(out, exist_ok=True)
env = dict(os.environ, SDL_VIDEODRIVER='offscreen', PATH='C:/msys64/ucrt64/bin;' + os.environ['PATH'], PYTHONIOENCODING='utf-8')
gd = r'C:\Users\USER\Documents\Farland Saga\gamedata\FS'
p = os.path.join(out, 'p%d.jsonl' % n)
subprocess.run([os.path.join(repo, 'build', 'farland.exe'), gd, '--event', str(n), '--play', '--autoplay', '--turbo', '--end-turn',
                '--max-ms', '900000', '--trace', p], env=env, timeout=600)
if '--no-orig' not in sys.argv:
    inj = os.path.join(out, 'i%d' % n)
    subprocess.run([sys.executable, os.path.join(here, 'mkinject.py'), str(n), inj], env=env, check=True)
    o = os.path.join(out, 'o%d.jsonl' % n)
    subprocess.run([sys.executable, os.path.join(here, 'run_orig.py'), '--inst', '3', '--inject-dir', inj, '--skip-waits',
                    '--after-keys', 'F10 WAIT700 ENTER', '--until', 'secs' if n in (25, 26, 50) else 'turn+1', '--secs', '420' if n in (25, 26, 50) else '700', '--shots-dir', os.path.join(out, 's%d' % n), '--out', o], env=env, timeout=1100)
    with open(os.path.join(out, 'd%d.txt' % n), 'w', encoding='utf-8') as f:
        subprocess.run([sys.executable, os.path.join(here, 'diff.py'), o, p], env=env, stdout=f)
