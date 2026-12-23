"""Put the ORIGINAL on a list of map backgrounds (LOAD_MAP N from an injected script), log its animation state words and capture frames.

  python bgstage.py --game 2 --stages 54,69,16,52 --out out/bg2 [--inst 51] [--probe 54=0x46ed40:4,...] [--shots 4] [--window 6]

A key press (the Ctrl+F5 capture) skips the WAIT it lands in, so the hold is a chain of 1.5 s WAITs.
Builds the injection (the port writes SAVE30.DAT of the start of FS1 event 1 / FS2 event 13; the event file gets a tail that runs
`CLEAR_SCENE; LOAD_MAP n; FADE_IN 8; WAIT_FX; WAIT hold; FADE_OUT 8; WAIT_FX` per stage), boots a private DOSBox instance on a hidden desktop
(fresh c.img copy), loads slot 30, then for every stage: waits until the map variable (FS1 0x45cfb8, FS2 0x46f188) shows it, logs every change of
the probe words for --window seconds (no capture, the guest runs at full speed), then takes --shots Ctrl+F5 captures 2.5 s apart (each stalls
the guest ~1 s) with the probe values read at the moment of the capture.  Output: <out>/o_<stage>_<k>.png, <out>/probe_<stage>.jsonl,
<out>/shots.json.  Evidence stays in out/ (git-ignored); nothing is written outside <out> and the private instance directory."""
import argparse
import json
import os
import shutil
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import inst as instmod          # noqa: E402
from guestmem import GuestMem   # noqa: E402

BASE = instmod.BASE
MAPVAR = {1: 0x45cfb8, 2: 0x46f188}
MODEVAR = {1: 0x45de6c, 2: 0x47020c}

# per game / stage: name=addr:size words worth logging (docs/engine/battle.md "Map background animations")
PROBES = {
    (2, 54): 'gx=0x46ed40:4,gy=0x46ed44:4,rx=0x46ed50:4,ry=0x46ed54:4,f=0x46f13c:4',
    (2, 69): 'o0=0x46f13c:4,o1=0x46f140:4,o2=0x46f144:4',
    (2, 16): 'f=0x46f13c:4',
    (2, 52): 'rot=0x46f0d0:4',
    (2, 35): 'c=0x46f168:4,bx=0x46ed40:4',
    (1, 23): 'f0=0x45ccfe:2,f1=0x45cd06:2,f2=0x45cd0e:2',
    (1, 30): 'a=0x45d014:4,b=0x45d018:4',
    (1, 19): 'pal=0x45cc9c:4',
    (1, 16): 'rot=0x45cca0:4',
}


def num(v):
    return bytes([v]) if 0 <= v < 0x80 else b'\x80' + struct.pack('<i', v)


def op(o, *a):
    return b'\xff' + bytes([o]) + b''.join(num(x) for x in a)


def spawn_ops(spawn):
    """'name,id,x,y,anim[;name,id,x,y,anim...]' -> per entry SPAWN_SPRITE (0x13) + ANIM (0x08, looping, flip 0) [+ WAIT 100 between entries, so looping
    anims start in different phases], then SCROLL_UNIT (0x0d) on the first: objects (id 1000..3999) on the map"""
    out, first = b'', None
    for ent in spawn.split(';'):
        name, uid, x, y, anim = ent.split(',')
        uid = int(uid)
        first = uid if first is None else first
        an = anim if anim.startswith('*') else '*' + anim
        out += (op(0x13) + name.encode('latin-1') + bytes([0]) + num(uid) + num(int(x)) + num(int(y)) + op(0x08, uid) +
                an.encode('latin-1') + bytes([0]) + num(0))
        if ';' in spawn:
            out += op(0x01, 100)
    return out + op(0x0D, first)


