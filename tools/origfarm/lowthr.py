"""V35: onsets of one capture at a low correlation threshold with their gain (quiet restarts: the -12 dB ones of FS1 19 etc.).
  py -3.12 tools/origfarm/lowthr.py <results.json> <id> <rep> <WAVE name> [thr]"""
import json, os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import origphases as O
from v28wav import load_wave
from v30wavstarts import starts
from wavstarts import read_wav
import fsroot

res = json.load(open(sys.argv[1]))['results']
sid, rep, name = sys.argv[2], int(sys.argv[3]), sys.argv[4]
thr = float(sys.argv[5]) if len(sys.argv) > 5 else 0.2
r = next(x for x in res if x['id'] == sid and x['rep'] == rep)
game = 2 if sid.startswith('fs2') else 1
ev = O.run_events(r, os.path.join(os.path.dirname(os.path.abspath(sys.argv[1])), '..', '..', 'origdb', 'media'), None, game)
cap = os.path.join(os.path.dirname(os.path.abspath(sys.argv[1])), '..', '..', 'origdb', 'media', sid, 'r%d' % rep)
au, rate = read_wav(os.path.join(cap, r['wav'][0]))
wv = load_wave(os.path.join(fsroot.base(), 'gamedata', 'FS2' if game == 2 else 'FS', 'WAVE', name + '.WAV'), rate)
ts, info = starts(au, rate, wv[:int(float(os.environ.get("PREFIX","0.25")) * rate)], 0.0, len(au) / rate, thr)
k0 = r['wav_key_ms'][0]
for t in ts:
    print('%6d ms from SET  corr %.2f gain %.2f' % (int(round(t * 1000)) + k0 + 22 - ev['SET'], *info[t]))
