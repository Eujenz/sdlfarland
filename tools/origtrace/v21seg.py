"""V21 (FS2 story, all episodes): one segment = port run + original run + diff, from a port-written save.

  python v21seg.py NAME hub:V1_05:3  --inst 160     # hub save V1_05, play on to the hub of episode 3 (stop there)
  python v21seg.py NAME batt:VB_07   --inst 161     # battle-start save VB_07: first phase, end turn once, forced victory, post-battle story
  options: --work DIR (scratch dir holding saves/ and fs2c/ = copy of gamedata/FS2 with the test saves), --no-orig, --no-port

Saves come from one port chain run (docs/archive/verify/v21-fs2-story.md section 1):
  FS2_TEST_SAVE_EACH=1 FS2_TEST_SAVE_DIR=<work>/fs2c farland <work>/fs2c --fs2 --event 0 --play --autoplay --autobattle --turbo --nodraw
then the V1_nn.DAT / VB_nn.DAT files are moved to <work>/saves.  The original loads a copy injected as SAVE05.DAT (slot 5)."""
import argparse
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('name')
    ap.add_argument('spec')
    ap.add_argument('--inst', type=int, default=160)
    ap.add_argument('--work', required=True)
    ap.add_argument('--no-orig', action='store_true')
    ap.add_argument('--outdir', default='out', help='sub directory of --work for the port trace and the diff (a re-run with a new build)')
    ap.add_argument('--origdir', default='out', help='sub directory of --work holding / receiving the original trace o_NAME.jsonl')
    ap.add_argument('--no-port', action='store_true')
    ap.add_argument('--secs', type=float, default=1000)
    ap.add_argument('--adv', type=int, default=300)
    a = ap.parse_args()
    kind, _, rest = a.spec.partition(':')
    save, _, stop = rest.partition(':')
    out = os.path.join(a.work, a.outdir)
    os.makedirs(out, exist_ok=True)
    odir = os.path.join(a.work, a.origdir)
    os.makedirs(odir, exist_ok=True)
    env = dict(os.environ, SDL_VIDEODRIVER='offscreen', PATH='C:/msys64/ucrt64/bin;' + os.environ['PATH'], PYTHONIOENCODING='utf-8',
               ORIGTRACE_OUT=os.path.join(a.work, 'ot'))
    o = os.path.join(odir, 'o_%s.jsonl' % a.name)
    p = os.path.join(out, 'p_%s.jsonl' % a.name)
    sdir = os.path.join(a.work, 'inj_%s' % a.name)
    os.makedirs(sdir, exist_ok=True)
    src = os.path.join(a.work, 'saves', save + '.DAT')
    shutil.copyfile(src, os.path.join(sdir, 'SAVE05.DAT'))
    exe = os.path.join(REPO, 'build3', 'farland.exe')
    if not a.no_port:
        gd = os.path.join(a.work, 'fs2c')
        shutil.copyfile(src, os.path.join(gd, 'SAVE', 'SAVE05.DAT'))
        penv = dict(env, FS2_TEST_ENDTURN='1')
        if kind == 'hub':
            penv['FS2_TEST_STOP_EP'] = stop
        else:
            penv['FS2_TEST_WIN'] = '1'
            penv['FS2_TEST_STOP_HUB'] = '1'
        subprocess.run([exe, gd, '--fs2', '--load', '5', '--autoplay', '--turbo', '--nodraw', '--trace', p, '--max-ms', '6000000'], env=penv,
                       timeout=900, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        print('port trace', p, os.path.getsize(p), flush=True)
    if not a.no_orig:
        cmd = [sys.executable, os.path.join(HERE, 'run_orig.py'), '--inst', str(a.inst), '--game', '2', '--save', os.path.join(sdir, 'SAVE05.DAT'),
               '--slot', '5', '--settle', '2', '--adv', str(a.adv), '--skip-waits', '--secs', str(a.secs), '--out', o]
        if kind == 'hub':
            cmd += ['--until', 'seg:' + stop, '--after-keys', 'F10 WAIT700 A+Y']
        else:
            cmd += ['--until', 'win:0', '--after-keys', 'F10 WAIT700 A+Y']
        cmd += os.environ.get('V21_ORIG_ARGS', '').split()      # e.g. "--shots-dir D" (with ORIG_SHOT_MODE7=D2 for the message boxes)
        r = subprocess.run(cmd, env=env, timeout=a.secs + 600)
        print('orig rc', r.returncode, flush=True)
    if os.path.exists(o) and os.path.exists(p):
        with open(os.path.join(out, 'd_%s.txt' % a.name), 'w', encoding='utf-8') as f:
            subprocess.run([sys.executable, os.path.join(HERE, 'diff.py'), o, p, '--turn-norm'], env=env, stdout=f)
        print('diff', os.path.join(out, 'd_%s.txt' % a.name))


if __name__ == '__main__':
    main()
