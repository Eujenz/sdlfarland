"""V20 (FS1 events 26-50): one segment = battle-start save of event E (slot k = E-25 of the scratch copy written by
   FARLAND_SAVE_MIRROR=hi, see docs/archive/verify/v20-fs1-26-50.md) -> force-win in the original and in the port.

  python v20run.py K INST DATADIR OUTDIR     K = slot 1..25 (event 25+K); INST = DOSBox instance number (use a number nobody else uses)
Writes OUTDIR/p<K>.jsonl (port), o<K>.jsonl (original), d<K>.txt (diff.py --all).  Original: complete(E), begin(E+1), battle E+1, one
enemy phase.  K = 25 (event 50): complete(50) and the ending, 420 s."""
import os, subprocess, sys
here = os.path.dirname(os.path.abspath(__file__))
repo = os.path.dirname(os.path.dirname(here))
k, inst, data, out = int(sys.argv[1]), sys.argv[2], sys.argv[3], sys.argv[4]
os.makedirs(out, exist_ok=True)
env = dict(os.environ, SDL_VIDEODRIVER='offscreen', PATH='C:/msys64/ucrt64/bin;' + os.environ['PATH'], PYTHONIOENCODING='utf-8')
last = k == 25
p, o = os.path.join(out, 'p%02d.jsonl' % k), os.path.join(out, 'o%02d.jsonl' % k)
if '--no-port' not in sys.argv:
    subprocess.run([os.path.join(repo, 'build3', 'farland.exe'), os.path.join(data, 'FS'), '--load', str(k), '--force-win', '--end-turn-once',
                    '--autoplay', '--turbo', '--nodraw', '--max-ms', '900000', '--trace', p], env=env, timeout=600,
                   stdout=open(os.path.join(out, 'p%02d.log' % k), 'w'), stderr=subprocess.STDOUT)
if '--no-orig' not in sys.argv:
    until, secs = ('420', '420') if last else ('turn+1', '1000')
    subprocess.run([sys.executable, os.path.join(here, 'run_orig.py'), '--inst', inst, '--save', os.path.join(data, 'saves', 'SAVE%02d.DAT' % k),
                    '--slot', str(k), '--force-win', '--after-keys', 'F10 WAIT700 ENTER', '--until', until, '--skip-waits', '--secs', secs,
                    '--out', o], env=env, timeout=1300)
if os.path.exists(o) and os.path.exists(p):
    with open(os.path.join(out, 'd%02d.txt' % k), 'w', encoding='utf-8') as f:
        subprocess.run([sys.executable, os.path.join(here, 'diff.py'), o, p, '--all'], env=env, stdout=f)
