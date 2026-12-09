"""Instance manager for the original game (Win95 in DOSBox-Daum on a hidden desktop).

    with Instance(0, game=1, save='path/to/Save30.dat') as I:   # fresh c.img copy under out/origtrace/inst0/
        I.boot()                 # ~60 s
        I.launch_game()          # icon 3 (FS1) / 4 (FS2), launcher dialog, wait for the save list
        I.load_slot(30)          # or I.new_game()
        I.attach()               # find the page table, I.mem is a GuestMem
        ...
    # leaving the block kills OUR dosbox pid only and deletes the c.img copy.

Never touches the owner's Win95 folder (read only source of the pristine c.img) or other agents' dosref_* dirs."""
import os
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hd                      # noqa: E402
from guestmem import GuestMem  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import fsroot  # noqa: E402  (data root: FS_BASE, walk up, or the main checkout of a worktree)
BASE = fsroot.base()
WIN95 = os.path.join(BASE, 'Win95 on DOSBox', 'DOSBox')
PRISTINE_IMG = os.path.join(WIN95, 'c.img')
DOSBOX_EXE = os.path.join(WIN95, 'DOSBox-Daum.exe')
CUE = {1: os.path.join(WIN95, 'ISO', 'FS_Music.cue'), 2: os.path.join(WIN95, 'ISO', 'FS2_Music.CUE')}
EXE = {1: os.path.join(BASE, 'gamedata', 'FS', 'FS.EXE'), 2: os.path.join(BASE, 'gamedata', 'FS2', 'FS.EXE')}
OUT = os.environ.get('ORIGTRACE_OUT', os.path.join(REPO, 'out', 'origtrace'))


class Instance:
    def __init__(self, n, game=1, save=None, slot_name=None, keep=False, inject_dir=None):
        self.inject_dir = inject_dir       # mkinject.py output: SAVExx.DAT -> guest save dir, EVENTnn.DAT -> guest data dir
        self.n, self.game, self.keep = n, game, keep
        self.dir = os.path.join(OUT, 'inst%d' % n)
        self.img = os.path.join(self.dir, 'c.img')
        self.capture = os.path.join(self.dir, 'capture')
        self.save = save                   # host file copied into c:\tgl\fs[2]\save\ before boot
        self.slot_name = slot_name or (os.path.basename(save).upper() if save else None)
        self.desk = hd.Desktop('i%d' % n)
        self.mem = None
        self.t_boot = None

    # --- lifecycle -------------------------------------------------------------------------------------------
    def __enter__(self):
        self.prepare()
        return self

    def __exit__(self, *a):
        self.stop()

    def prepare(self):
        if os.path.isdir(self.dir):
            shutil.rmtree(self.dir, ignore_errors=True)
        os.makedirs(self.capture, exist_ok=True)
        shutil.copyfile(PRISTINE_IMG, self.img)           # fresh copy: killed instances leave Win95 "unclean"
        conf = open(os.path.join(HERE, 'dosbox_base.conf'), encoding='utf-8').read().replace('@CAPTURE@', self.capture)
        if os.environ.get('ORIG_CYCLES'):   # e.g. 'max 50%': a slower guest machine (timing tests)
            conf = conf.replace('cycles=max 105%', 'cycles=' + os.environ['ORIG_CYCLES'])
        ae = ['[autoexec]',
              'imgmount c "%s" -t hdd -ide 1m' % self.img,
              'imgmount d "%s" -t cdrom -ide 2m' % CUE[self.game]]
        if self.save:
            hostdir = os.path.join(self.dir, 'inject')
            os.makedirs(hostdir, exist_ok=True)
            shutil.copyfile(self.save, os.path.join(hostdir, self.slot_name))
            gd = r'c:\tgl\fs2\save' if self.game == 2 else r'c:\tgl\fs\save'
            ae += ['mount e "%s"' % hostdir, r'copy e:\%s %s\ ' % (self.slot_name, gd), 'mount -u e']
        if self.inject_dir:
            hostdir = os.path.join(self.dir, 'inject2')
            shutil.copytree(self.inject_dir, hostdir)
            g = r'c:\tgl\fs2' if self.game == 2 else r'c:\tgl\fs'
            ae.append('mount e "%s"' % hostdir)
            for f in sorted(os.listdir(hostdir)):
                dst = g if f.upper() == 'FS.EXE' else g + (r'\save' if f.upper().startswith('SAVE') else r'\data')
                ae.append(r'copy e:\%s %s\ ' % (f, dst))
            ae.append('mount -u e')
        ae.append('boot -l c')
        self.conf = os.path.join(self.dir, 'ref.conf')
        open(self.conf, 'w', encoding='utf-8').write(conf + '\n'.join(ae) + '\n')

    def boot(self, wait=62):
        exe = os.path.join(self.dir, 'DOSBox-Daum.exe')   # run a private copy; never execute inside the owner's folder
        if not os.path.exists(exe): shutil.copyfile(DOSBOX_EXE, exe)
        self.pid = self.desk.start(exe, '-noconsole -conf "%s"' % self.conf, self.dir)
        self.t_boot = time.time()
        end = time.time() + 30
        while time.time() < end and not self.desk.sdl_window():
            time.sleep(0.5)
        time.sleep(wait)

    def launch_game(self):
        """From a fresh Win95 boot: desktop icon 3 (FS1) / 4 (FS2), launcher dialog, wait for the title / save list."""
        self.desk.keys('DOWN DOWN ' + ('DOWN ' if self.game == 2 else '') + 'ENTER')
        time.sleep(8)
        self.desk.keys('ENTER')
        time.sleep(20)

    def load_slot(self, slot):
        """Save list dialog: slot index = save file number (slot 30 == dialog row 31)."""
        if slot == 31:
            self.desk.keys('END A+D')
        elif slot >= 16:                       # counted from the end (HOME + 24 DOWN was seen one row too far)
            self.desk.keys('END ' + 'UP ' * (31 - slot) + 'A+D')
        else:
            self.desk.keys('HOME ' + 'DOWN ' * slot + 'A+D')

    def new_game(self):
        self.desk.keys('A+I')                              # 重新開始(&I)

    def attach(self):
        self.mem = GuestMem(self.pid)
        for _ in range(5):
            if self.mem.locate(EXE[self.game]):
                return True
            time.sleep(2)
        return False

    def shot(self):
        before = set(os.listdir(self.capture))
        self.desk.key('C+F5')
        time.sleep(0.8)
        new = sorted(set(os.listdir(self.capture)) - before)
        return os.path.join(self.capture, new[-1]) if new else None

    def stop(self):
        try:
            if self.mem:
                self.mem.close()
        except Exception:
            pass
        self.desk.kill()
        if not self.keep:
            time.sleep(1)
            shutil.rmtree(self.dir, ignore_errors=True)
