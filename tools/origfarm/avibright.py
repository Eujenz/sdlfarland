"""Per-frame mean brightness / colour of a DOSBox AVI (video time = frame / fps, emulated time).

  python tools/origfarm/avibright.py <avi> [t0 t1]          one line per frame: k, t (s), mean R G B, luma
  python tools/origfarm/avibright.py <avi> --json out.json  all frames

Used with the guest clock log of run.py (wrows): both are emulated time, so an event seen in the picture and the same event in the memory
log give the offset (and any rate difference) between AVI time and guest ms."""
import json
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'origtrace'))
import v28avi as V  # noqa: E402


def trace(path, t0=0.0, t1=1e9, scale=4):
    fps = V.fps_of(path)
    out = []
    for k, a in V.frames_iter(path, t0, t1, scale):
        m = a.reshape(-1, 3).mean(axis=0)
        out.append((k, round(k / fps, 4), round(float(m[0]), 2), round(float(m[1]), 2), round(float(m[2]), 2), round(float(a.mean()), 2)))
    return fps, out


if __name__ == '__main__':
    p = sys.argv[1]
    if '--json' in sys.argv:
        fps, tr = trace(p)
        json.dump(dict(fps=fps, frames=tr), open(sys.argv[sys.argv.index('--json') + 1], 'w'))
    else:
        t0 = float(sys.argv[2]) if len(sys.argv) > 3 else 0.0
        t1 = float(sys.argv[3]) if len(sys.argv) > 3 else 1e9
        fps, tr = trace(p, t0, t1)
        print('fps %.3f' % fps)
        for r in tr:
            print('%5d %7.3f R%6.1f G%6.1f B%6.1f L%6.1f' % r)
