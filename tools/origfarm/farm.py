"""origfarm core: snapshot-able, parallel instances of the original game (Win95 in DOSBox-Daum on hidden desktops).

An `Inst` is one DOSBox-Daum process with a private c.img copy, a private save-state directory and its own hidden desktop
(`ot_of<tag>`).  It can

  * boot Win95 from the pristine image and start a game      (`boot`, `launch_game`, `load_slot` / `new_game`: the old way)
  * take a snapshot                                         (`snapshot`: DOSBox save state + a copy of c.img, same moment)
  * start from a snapshot                                   (`from_snapshot`: copy image, start DOSBox, load state)
  * fast forward / lock the emulated speed                  (`fast`)
  * read the guest's memory and a guest-time clock           (`attach`, `clock_ms`)

Nothing under the owner's folders is written; everything lives under out/origfarm/ (git-ignored).  Only OUR pids are killed
(Inst remembers the handle it got from CreateProcess).  Other agents' DOSBox processes are never touched; `foreign_dosbox()`
lists them so a runner can decide to cap its parallelism / refuse to trust timing numbers.
"""
import json
import os
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
OUT = os.environ.get('ORIGFARM_OUT', os.path.join(REPO, 'out', 'origfarm'))
RUNS = os.path.join(OUT, 'run')
# the origtrace drivers (v3lib / v13drive / ...) find an instance through <ORIGTRACE_OUT>/inst<N>/inst.json: our instances use that layout
os.environ['ORIGTRACE_OUT'] = RUNS
sys.path.insert(0, os.path.join(REPO, 'tools'))
sys.path.insert(0, os.path.join(REPO, 'tools', 'origtrace'))
import fsroot                   # noqa: E402
import hd                       # noqa: E402
from guestmem import GuestMem   # noqa: E402
import patch_dosbox             # noqa: E402  (same folder)

BASE = fsroot.base()
WIN95 = os.path.join(BASE, 'Win95 on DOSBox', 'DOSBox')
PRISTINE_IMG = os.path.join(WIN95, 'c.img')                       # read only source
ORIG_EXE = os.path.join(WIN95, 'DOSBox-Daum.exe')                 # read only source
CUE = {1: os.path.join(WIN95, 'ISO', 'FS_Music.cue'), 2: os.path.join(WIN95, 'ISO', 'FS2_Music.CUE')}
GAME_EXE = {1: os.path.join(BASE, 'gamedata', 'FS', 'FS.EXE'), 2: os.path.join(BASE, 'gamedata', 'FS2', 'FS.EXE')}
SNAPS = os.path.join(OUT, 'snaps')
DB = os.environ.get('ORIGDB', os.path.join(os.path.dirname(OUT), 'origdb'))      # reference DB: the original measured once
PATCHED_EXE = os.path.join(OUT, 'dosbox-sav.exe')
BASE_CONF = os.path.join(REPO, 'tools', 'origtrace', 'dosbox_base.conf')
TAGBASE = int(os.environ.get('ORIGFARM_TAG', '900'))              # desktop / dir numbers (keeps clear of origtrace's inst numbers)


def ensure_exe():
    """the savestate-capable DOSBox (a patched COPY, built once)"""
    if not os.path.exists(PATCHED_EXE):
        os.makedirs(OUT, exist_ok=True)
        patch_dosbox.patch(ORIG_EXE, PATCHED_EXE)
    return PATCHED_EXE


def foreign_dosbox(own_pids=()):
    """[(pid, commandline)] of DOSBox processes that are not ours (ours: started from this checkout's out/origfarm)"""
    out = subprocess.run(['powershell', '-NoProfile', '-Command',
                          "Get-CimInstance Win32_Process -Filter \"Name='DOSBox-Daum.exe' or Name='dosbox-sav.exe'\" | "
                          "ForEach-Object { '{0}|{1}' -f $_.ProcessId, $_.CommandLine }"],
                         capture_output=True, text=True).stdout
    res = []
    for ln in out.splitlines():
        if '|' in ln:
            pid, cl = ln.split('|', 1)
            if int(pid) not in own_pids and OUT.lower() not in cl.lower():
                res.append((int(pid), cl.strip()))
    return res


def copy_file(src, dst):
    shutil.copyfile(src, dst)


def read_log(path):
    try:
        return open(path, 'r', errors='replace').read()
    except OSError:
        return ''


