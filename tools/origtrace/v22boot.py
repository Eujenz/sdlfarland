"""V22: boot an instance of the original and leave it running (like serve.py) but with --inject DIR (SAVExx.DAT / EVENTnn.DAT copied into the guest
before boot, tools/origtrace/mkinject.py style) and, for FS2, an episode-chooser start:

  python v22boot.py --inst 174 --game 1 --inject DIR --slot 7
  python v22boot.py --inst 175 --game 2 --shift       # the guest gets a patched COPY of FS.EXE (CompleteFlag counts as set) and Shift is held at start

The registry value CompleteFlag cannot be written into the guest from here, so the patched copy (the `je` after the registry read at 0x4298e5
-> two nops, in a scratch copy only) stands in for it; the original files are never written.
"""
import argparse
import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import inst as instmod  # noqa: E402


def patched_exe(dst_dir):
    import pefile
    pe = pefile.PE(instmod.EXE[2])
    off = pe.get_offset_from_rva(0x4298e5 - pe.OPTIONAL_HEADER.ImageBase)
    data = bytearray(open(instmod.EXE[2], 'rb').read())
    assert data[off:off + 2] == bytes([0x74, 0x58]), data[off:off + 2].hex()
    data[off:off + 2] = bytes([0x90, 0x90])
    os.makedirs(dst_dir, exist_ok=True)
    open(os.path.join(dst_dir, 'FS.EXE'), 'wb').write(bytes(data))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inst', type=int, required=True)
    ap.add_argument('--game', type=int, default=1)
    ap.add_argument('--inject')
    ap.add_argument('--slot', type=int, default=-1)
    ap.add_argument('--shift', action='store_true')
    a = ap.parse_args()
    I = instmod.Instance(a.inst, game=a.game, keep=True, inject_dir=a.inject)
    I.prepare()
    if a.shift:
        pd = os.path.join(I.dir, 'patched')
        patched_exe(pd)
        conf = open(I.conf, encoding='utf-8').read()
        conf = conf.replace('boot -l c', 'mount e "%s"\ncopy e:\\FS.EXE c:\\tgl\\fs2\\FS.EXE\nmount -u e\nboot -l c' % pd)
        open(I.conf, 'w', encoding='utf-8').write(conf)
    t0 = time.time()
    I.boot()
    if a.shift:
        I.desk.keys('DOWN DOWN DOWN ENTER')
        time.sleep(8)
        I.desk.hold('SHIFT')
        I.desk.key('ENTER')
        time.sleep(14)
        I.desk.release('SHIFT')
    else:
        I.launch_game()
        if a.slot >= 0:
            I.load_slot(a.slot)
    json.dump(dict(pid=I.pid, desktop=I.desk.name, game=a.game), open(os.path.join(I.dir, 'inst.json'), 'w'))
    print('pid %d desktop %s ready after %.0f s' % (I.pid, I.desk.name, time.time() - t0))


if __name__ == '__main__':
    main()
