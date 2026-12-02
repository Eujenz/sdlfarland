"""V16: the port side of v16cam.py: the same FS2 battle layout, unit 0 on tile (X, Y), the camera set with `--ctl cam`, one screenshot per camera offset.

  python v16portcam.py --layout out/v16/l14_SAVE30.DAT --out out/v16/img --cam 704,480 --offs 0,0 1,0 0,1 1,1 3,2 [--exe build3/farland.exe]
Writes <out>/p_cam_<dx>_<dy>.png and prints the unit screen positions."""
import argparse
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'uiflow'))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--layout', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--cam', default='704,480')
    ap.add_argument('--offs', nargs='*', default=['0,0', '1,0', '0,1', '1,1', '3,2'])
    ap.add_argument('--exe')
    ap.add_argument('--unit0', default='32,29')
    ap.add_argument('--prefix', default='p_cam')
    ap.add_argument('--gamedata', help='folder holding FS/ and FS2/ (default: FS_BASE/gamedata, else searched upwards from the repo, also from a worktree)')
    a = ap.parse_args()
    if not a.gamedata:
        import harness
        base = os.environ.get('FS_BASE')
        a.gamedata = os.path.join(base, 'gamedata') if base else str(harness.find_up('gamedata/FS/FS.EXE').parents[1])
    kit = os.path.abspath(os.path.join(a.out, '..', 'kit'))
    os.makedirs(os.path.join(kit, 'saves', 'fs2'), exist_ok=True)
    shutil.copy(a.layout, os.path.join(kit, 'saves', 'fs2', 'SAVE30.DAT'))
    os.environ['FARLAND_KIT'] = kit
    os.environ['FARLAND_GAMEDATA'] = a.gamedata
    import harness
    from PIL import Image
    s = harness.Session(2, 30, 'v16cam', os.path.abspath(os.path.join(a.out, '..', 'sess')), exe=a.exe)
    try:
        s.run(300)
        ux, uy = [int(v) for v in a.unit0.split(',')]
        s._send('set 0 x %d' % ux)
        s._ok()
        s._send('set 0 y %d' % uy)
        s._ok()
        s.run(30)
        cx0, cy0 = [int(v) for v in a.cam.split(',')]
        os.makedirs(a.out, exist_ok=True)
        for off in a.offs:
            dx, dy = [int(v) for v in off.split(',')]
            s._send('cam %d %d' % (cx0 + dx, cy0 + dy))
            s._ok()
            s.run(20)
            st = s.state()
            dst = os.path.join(a.out, '%s_%d_%d.bmp' % (a.prefix, dx, dy))
            s._send('shot %s' % dst)
            s._ok()
            Image.open(dst).convert('RGB').save(dst[:-4] + '.png')
            os.remove(dst)
            print(off, 'scroll', st.get('cam') or st.get('scroll'), [(u['slot'], u['sx'], u['sy']) for u in st.get('units', []) if u['slot'] < 3])
    finally:
        s.close()


if __name__ == '__main__':
    main()
