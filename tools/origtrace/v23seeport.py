"""V23: port side of v23seecam.py: a kit save (default FS2 SAVE07, a winged unit behind a pillar) with the see-through option on, the map scrolled by
(dx, dy) pixels from the save's own camera, one screenshot per offset.  The frames are converted with the DOSBox 6-bit DAC mapping (v * 63 / 255) * 4 so
they can be compared pixel by pixel with the original's captures.

  python v23seeport.py --slot 7 --out out/v23/img --offs 0,0 1,0 0,1 1,1 [--no-see] [--exe build3/farland.exe]
Writes <out>/p_see_<dx>_<dy>.png and prints the camera words."""
import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'uiflow'))


def dac(v):
    return (v * 63 // 255) * 4


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--slot', type=int, default=7)
    ap.add_argument('--out', required=True)
    ap.add_argument('--offs', nargs='*', default=['0,0', '1,0', '0,1', '1,1'])
    ap.add_argument('--exe')
    ap.add_argument('--no-see', action='store_true')
    ap.add_argument('--prefix', default='p_see')
    a = ap.parse_args()
    import harness
    from PIL import Image
    s = harness.Session(2, a.slot, 'v23see', os.path.abspath(os.path.join(a.out, '..', 'sess')), exe=a.exe,
                        extra_args=[] if a.no_see else ['--see'])
    try:
        s.run(300)
        st = s.state()
        cam = st.get('cam') or st.get('scroll')
        print('camera', cam)
        cx0, cy0 = cam[0], cam[1]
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
            im = Image.open(dst).convert('RGB')
            im = im.point(dac)
            im.save(dst[:-4] + '.png')
            os.remove(dst)
            print(off, 'scroll', st.get('cam') or st.get('scroll'))
    finally:
        s.close()


if __name__ == '__main__':
    main()
