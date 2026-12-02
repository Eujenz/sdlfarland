"""Cadence of one logged word of a bgstage.py probe file: the intervals between the changes of a field.

  python bgcadence.py probe_54.jsonl gx [--min 0]
Prints count, mean / median / min / max of the change intervals in ms (guest time ~ host time)."""
import argparse
import json
import statistics


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('file')
    ap.add_argument('field')
    ap.add_argument('--skip', type=int, default=1, help='ignore the first N changes')
    a = ap.parse_args()
    rows = [json.loads(line) for line in open(a.file)]
    ts, last = [], None
    for r in rows:
        v = r.get(a.field)
        if last is not None and v != last:
            ts.append(r['t'])
        last = v
    ts = ts[a.skip:]
    d = [round((y - x) * 1000, 1) for x, y in zip(ts, ts[1:])]
    if not d:
        print('no changes')
        return
    print('changes %d  interval ms: mean %.1f median %.1f min %.1f max %.1f' % (len(d), sum(d) / len(d), statistics.median(d), min(d), max(d)))


if __name__ == '__main__':
    main()