class Inst:
    def __init__(self, tag, game=1, keep=False, conf_edits=None, inject_save=None):
        self.tag, self.game, self.keep = tag, game, keep
        self.dir = os.path.join(RUNS, 'inst%d' % tag)
        self.img = os.path.join(self.dir, 'c.img')
        self.capture = os.path.join(self.dir, 'capture')
        self.savedir = os.path.join(self.dir, 'save')
        self.desk = hd.Desktop('of%d' % tag)
        self.mem = None
        self.pid = 0
        self.conf_edits = conf_edits or {}
        self.inject_save = inject_save      # host SAVE30.DAT copied into the guest's save folder before the boot
        self.t = {}

    # --- lifecycle ---------------------------------------------------------------------------------------------
    def prepare(self, img_src=None):
        if os.path.isdir(self.dir):
            shutil.rmtree(self.dir, ignore_errors=True)
        os.makedirs(self.capture, exist_ok=True)
        os.makedirs(self.savedir, exist_ok=True)
        t0 = time.time()
        copy_file(img_src or PRISTINE_IMG, self.img)
        self.t['copy_img'] = time.time() - t0
        conf = open(BASE_CONF, encoding='utf-8').read().replace('@CAPTURE@', self.capture)
        edits = dict(self.conf_edits)
        nocd = edits.pop('__nocd', None)
        for k, v in edits.items():
            import re
            conf = re.sub(r'(?m)^%s=.*$' % re.escape(k), '%s=%s' % (k, v), conf)
        ae = ['[autoexec]',
              'imgmount c "%s" -t hdd -ide 1m' % self.img,
              ]
        if not nocd:
            ae.append('imgmount d "%s" -t cdrom -ide 2m' % CUE[self.game])
        if self.inject_save:
            hostdir = os.path.join(self.dir, 'inject')
            os.makedirs(hostdir, exist_ok=True)
            shutil.copyfile(self.inject_save, os.path.join(hostdir, 'SAVE30.DAT'))
            gd = r'c:\tgl\fs2\save' if self.game == 2 else r'c:\tgl\fs\save'
            ae += ['mount e "%s"' % hostdir, r'copy e:\SAVE30.DAT %s\ ' % gd, 'mount -u e']
        ae.append('boot -l c')
        self.conf = os.path.join(self.dir, 'ref.conf')
        open(self.conf, 'w', encoding='utf-8').write(conf + '\n'.join(ae) + '\n')

    def start(self):
        exe = ensure_exe()
        args = '-noconsole -conf "%s" -savedir "%s"' % (self.conf, self.savedir)
        self.pid = self.desk.start(exe, args, self.dir)
        self.t['start'] = time.time()
        end = time.time() + 30
        while time.time() < end and not self.desk.sdl_window():
            time.sleep(0.05)
        self.t['window'] = time.time() - self.t['start']
        return self.pid

    def write_info(self):
        json.dump(dict(pid=self.pid, desktop=self.desk.name, game=self.game),
                  open(os.path.join(self.dir, 'inst.json'), 'w'))

    def stop(self):
        try:
            if self.mem:
                self.mem.close()
        except Exception:
            pass
        self.mem = None
        self.desk.kill()
        if not self.keep:
            for _ in range(10):
                try:
                    shutil.rmtree(self.dir)
                    break
                except OSError:
                    time.sleep(0.3)

    def __enter__(self):
        return self

    def __exit__(self, *a):
        self.stop()

    # --- the old way: boot + launch ---------------------------------------------------------------------------------
    def boot(self, wait=45):
        self.start()
        time.sleep(wait)

    def launch_game(self):
        self.desk.keys('DOWN DOWN ' + ('DOWN ' if self.game == 2 else '') + 'ENTER')
        time.sleep(8)
        self.desk.keys('ENTER')
        time.sleep(20)

    def load_slot(self, slot):
        if slot == 31:
            self.desk.keys('END A+D')
        elif slot >= 16:
            self.desk.keys('END ' + 'UP ' * (31 - slot) + 'A+D')
        else:
            self.desk.keys('HOME ' + 'DOWN ' * slot + 'A+D')

    def new_game(self):
        self.desk.keys('A+I')

    # --- snapshots ---------------------------------------------------------------------------------------------
    def _wait_log(self, needle, count_before, timeout):
        """DOSBox prints `Saved. (Slot 1)` / `Loaded. (Slot 1)` to stderr.txt"""
        end = time.time() + timeout
        p = os.path.join(self.dir, 'stderr.txt')
        while time.time() < end:
            if read_log(p).count(needle) > count_before:
                return True
            if not self.desk.alive():
                return False
            time.sleep(0.05)
        return False

    def wait_booting(self, timeout=30):
        """DOSBox logs `booting a guest OS` when `boot -l c` of the autoexec starts: from then on the machine may be replaced"""
        end = time.time() + timeout
        p = os.path.join(self.dir, 'stderr.txt')
        while time.time() < end:
            if 'booting a guest OS' in read_log(p):
                return True
            time.sleep(0.02)
        return False

    def save_state(self, timeout=60):
        p = os.path.join(self.dir, 'stderr.txt')
        n = read_log(p).count('Saved. (Slot')
        t0 = time.time()
        self.desk.key('A+F5')
        ok = self._wait_log('Saved. (Slot', n, timeout)
        self.t['save_state'] = time.time() - t0
        return ok

    def load_state(self, timeout=60):
        p = os.path.join(self.dir, 'stderr.txt')
        n = read_log(p).count('Loaded. (Slot')
        t0 = time.time()
        self.desk.key('A+F9')
        ok = self._wait_log('Loaded. (Slot', n, timeout)
        self.t['load_state'] = time.time() - t0
        return ok

    def fast(self, on=True, timeout=5.0):
        """fast forward (Alt+F11 toggles; DOSBox logs `Fast Forward ON/OFF`).  Off after every start."""
        log = read_log(os.path.join(self.dir, 'stderr.txt'))
        cur = log.rfind('Fast Forward ON') > log.rfind('Fast Forward OFF')
        if cur == bool(on):
            return True
        n = log.count('Fast Forward')
        self.desk.key('A+F11')
        end = time.time() + timeout
        while time.time() < end:
            if read_log(os.path.join(self.dir, 'stderr.txt')).count('Fast Forward') > n:
                return True
            time.sleep(0.02)
        return False

    def snapshot(self, name):
        """freeze: DOSBox state + the c.img of that moment.  The guest must be idle (nothing in flight on the disk)."""
        d = os.path.join(SNAPS, name)
        if os.path.isdir(d):
            shutil.rmtree(d)
        os.makedirs(d)
        if not self.save_state():
            raise RuntimeError('save state failed')
        time.sleep(0.3)
        shutil.copyfile(os.path.join(self.savedir, '1.sav'), os.path.join(d, '1.sav'))
        # the disk image must be what the guest saw at the save: DOSBox writes through, so a plain copy is it
        t0 = time.time()
        copy_file(self.img, os.path.join(d, 'c.img'))
        self.t['snap_copy_img'] = time.time() - t0
        json.dump(dict(game=self.game, name=name, created=time.time()), open(os.path.join(d, 'snap.json'), 'w'))
        return d

    @classmethod
    def from_snapshot(cls, tag, name, game=None, keep=False, load_delay=0.0, conf_edits=None, state=None):
        d = os.path.join(SNAPS, name)
        meta = json.load(open(os.path.join(d, 'snap.json')))
        ce = dict(meta.get('conf') or {})          # settings the snapshot was made with (e.g. no CD) must be the same at the restore
        ce.update(conf_edits or {})
        I = cls(tag, game or meta['game'], keep=keep, conf_edits=ce)
        t0 = time.time()
        I.prepare(img_src=os.path.join(d, 'c.img'))
        shutil.copyfile(state or os.path.join(d, '1.sav'), os.path.join(I.savedir, '1.sav'))      # state: a level-2 state (run.py --l2fresh) of the same snapshot
        I.start()
        I.wait_booting()                # autoexec (imgmount, boot) must have run before the state replaces the machine
        time.sleep(load_delay)
        if not I.load_state():
            raise RuntimeError('load state failed')
        I.write_info()
        I.t['restore_total'] = time.time() - t0
        return I

    # --- speed, memory, clock ------------------------------------------------------------------------------------------
    def attach(self, tries=5, writable=False, cache=None, modew=None):
        """GuestMem on this DOSBox.  `cache` = the dict `pt_cache()` returned for the same snapshot: skips the 128 MB page-table search
        (a restored guest has exactly the page tables of the moment of the snapshot)."""
        self.mem = GuestMem(self.pid, writable=writable)
        if cache:
            m = self.mem
            m.cands = list(cache['cands'])
            m.ram_pd = {int(k): v for k, v in cache['ram_pd'].items()}
            m.imgbase = cache['imgbase']
            m.use(cache.get('use', 0))
            if modew is None or m.u16(modew) in range(1, 10):
                return True
        for _ in range(tries):
            if self.mem.locate(GAME_EXE[self.game]):
                if modew is not None:
                    for i in range(len(self.mem.cands)):
                        self.mem.use(i)
                        if self.mem.u16(modew) in range(1, 10):
                            break
                return True
            time.sleep(1.0)
        return False

    def pt_cache(self):
        m = self.mem
        return dict(cands=list(m.cands), ram_pd={str(k): v for k, v in m.ram_pd.items()}, imgbase=m.imgbase,
                    use=m.cands.index(m.pt) if m.pt in m.cands else 0)

    def shot(self):
        before = set(os.listdir(self.capture))
        self.desk.key('C+F5')
        time.sleep(0.8)
        new = sorted(set(os.listdir(self.capture)) - before)
        return os.path.join(self.capture, new[-1]) if new else None
