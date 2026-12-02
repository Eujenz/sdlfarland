"""V15: append extra probe steps to a v15scen steps file (same layout / injected save): copies of existing steps with another placement / sets.

  python v15extra.py <steps.json> <out steps.json> name=copy_of[:set1,set2,...] ...

`name=copy_of:C:hp=5` copies step `copy_of` under a new name and RNG triple and appends the sets (set syntax of v15scen.py).  Used for follow-up
questions (e.g. why spell 26 gave 0 EXP in the first run)."""
import json
import sys


def main():
    steps = json.load(open(sys.argv[1]))
    byname = {s['name']: s for s in steps}
    rx, ry, rz = 4321, 8765, 2109
    for spec in sys.argv[3:]:
        name, rest = spec.split('=', 1)
        src, _, sets = rest.partition(':')
        st = dict(byname[src])
        st['name'] = name
        st['sets'] = list(st['sets']) + [x for x in sets.split(',') if x]
        rx, ry, rz = (rx * 7 + 101) % 30000 + 5, (ry * 11 + 203) % 30000 + 7, (rz * 13 + 307) % 30000 + 9
        st['rng'] = [rx, ry, rz]
        steps.append(st)
    json.dump(steps, open(sys.argv[2], 'w'), indent=1)
    print(len(steps), 'steps')


if __name__ == '__main__':
    main()
