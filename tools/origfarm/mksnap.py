"""Snapshot maker: boot Win95 + game ONCE (the slow, unreliable way), then freeze it so every later run starts in ~2 s.

  python tools/origfarm/mksnap.py --game 1 --layout out/x/l1_SAVE30.DAT --steps out/x/l1_steps.json --name fs1-battle
  python tools/origfarm/mksnap.py --game 1 --title --name fs1-title           # title / save list, nothing loaded

--layout: a v15scen.py layout save (injected into the guest before the boot, loaded as slot 30); the battle is driven to the idle player
phase (script boxes answered), the command hook is installed, then DOSBox's save state + c.img are stored under out/origfarm/snaps/<name>/.
A boot that stops with "Windows protection error" (about every second one) is detected (the game never reaches the battle) and retried.
"""
import argparse
import json
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import farm                                     # noqa: E402
import guest                                    # noqa: E402
sys.path.insert(0, os.path.join(farm.REPO, 'tools', 'origtrace'))
import v13drive as V                            # noqa: E402
import v15drive as D                            # noqa: E402
from v13drive import park_tiles                 # noqa: E402


def drive_to_idle(inst, game, tmpout, timeout=150):
    """sampler-backed Orig: answer script boxes until the player phase is idle; returns the Orig or None"""
    V.MODEW = D.G[game]['modew']
    try:
        o = V.Orig(inst.tag, game, out=tmpout)
    except Exception as e:
        print('  attach failed:', e)
        return None
    t0 = time.time()
    while time.time() - t0 < timeout:
        s = o.last.get('s')
        if s and s['mode'] == 'script':
            o.keys('ENTER')
            time.sleep(1.2)
        elif o.idle():
            break
        else:
            time.sleep(0.5)
    if not o.wait_idle(40, 1.5):
        o.close()
        return None
    return o


def make(game, layout, steps, name, tag, tries, title=False, boot_wait=45, settle=0.0, conf=None):
    attempts = 0
    t_all = time.time()
    while attempts < tries:
        attempts += 1
        t0 = time.time()
        I = farm.Inst(tag, game, keep=True, inject_save=None if title else layout, conf_edits=dict(conf or {}))
        I.prepare()
        I.boot(boot_wait)
        I.launch_game()
        meta = dict(attempts=attempts)
        if title:
            d = I.snapshot(name)
            I.stop()
            return d
        I.load_slot(30)
        I.write_info()
        time.sleep(3)
        o = drive_to_idle(I, game, os.path.join(I.dir, 'idle.jsonl'))
        print('attempt %d: %s after %.0f s' % (attempts, 'idle' if o else 'FAILED (no battle)', time.time() - t0), flush=True)
        if not o:
            I.stop()
            continue
        sd = json.load(open(steps))
        miss = [k for k in sd[0]['base'] if not struct.unpack_from('<H', o.unit(int(k)), 0)[0]]
        if miss:        # V32: the game started its own battle instead of the injected layout (load key too early): party slots missing
            print('attempt %d: layout not loaded (party slots %s empty), retry' % (attempts, miss), flush=True)
            o.close()
            I.stop()
            continue
        o.hook_install()
        grid = D.Grid(o, game)
        base = {int(k): tuple(v) for k, v in sd[0]['base'].items()}
        park = park_tiles(o, grid, base, len(sd[0]['pool']))
        o.close()
        I.attach(modew=D.G[game]['modew'])
        clk = guest.find_clock(I.mem)
        meta.update(conf=conf or {}, park=park, clock=clk, pt=I.pt_cache(), layout=os.path.basename(layout), steps=os.path.basename(steps), boot_failures=attempts - 1,
                    build_seconds=round(time.time() - t_all, 1))
        time.sleep(1.0 + settle)       # idle guest time before the freeze (FS2: see docs/testing/origfarm.md, restore crash at guest 89.6 s)
        d = I.snapshot(name)
        m = json.load(open(os.path.join(d, 'snap.json')))
        m.update(meta)
        json.dump(m, open(os.path.join(d, 'snap.json'), 'w'))
        I.stop()
        print('snapshot', d, meta, flush=True)
        return d
    raise SystemExit('no working boot in %d tries' % tries)


def annotate(name, tag):
    """(re)compute the cached page tables + clock address of an existing snapshot"""
    I = farm.Inst.from_snapshot(tag, name)
    try:
        time.sleep(1.0)
        game = I.game
        assert I.attach(modew=D.G[game]['modew']), 'no game in the snapshot'
        p = os.path.join(farm.SNAPS, name, 'snap.json')
        m = json.load(open(p))
        m['pt'] = I.pt_cache()
        m['clock'] = guest.find_clock(I.mem)
        json.dump(m, open(p, 'w'))
        print('annotated', name, 'clock', m['clock'])
    finally:
        I.stop()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--game', type=int, default=1)
    ap.add_argument('--layout')
    ap.add_argument('--steps')
    ap.add_argument('--name', required=True)
    ap.add_argument('--title', action='store_true')
    ap.add_argument('--annotate', action='store_true', help='only recompute the cached page tables / clock of snapshot --name')
    ap.add_argument('--tag', type=int, default=farm.TAGBASE)
    ap.add_argument('--tries', type=int, default=5)
    ap.add_argument('--nocd', action='store_true', help='do not mount the music CD (FS2: a playing CD track cannot be restored, see the doc)')
    ap.add_argument('--settle', type=float, default=0.0, help='seconds of idle guest time before the freeze')
    a = ap.parse_args()
    if a.annotate:
        annotate(a.name, a.tag)
        return
    if not a.title and not (a.layout and a.steps):
        ap.error('--layout and --steps (or --title)')
    others = farm.foreign_dosbox()
    if others:
        print('note: foreign DOSBox processes running (not touched):', [p for p, _ in others])
    make(a.game, a.layout, a.steps, a.name, a.tag, a.tries, a.title, settle=a.settle, conf={'__nocd': 1} if a.nocd else None)


if __name__ == '__main__':
    main()
