"""V37: weapon steps on the FS1 t1 layout (out/origfarm/lay/t1_steps.json -> w1_steps.json): every party slot attacks the dummy
(pool slot 0) at distance 1 and 2, one RNG triple per step.  Record / replay with tools/dlcap/dlbatch.py --steps-file w1_steps.json.

  python tools/origfarm/mkw1.py"""
import json
import os
import random

LAY = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'out', 'origfarm', 'lay')


def main():
    t = json.load(open(os.path.join(LAY, 't1_steps.json')))
    base = t[0]
    random.seed(37)
    out = []
    for ai in sorted(int(k) for k in base['base']):
        for td in (1, 2):
            st = {k: base[k] for k in ('pool', 'pool_mgr', 'base')}
            st.update(name='w%d-d%d' % (ai, td), actor=ai, actor_id=None, kind='w', id=0, tkind='dummy', tdist=td, sets=[],
                      rng=[random.randint(1, 30000) for _ in range(3)])
            out.append(st)
    json.dump(out, open(os.path.join(LAY, 'w1_steps.json'), 'w'))
    print(len(out), 'steps')


if __name__ == '__main__':
    main()
