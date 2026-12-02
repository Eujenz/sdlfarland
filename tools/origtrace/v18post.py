"""V18: time spent AFTER the effect (effect end -> turn handed back), original vs port, split into the phases both sides expose.

  python v18post.py <orig prefix (o.poll.jsonl, o.log)> <port log with FXT STAGE lines (FARLAND_FXTRACE=1 v13port.py run)> <steps.json> <only,list>

orig (v18poll.py): release = spell wave buffer -> 0 (the end gate), rs = result state word (0x45099c / FS2 0x4628f4): rs0 .. rs8, `m7` = battle mode 7 (the 4 s modal
  wait after the EXP meter), end = last change (rs 10).  `pre` = release -> rs8 (digits + the 1 s wait), `meter` = rs8 -> mode 7, `modal` = mode 7 span.
port: STAGE 4 -> 5 (POST_ACTION_MS wait), 5 -> 7 (EXP meter), 7 -> 6 (modal).  Steps without an EXP gain skip stages 5 / 7."""
import json
import re
import sys


def main():
    opref, plog, steps_f, only = sys.argv[1:5]
    steps = json.load(open(steps_f))
    only = [int(x) for x in only.split(',')]
    poll = {}
    for ln in open(opref + '.poll.jsonl'):
        r = json.loads(ln)
        poll.setdefault(r['step'], []).append(r)
    # port: group STAGE lines per action (a STAGE 3 line starts one)
    acts = []
    for ln in open(plog):
        m = re.match(r'FXT \d+ 0 STAGE (\d+) abs (\d+)', ln)
        if m:
            st, t = int(m.group(1)), int(m.group(2))
            if st == 0 or not acts:
                acts.append({})
            acts[-1].setdefault(st, t)
    print('%-12s | effect: %5s %5s %6s | orig: %5s %5s %5s %6s | port: %5s %5s %5s %6s | d_total' % ('step', 'orig', 'port', 'd', 'pre', 'meter', 'modal', 'total', 'pre', 'meter', 'modal', 'total'))
    for n, a in zip(sorted(only), acts):
        pr = poll.get(n, [])
        rel = next((r['t'] for i, r in enumerate(pr) if i and not r['buf'] and pr[i - 1]['buf']), None)
        if rel is None:
            rel = next((r['t'] for r in pr if r['rs'] == 0 and r['t'] > pr[0]['t'] + 1.5), None)
        rs8 = next((r['t'] for r in pr if rel and r['t'] > rel and r['rs'] == 8), None)
        m7 = next((r['t'] for r in pr if rel and r['t'] > rel and r['mode'] == 7), None)
        m7e = next((r['t'] for r in pr if m7 and r['t'] > m7 and r['mode'] != 7), None)
        end = pr[-1]['t']
        b0 = next((r['t'] for r in pr if r['buf']), None)
        oeff = rel - b0 if rel and b0 else None
        peff = (a[4] - a[3]) / 1000.0 if 3 in a and 4 in a else None
        o = [rs8 - rel if rs8 else None, (m7 - rs8) if m7 and rs8 else None, (m7e - m7) if m7e and m7 else None, end - rel if rel else None]
        p4, p5, p7, p6 = a.get(4), a.get(5), a.get(7), a.get(6)
        if p6 is None:
            p6 = max(a.values())
        pp = [(p5 - p4) / 1000.0 if p5 else None, (p7 - p5) / 1000.0 if p7 and p5 else None, (p6 - p7) / 1000.0 if p7 else None, (p6 - p4) / 1000.0 if p4 else None]
        f = lambda x: '%5.2f' % x if x is not None else '    -'
        d = pp[3] - o[3] if pp[3] is not None and o[3] is not None else None
        print('%-12s | effect: %s %s %s | orig: %s %s %s %s | port: %s %s %s %s | %s' % ('%d %s' % (n, steps[n - 1]['name']), f(oeff), f(peff), ('%+5.2f' % (peff - oeff)) if oeff and peff else '    -', f(o[0]), f(o[1]), f(o[2]), f(o[3]),
                                                                       f(pp[0]), f(pp[1]), f(pp[2]), f(pp[3]), ('%+.2f' % d) if d is not None else '-'))


if __name__ == '__main__':
    main()
