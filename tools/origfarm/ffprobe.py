"""V35 part C: how fast does the guest clock run with fast forward under different DOSBox settings, idle and during one effect?

  python tools/origfarm/ffprobe.py <cycles> [key=value ...]      e.g. "fixed 430000"   or   "max 105%" core=normal

Restores the FS1 battle snapshot (idle, caster not selected), then prints guest-ms per host second with fast forward off and on over 2 s each; then fires FS1 c31 from its
level-2 state (built under the same settings if missing) with fast forward on and prints the window (guest ms) and the host time it took."""
import json
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..', 'origtrace'))
import farm                                  # noqa: E402
import v15drive                              # noqa: E402


def cpu_s(pid):
    import subprocess
    out = subprocess.run(['powershell', '-NoProfile', '-Command', '(Get-Process -Id %d).TotalProcessorTime.TotalSeconds' % pid], capture_output=True, text=True).stdout.strip()
    return float(out or 0)


def rate(I, clk, secs=2.0):
    c0, g0, t0 = cpu_s(I.pid), I.mem.phys_u32(clk), time.time()
    time.sleep(secs)
    g1, t1, c1 = I.mem.phys_u32(clk), time.time(), cpu_s(I.pid)
    print('   (DOSBox cpu %.2f cores)' % ((c1 - c0) / (t1 - t0)))
    return ((g1 - g0) & 0xffffffff) / (t1 - t0)


def main():
    conf = {'cycles': sys.argv[1]}
    for kv in sys.argv[2:]:
        conf[kv.split('=')[0]] = kv.split('=', 1)[1]
    I = farm.Inst.from_snapshot(960, 'fs1-battle', conf_edits=conf)
    try:
        snap = json.load(open(os.path.join(farm.SNAPS, 'fs1-battle', 'snap.json')))
        I.attach(writable=True, cache=snap.get('pt'), modew=v15drive.G[1]['modew'])
        clk = snap['clock']
        time.sleep(1.0)
        print('conf', conf)
        print('idle, FF off : %.0f guest ms per host s' % rate(I, clk))
        I.fast(True)
        time.sleep(0.5)
        print('idle, FF on  : %.0f guest ms per host s' % rate(I, clk))
        I.fast(False)
    finally:
        I.stop()


if __name__ == '__main__':
    main()
