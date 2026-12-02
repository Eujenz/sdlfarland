"""One V1 cross-check: python v1run.py N [--no-orig]  -> out/v1/{iN,pN.jsonl,oN.jsonl,dN.txt}
Port trace (--end-turn), save+patched-event injection, original trace (--skip-waits, F10 WAIT700 ENTER), diff."""
import os, subprocess, sys
here = os.path.dirname(os.path.abspath(__file__))
repo = os.path.dirname(os.path.dirname(here))
n = int(sys.argv[1])
label = sys.argv[2] if len(sys.argv) > 2 and not sys.argv[2].startswith('--') else 'begin'
tag = str(n) if label == 'begin' else '%d_%s' % (n, label)
out = os.path.join(repo, 'out', 'v1')
os.makedirs(out, exist_ok=True)
env = dict(os.environ, SDL_VIDEODRIVER='offscreen', PATH='C:/msys64/ucrt64/bin;' + os.environ['PATH'], PYTHONIOENCODING='utf-8')
sys.path.insert(0, os.path.join(here, '..'))
import fsroot  # noqa: E402
gd = os.path.join(fsroot.gamedata(), 'FS')
p = os.path.join(out, 'p%s.jsonl' % tag)
subprocess.run([os.path.join(repo, 'build3', 'farland.exe'), gd, '--event', str(n), '--label', label, '--play', '--autoplay', '--turbo', '--nodraw', '--end-turn',
                '--max-ms', '900000', '--trace', p], env=env, timeout=600)
arc = n in (25, 26, 50) and label == 'begin'
until = 'secs' if arc else ('event+1' if label == 'complete' else 'turn+1')
secs = '420' if arc else ('240' if label == 'complete' else '700')
if '--no-orig' not in sys.argv:
    inj = os.path.join(out, 'i%s' % tag)
    subprocess.run([sys.executable, os.path.join(here, 'mkinject.py'), str(n), inj, '--label', label], env=env, check=True)
    o = os.path.join(out, 'o%s.jsonl' % tag)
    subprocess.run([sys.executable, os.path.join(here, 'run_orig.py'), '--inst', os.environ.get('V1_INST', '3'), '--inject-dir', inj, '--skip-waits',
                    '--after-keys', 'F10 WAIT700 ENTER', '--until', until, '--secs', secs, '--shots-dir', os.path.join(out, 's%s' % tag), '--out', o], env=env, timeout=1100)
    with open(os.path.join(out, 'd%s.txt' % tag), 'w', encoding='utf-8') as f:
        subprocess.run([sys.executable, os.path.join(here, 'diff.py'), o, p], env=env, stdout=f)
