"""V23 item 3 / V5: measure the weapon crit and dodge odds in the ORIGINAL by many single attacks with random RNG pokes.

  python v23odds.py --inst 182 --game 1 --steps out/v23/fs1_steps.json --out out/v23/odds1 --cfg behind_a:80 frozen_a:80 front_d:80

Layout = v3scen.py's (step 1 = the first party unit's weapon attack on an adjacent dummy).  Per trial: restore every unit, poke the target's facing /
state and the AGR bonus words (+0x54) of both sides so that A / D has a wanted size, poke a random RNG triple, ENTER the attack, wait for idle, classify by
the target's HP change: 0 = dodged ("miss"), the smaller non-zero value = plain hit, the larger = critical hit (damage x (1.8 / 1.0), docs/battle.md 7.1).
The expected chance is computed from the guest's own words (unit AGR words + equipment ITEM +0x22) with the formula of 0x4074f4:
  p = max(base, 1) x (3 disabled | 2 same facing | 1.5 side | 1 front) (integer), chance = max(1, p * A / D) (%), success = rand(100) < chance.
Output: <out>.jsonl (one record per trial) and a summary line per configuration.  Configs are name:N with name in CFG."""
import argparse
import json
import os
import random
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from v3lib import Orig  # noqa: E402
from v3drive import wait_ui  # noqa: E402

FACING_FRONT = 3   # the attacker stands at -y of the target, faces +y (facing 0); the target faces -y (3) = front, 0 = same facing = behind
CFG = {
    # name: (target facing, target state, A-heavy (True: attacker AGR large, target small) / D-heavy (False), wanted ratio A/D or D/A)
    'front_a': (3, 0, True, 6.0), 'behind_a': (0, 0, True, 4.0), 'side_a': (1, 0, True, 4.0), 'frozen_a': (3, 5, True, 4.0),
    'front_d': (3, 0, False, 4.0), 'behind_d': (0, 0, False, 4.0), 'side_d': (1, 0, False, 4.0),
}


def item_agr(o, tbl, idx):
    return struct.unpack('<h', o.m.read(tbl + idx * 0x38 + 0x22, 2))[0]


def agr_total(o, tbl, slot, bonus=None):
    b = o.unit(slot)
    base = struct.unpack_from('<h', b, 0x36)[0]
    bon = struct.unpack_from('<h', b, 0x54)[0] if bonus is None else bonus
    eq = struct.unpack_from('<4H', b, 0x14)
    return base + bon + sum(item_agr(o, tbl, e) for e in eq)


def expected(att_f, def_f, state, A, D, base=3):
    p = max(base, 1)
    if state in (1, 3, 4, 5, 8):
        p *= 3
    elif att_f == def_f:
        p *= 2
    elif att_f != (def_f ^ 3):
        p += p // 2
    return max(1, int(p * A / D)) if p * A >= 0 else 1


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, default=182)
    ap.add_argument('--game', type=int, default=1)
    ap.add_argument('--steps', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--step', type=int, default=1)
    ap.add_argument('--seed', type=int, default=23)
    ap.add_argument('--cfg', nargs='+', required=True)
    a = ap.parse_args()
    st = json.load(open(a.steps))[a.step - 1]
    rnd = random.Random(a.seed)
    o = Orig(a.inst, a.game, out=a.out + '.trace.jsonl')
    tbl = o.m.u32(0x462de0 if a.game == 1 else 0x476a9c)
    out = open(a.out + '.jsonl', 'a')
    ai, ti = st['actor'], st['tslot']
    # the first battle idle: the loaded save runs its script up to the battle (ENTER through the pages)
    for _ in range(40):
        s = o.last.get('s')
        if s and s['mode'] == 'script':
            o.keys('ENTER')
            time.sleep(1.2)
        elif o.idle():
            break
        else:
            time.sleep(0.5)
    if not o.wait_idle(40, 1.5):
        print('battle never became idle')
        return
    for spec in a.cfg:
        name, n = spec.split(':')
        n = int(n)
        face_t, state_t, a_heavy, ratio = CFG[name]
        summary = dict(miss=0, plain=0, crit=0, bad=0, exp_crit=None, exp_dodge=None)
        sums = [0.0, 0.0]
        done = 0
        for trial in range(n):
            if not o.wait_idle(60, 1.5):
                print('not idle, abort')
                break
            o.restore()
            time.sleep(0.2)
            # AGR bonus words so that the wanted ratio holds: A_total / D_total = ratio (A-heavy) or D_total / A_total = ratio (D-heavy)
            A0 = agr_total(o, tbl, ai, 0)
            D0 = agr_total(o, tbl, ti, 0)
            if a_heavy:
                D_t = max(D0, 8)
                A_t = int(round(ratio * D_t))
            else:
                A_t = max(A0, 8)
                D_t = int(round(ratio * A_t))
            bonus_a, bonus_t = A_t - A0, D_t - D0
            o.uw(ai, 0x54, bonus_a)
            o.uw(ti, 0x54, bonus_t)
            o.uw(ti, 0x06, face_t, '<H')
            o.uw(ti, 0x10, state_t, '<H')
            o.uw(ti, 0x24, 3000)
            o.uw(ti, 0x26, 3000)
            time.sleep(0.3)
            A, D = agr_total(o, tbl, ai), agr_total(o, tbl, ti)
            pre = o.snap()
            rng = (rnd.randrange(1, 30268), rnd.randrange(1, 30306), rnd.randrange(1, 30322))
            o.step = 1
            o.cursor(st['ax'], st['ay'])
            o.keys('ENTER')
            wait_ui(o, 1)
            if o.ui() != 1:
                o.keys('ESC')
                continue
            o.cursor(st['tx'], st['ty'])
            o.rng_set(*rng)
            o.keys('ENTER')
            time.sleep(1.5)
            o.wait_idle(60, 2.0)
            post = o.snap()
            o.step = 0
            af = struct.unpack_from('<H', o.unit(ai), 0x06)[0]
            tf = struct.unpack_from('<H', o.unit(ti), 0x06)[0]
            dhp = pre[ti][1] - post[ti][1] if ti in pre and ti in post else None
            rec = dict(cfg=name, trial=trial, A=A, D=D, af=af, tf=tf, state=state_t, dhp=dhp, rng=rng)
            out.write(json.dumps(rec) + '\n')
            out.flush()
            done += 1
            # classification: collect dhp values later (the plain damage is the smallest non-zero value, the crit the next cluster)
            ec = expected(af, tf, state_t, A, D)
            ed = 0 if state_t in (1, 3, 4, 5, 8) else expected(af, tf, 0, D, A)
            sums[0] += min(ec, 100)
            sums[1] += min(ed, 100)
        print(name, 'done', done, 'expected crit %.1f%% dodge %.1f%% (mean over trials)' % (sums[0] / max(done, 1), sums[1] / max(done, 1)))
        sys.stdout.flush()
    o.close()


if __name__ == '__main__':
    main()
