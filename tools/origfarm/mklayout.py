"""Build the two test layouts the V28 / V29 effect steps use (port-written battle saves -> v15scen.py), into out/origfarm/lay/.

  python tools/origfarm/mklayout.py [--exe build3/farland.exe]

FS1 = event 15 (9 party members), FS2 = event 14 (7 members); the port runs headless (SDL_VIDEODRIVER=offscreen, --max-ms) and stops at the
first battle (`FARLAND_STOP_AT_BATTLE=1`).  Writes l1_SAVE30.DAT / l1_steps.json / l2_SAVE30.DAT / l2_steps.json.
"""
import argparse
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import farm  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--exe', default=os.path.join(farm.REPO, 'build3', 'farland.exe'))
    a = ap.parse_args()
    lay = os.path.join(farm.OUT, 'lay')
    base = os.path.join(farm.BASE, 'extracted', 'TGL')
    env = dict(os.environ, SDL_VIDEODRIVER='offscreen', SDL_AUDIODRIVER='dummy', FARLAND_STOP_AT_BATTLE='1')
    env['PATH'] = 'C:/msys64/ucrt64/bin;' + env['PATH']
    for g, data, extra in ((1, 'FS', ['--event', '15']), (2, 'FS2', ['--fs2', '--event', '14'])):
        sv = os.path.join(lay, 'sv%d' % g)
        os.makedirs(sv, exist_ok=True)
        env['FARLAND_SAVE_DIR'] = sv
        subprocess.run([a.exe, os.path.join(base, data)] + extra + ['--autoplay', '--autobattle', '--turbo', '--nodraw', '--max-ms', '1800000'],
                       env=env, capture_output=True, timeout=900)
        subprocess.run([sys.executable, os.path.join(farm.REPO, 'tools', 'origtrace', 'v15scen.py'), str(g), os.path.join(sv, 'SAVE30.DAT'),
                        os.path.join(lay, 'l%d' % g)], check=True)


if __name__ == '__main__':
    main()
