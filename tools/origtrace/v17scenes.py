"""V17: per-scene lengths from a v14scene.py --chain log (original) -> table of scene-engine time vs host time.

  python v17scenes.py out/v17/all.jsonl
One scene = records with mode 8 that share the engine-clock origin `eng` (0x476034, reset at every STAFF_ROLL init).
  host      = host seconds from the first mode-8 record of the scene to the first later record with mode != 8
  engine    = scene-engine time (timeGetTime of the handler's last call minus `eng`) in the last mode-8 record = the scene length in the
              clock the exe's own timers use (disk loads inside the scene are part of it, the load before the first handler call is not)
  load      = engine time at the first record (the engine init -> first handler call: the picture-load pause of the guest's emulated disk)
The state column lists handler-state changes with their engine time (state 0x47711c)."""
import json
import sys


def main():
    recs = [json.loads(ln) for ln in open(sys.argv[1])]
    scenes, cur = [], None
    for i, r in enumerate(recs):
        if r['mode'] == 8 and r['eng']:
            if cur is None or r['eng'] != cur['eng']:
                cur = dict(eng=r['eng'], grp=r['grp'], t0=r['t'], recs=[], tend=None)
                scenes.append(cur)
            cur['recs'].append(r)
        elif cur is not None and cur['tend'] is None:
            cur['tend'] = r['t']
    for s in scenes:
        rs = s['recs']
        tg = [(r['base'] + r['el'] - r['eng']) & 0xFFFFFFFF for r in rs]
        tg = [x if x < 10**7 else None for x in tg]
        good = [x for x in tg if x is not None]
        host = (s['tend'] if s['tend'] else rs[-1]['t']) - s['t0']
        sts, prev = [], None
        for r, x in zip(rs, tg):
            if r['st'] != prev:
                sts.append('%s@%s' % (r['st'], x))
                prev = r['st']
        print('grp %2d host %8.3f s  engine %8s ms  first-call %6s ms  states %s' % (
            s['grp'], host, good[-1] if good else '?', good[0] if good else '?', ' '.join(sts)))


if __name__ == '__main__':
    main()