def build(game, outdir, stages, hold_ms, pre_ms, exe, spawn='', noexit=False):
    os.makedirs(outdir, exist_ok=True)
    gd = os.path.join(BASE, 'gamedata', 'FS2' if game == 2 else 'FS')
    ev = 13 if game == 2 else 1
    env = dict(os.environ, SDL_VIDEODRIVER='offscreen', FARLAND_SAVE_DIR=os.path.abspath(outdir),
               PATH='C:/msys64/ucrt64/bin;' + os.environ['PATH'])
    cmd = [exe, gd] + (['--fs2'] if game == 2 else []) + ['--event', str(ev), '--save-at-start', '30', '--max-ms', '5000']
    subprocess.run(cmd, env=env, timeout=90, check=True)
    name = 'event13.dat' if game == 2 else 'EVENT01.DAT'
    d = bytearray(open(os.path.join(gd, 'DATA', name), 'rb').read())
    p, labels = 0, {}
    while d[p] != 0xFF:
        e = d.index(0, p)
        labels[bytes(d[p:e]).decode('latin-1').lower()] = e + 1
        p = e + 5
    tail = op(0x01, pre_ms)
    for s in stages:
        tail += op(0x23) + op(0x0A, s) + (spawn_ops(spawn) if spawn else b'') + op(0x02, 8) + op(0x09)
        if noexit and s == stages[-1]:
            continue                                  # leave the script: the game returns to its field mode (not the script mode 4) on this map
        tail += op(0x01, 1500) * (hold_ms // 1500) + op(0x03, 8) + op(0x09)
    tail += b'\xff\xff'
    start = len(d)
    d += tail
    for lab in ('begin', 'restart'):
        if lab in labels:
            struct.pack_into('<I', d, labels[lab], start)
    open(os.path.join(outdir, name), 'wb').write(d)


def parse_probe(s):
    r = {}
    for e in [x for x in s.split(',') if x]:
        n, rest = e.split('=')
        ad, sz = rest.split(':')
        r[n] = (int(ad, 0), int(sz))
    return r


def rd(m, words):
    return {k: (m.u16(ad) if sz == 2 else m.u32(ad)) for k, (ad, sz) in words.items()}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--game', type=int, required=True)
    ap.add_argument('--stages', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--inst', type=int, default=51)
    ap.add_argument('--probe', default='', help='stage=name=addr:size[,..] overrides (repeat with ;)')
    ap.add_argument('--spawn', default='', help='name,id,x,y,anim[;...]: place objects (id 1000..3999) on every stage, camera on the first')
    ap.add_argument('--noexit', action='store_true', help='the last stage ends the script after FADE_IN (no hold / FADE_OUT): the scene then runs in the field mode')
    ap.add_argument('--shots', type=int, default=4)
    ap.add_argument('--window', type=float, default=6)
    ap.add_argument('--exe', default=os.path.join(HERE, '..', '..', 'build3', 'farland.exe'))
    a = ap.parse_args()
    stages = [int(x) for x in a.stages.split(',')]
    probes = {s: parse_probe(PROBES.get((a.game, s), '')) for s in stages}
    for ov in [x for x in a.probe.split(';') if x]:
        s, rest = ov.split('=', 1)
        probes[int(s)] = parse_probe(rest)
    per = 3 + a.window + a.shots * 3.5 + 12
    out = os.path.abspath(a.out)
    os.makedirs(out, exist_ok=True)
    injdir = os.path.join(out, 'inj')
    build(a.game, injdir, stages, int(per * 1000), 30000, os.path.abspath(a.exe), a.spawn, a.noexit)
    I = instmod.Instance(a.inst, game=a.game, inject_dir=injdir)
    I.prepare()
    shots = []
    try:
        I.boot()
        I.launch_game()
        I.load_slot(30)
        time.sleep(8)
        m = GuestMem(I.pid)
        for _ in range(10):
            if m.locate(instmod.EXE[a.game]):
                break
            time.sleep(2)
        else:
            raise SystemExit('locate failed')
        mv = (MAPVAR[a.game], 4)
        pending = list(stages)
        t_limit = time.perf_counter() + 120 + per * len(stages)
        seen = open(os.path.join(out, 'maps.jsonl'), 'w')
        lastmap, t00 = None, time.perf_counter()
        while pending and time.perf_counter() < t_limit:
            try:
                cur = m.u32(mv[0])
            except Exception:
                cur = None
            if cur != lastmap:
                seen.write(json.dumps({'t': round(time.perf_counter() - t00, 2), 'map': cur}) + chr(10))
                seen.flush()
                lastmap = cur
            if cur not in pending:
                time.sleep(0.05)
                continue
            s = cur
            pending.remove(s)
            words = dict(probes[s])
            words['map'] = mv
            words['mode'] = (MODEVAR[a.game], 2)
            t_stage = time.perf_counter()
            time.sleep(3)                             # FADE_IN 8 = ~1 s, then settle
            f = open(os.path.join(out, 'probe_%d.jsonl' % s), 'w')
            last, t0 = None, time.perf_counter()
            while time.perf_counter() - t0 < a.window:
                try:
                    rec = rd(m, words)
                except Exception:
                    time.sleep(0.003)
                    continue
                if rec != last:
                    rec['t'] = round(time.perf_counter() - t0, 4)
                    f.write(json.dumps(rec) + chr(10))
                    last = {k: v for k, v in rec.items() if k != 't'}
            f.close()
            for k in range(a.shots):
                tq = time.perf_counter()
                try:
                    now_map = m.u32(mv[0])
                except Exception:
                    now_map = None
                if now_map != s:
                    break
                p = I.shot()
                try:
                    rec = rd(m, words)
                except Exception:
                    rec = {}
                if p and rec.get('map') == s:
                    dst = os.path.join(out, 'o_%d_%d.png' % (s, k))
                    shutil.copyfile(p, dst)
                    shots.append({'stage': s, 'k': k, 'file': os.path.basename(dst), 'tq': round(tq - t_stage, 2), 'state': rec})
                time.sleep(2.5)
            print('stage', s, 'done', file=sys.stderr)
        print('left unseen:', pending, file=sys.stderr)
        json.dump(shots, open(os.path.join(out, 'shots.json'), 'w'), indent=1)
    finally:
        I.stop()
        shutil.rmtree(injdir, ignore_errors=True)


if __name__ == '__main__':
    main()
