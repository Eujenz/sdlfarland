"""V17 / V11: spell effect length, original vs port, and the WAV that gates it.

  python v17spellcmp.py out/v17/o14 out/v17/p14t.jsonl out/v17/l14_steps.json out/v17/o14.log
orig  = out/v17/o14.poll.jsonl (v17spell.py): host seconds from the first record with the spell wave buffer pointer (FS2 0x47010c) != 0 to the first
        later record with 0 (= the end gate 0x428b11 let the spell go; the buffer is created at the effect setup and released at the end).
        o14.jsonl (sampler, ~30 Hz) gives the busy window of the same step: first record to the last with ui != 0.
port  = the trace of `farland --load 30` with FARLAND_TEST_SEQ (v13port.py --trace): the step's first record with phase `act` to the last one (the port's act phase
        includes the post-action stage: damage numbers + 2 s wait, EXP; `post` column = the port constant, shown so that the windows can be compared).
Prints one row per step: spell, MAGIC.DAT sound number and its WAV length, the original's gated window, the port's."""
import json
import os
import re
import struct
import sys
import wave

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import fsroot  # noqa: E402


def wav_len(game, snd):
    f = os.path.join(fsroot.gamedata(), game, 'WAVE', 'MAGIC%02d.WAV' % snd)
    if snd <= 0 or not os.path.exists(f):
        return None
    w = wave.open(f)
    return w.getnframes() / w.getframerate()


def main():
    opref, ptrace, steps_f, olog = sys.argv[1:5]
    steps = json.load(open(steps_f))
    plans = {}
    for ln in open(olog):
        m = re.match(r'PLAN (\d+) (.*)', ln)
        if m:
            plans[int(m.group(1))] = json.loads(m.group(2))
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
    # original poll
    win, cur = {}, None
    for ln in open(opref + '.poll.jsonl'):
        r = json.loads(ln)
        if r['buf'] and cur is None and r['step']:
            cur = (r['step'], r['t'])
        elif not r['buf'] and cur is not None:
            win.setdefault(cur[0], round(r['t'] - cur[1], 3))
            cur = None
    # original busy window per step
    orecs = {}
    for ln in open(opref + '.jsonl'):
        try:
            d = json.loads(ln)
        except Exception:
            continue
        if d.get('step'):
            orecs.setdefault(d['step'], []).append(d)
    # port: renumber like v13port (n-th plan in step order)
    order = sorted(plans)
    precs = {}
    for ln in open(ptrace):
        d = json.loads(ln)
        s = d.get('step')
        if s:
            precs.setdefault(s, []).append(d)
    def cast_span(recs, slot, scale):
        """caster pose span: first record whose caster anim is CASTnA / CASTnB to the first later record without CAST (seconds)"""
        t0 = t1 = None
        for r in recs:
            for u in r.get('units', []):
                if u.get('slot') == slot:
                    cast = 'CAST' in str(u.get('aname', ''))
                    if cast and t0 is None:
                        t0 = r['t']
                    elif not cast and t0 is not None and t1 is None:
                        t1 = r['t']
        return None if t0 is None or t1 is None else (t1 - t0) * scale

    def total_span(recs, slot, port):
        """first caster CAST record to the end of the action, seconds.  Port: last record with phase act.  Original: the first idle record (ui 0, mode battle)
        after the last busy one (ui != 0 or mode not `battle`; the sampler cannot read the guest during the EXP screen, mode 7, so it writes no records there)"""
        t0 = t1 = None
        busy_last = None
        for k, r in enumerate(recs):
            if t0 is None:
                if any(u.get('slot') == slot and 'CAST' in str(u.get('aname', '')) for u in r.get('units', [])):
                    t0 = r['t']
            elif port:
                if r.get('phase') == 'act':
                    t1 = r['t']
            elif r.get('ui', 0) != 0 or r.get('mode') != 'battle':
                busy_last = k
        if not port and busy_last is not None:
            nxt = recs[busy_last + 1] if busy_last + 1 < len(recs) else recs[busy_last]
            t1 = nxt['t']
        return None if t0 is None or t1 is None else (t1 - t0) * 0.001

    print('step spell snd  wav_s | orig: gated window, caster CAST pose span | port: CAST pose span | port - orig pose span | gate would add | total act->idle orig / port')
    for i, n in enumerate(order, 1):
        st = steps[n - 1]
        sid = st['id']
        snd = SND.get(sid, 0)
        wl = wav_len('FS2', snd)
        actor = plans[n]['actor']
        oc = cast_span(orecs.get(n, []), actor, 0.001)   # sampler t is ms
        pc = cast_span(precs.get(i, []), actor, 0.001)
        d = None if oc is None or pc is None else pc - oc
        ot, pt = total_span(orecs.get(n, []), actor, False), total_span(precs.get(i, []), actor, True)
        print('%4d %5d %3s %5s | %8s %8s | %8s | %8s | %s | %s / %s' % (n, sid, snd, '-' if wl is None else '%.2f' % wl, win.get(n, '-'),
                                                           '-' if oc is None else '%.2f' % oc, '-' if pc is None else '%.2f' % pc,
                                                           '-' if d is None else '%+.2f' % d,
                                                           '-' if (wl is None or pc is None) else ('%.2f s' % (wl - pc) if wl > pc else 'no'),
                                                           '-' if ot is None else '%.2f' % ot, '-' if pt is None else '%.2f' % pt))


SND = {}
if __name__ == '__main__':
    d = open(os.path.join(fsroot.gamedata(), 'FS2', 'DATA', 'MAGIC.DAT'), 'rb').read()
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
    import szdd
    try:
        d = szdd.decompress(d)
    except Exception:
        pass
    for k in range(len(d) // 0x40):
        SND[k] = struct.unpack_from('<h', d, k * 0x40 + 0x2e)[0]
    main()
