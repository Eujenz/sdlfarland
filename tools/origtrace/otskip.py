"""Click through dialogue of a running instance: hold Ctrl (fast text) and press Enter every few seconds, taking a capture
every N rounds, until stopped.  python otskip.py --inst 62 --out DIR --rounds 30 --every 5 --gap 4"""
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
    ap.add_argument('--rounds', type=int, default=30)
    ap.add_argument('--every', type=int, default=5)
    ap.add_argument('--gap', type=float, default=4.0)
    a = ap.parse_args()
    d = os.path.join(instmod.OUT, 'inst%d' % a.inst)
    info = json.load(open(os.path.join(d, 'inst.json')))
    desk = hd.Desktop('i%d' % a.inst)
    desk.attach(info['pid'])
    cap = os.path.join(d, 'capture')
    os.makedirs(a.out, exist_ok=True)
    desk.hold('CTRL')
    try:
        for r in range(a.rounds):
            desk.key('ENTER')
            time.sleep(a.gap)
            if r % a.every == a.every - 1:
                desk.release('CTRL')
                before = set(os.listdir(cap))
                desk.key('C+F5')
                time.sleep(1.0)
                new = sorted(set(os.listdir(cap)) - before)
                if new:
                    shutil.copyfile(os.path.join(cap, new[-1]), os.path.join(a.out, 'skip%02d.png' % r))
                desk.hold('CTRL')
    finally:
        desk.release('CTRL')


if __name__ == '__main__':
    main()
