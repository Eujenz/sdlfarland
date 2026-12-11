"""V16: the port side of the SYS 2 (LARGE.M shadow of a script-spawned sprite) scene: the port runs the same injected EVENT13 tail
(mkscene2.py --tail, see docs/archive/verify/v16-levitate-shadow.md) from the same injected save and takes frames.

  python v16fxport.py --inj out/v16/injfx --data out/v16/fxdata --out out/v16/img [--exe build3/farland.exe] [--frames 600 1200]"""
import argparse
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'uiflow'))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--inj', required=True)
    ap.add_argument('--data', required=True, help='dir with a FS2 folder: DATA holds the injected EVENT13.DAT, the rest junctions')
    ap.add_argument('--out', required=True)
    ap.add_argument('--exe')
    ap.add_argument('--frames', nargs='*', type=int, default=500)
    ap.add_argument('--prefix', default='fx_p')
    a = ap.parse_args()
    kit = os.path.abspath(os.path.join(a.out, '..', 'kitfx'))
    os.makedirs(os.path.join(kit, 'saves', 'fs2'), exist_ok=True)
    shutil.copy(os.path.join(a.inj, 'SAVE30.DAT'), os.path.join(kit, 'saves', 'fs2', 'SAVE30.DAT'))
    os.environ['FARLAND_KIT'] = kit
    import harness
    from PIL import Image
    s = harness.Session(2, 30, 'v16fx', os.path.abspath(os.path.join(a.out, '..', 'sess')), exe=a.exe, data_base=os.path.abspath(a.data))
    try:
        done = 0
        for k, n in enumerate(a.frames, 1):
            s.run(n - done)
            done = n
            dst = os.path.join(a.out, '%s%d.bmp' % (a.prefix, k))
            s._send('shot %s' % dst)
            s._ok()
            Image.open(dst).convert('RGB').save(dst[:-4] + '.png')
            os.remove(dst)
            st = s.state()
            print('frame', n, 'mode', st.get('mode'), [(u['slot'], u.get('id'), u.get('sx'), u.get('sy')) for u in st.get('units', []) if u.get('id') in (100,)])
    finally:
        s.close()


if __name__ == '__main__':
    main()
