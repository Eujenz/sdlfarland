"""Drive a running original instance (started with serve.py) with keys and take C+F5 captures.

  python otkeys.py --inst 61 --out DIR "ENTER WAIT500 SHOT:name F2 WAIT800 SHOT:roster"

Tokens as hd.Desktop.keys, plus SHOT:<name> (C+F5 capture, copied to DIR/<name>.png) and WAIT<ms>."""
import argparse
import json
import os
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hd  # noqa: E402
import inst as instmod  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('seq')
    a = ap.parse_args()
    d = os.path.join(instmod.OUT, 'inst%d' % a.inst)
    info = json.load(open(os.path.join(d, 'inst.json')))
    desk = hd.Desktop('i%d' % a.inst)
    desk.attach(info['pid'])
    cap = os.path.join(d, 'capture')
    os.makedirs(a.out, exist_ok=True)
    for t in a.seq.split():
        if t.startswith('SHOT:'):
            before = set(os.listdir(cap))
            desk.key('C+F5')
            time.sleep(1.0)
            new = sorted(set(os.listdir(cap)) - before)
            if new:
                shutil.copyfile(os.path.join(cap, new[-1]), os.path.join(a.out, t[5:] + '.png'))
                print('shot', t[5:])
            else:
                print('NO SHOT', t[5:])
        elif t.startswith('WAIT'):
            time.sleep(int(t[4:]) / 1000.0)
        else:
            desk.key(t)
            time.sleep(0.2)


if __name__ == '__main__':
    main()
