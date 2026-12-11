"""Booted-guest snapshots for the display-list recorder (tools/origfarm machinery: DOSBox save state + the c.img of that moment).

A snapshot `dl<game>-<key>` is Win95 booted, the game started and sitting in its save list, with the patched FS.EXE (dlpatch.py) and the injected saves /
EVENT files of one scene set inside the disk image (`key` = hash of those files).  `restore()` starts a fresh DOSBox from it in about 2 s instead of the 92 s
cold boot.  Everything below out/origfarm (git-ignored); the pristine image and gamedata are never written."""
import hashlib
import os
import shutil
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, 'tools', 'origfarm'))
import farm  # noqa: E402


class InjInst(farm.Inst):
    """origfarm instance whose autoexec also copies an inject dir (SAVEnn.DAT -> save, FS.EXE -> game dir, EVENTnn.DAT -> data) before the boot"""

    def __init__(self, tag, game, inject_dir, **kw):
        super().__init__(tag, game, **kw)
        self.inject_dir = inject_dir

    def prepare(self, img_src=None):
        super().prepare(img_src)
        g = r'c:\tgl\fs2' if self.game == 2 else r'c:\tgl\fs'
        hostdir = os.path.join(self.dir, 'inject2')
        shutil.copytree(self.inject_dir, hostdir)
        ae = ['mount e "%s"' % hostdir]
        for f in sorted(os.listdir(hostdir)):
            if f.lower() == 'head.txt':
                continue
            dst = g if f.upper() == 'FS.EXE' else g + (r'\save' if f.upper().startswith('SAVE') else r'\data')
            # V37: overwriting a file in place through the image mount can leave its FAT size wrong (FS2: ScanDisk at the boot, the game exits at
            # once); delete it first
            ae.append(r'del %s\%s' % (dst, f))
            ae.append(r'copy e:\%s %s\ ' % (f, dst))
        ae.append('mount -u e')
        conf = open(self.conf, encoding='utf-8').read()
        conf = conf.replace('boot -l c', '\n'.join(ae) + '\nboot -l c')
        open(self.conf, 'w', encoding='utf-8').write(conf)


def inject_key(inject_dir):
    h = hashlib.sha1()
    for f in sorted(os.listdir(inject_dir)):
        h.update(f.encode())
        b = open(os.path.join(inject_dir, f), 'rb').read()
        if f.upper().startswith('SAVE'):      # the header holds the save time (SYSTEMTIME at +0x3a)
            b = b[:0x3a] + b[0x4a:]
        h.update(b)
    return h.hexdigest()[:10]


def snap_name(game, inject_dir, purpose='scenes'):
    return 'dl%d-%s-%s' % (game, purpose, inject_key(inject_dir))


def exists(name):
    return os.path.exists(os.path.join(farm.SNAPS, name, '1.sav'))


def prune(name):
    """a snapshot is ~850 MB: delete the older ones of the same game and purpose (other inject hash) once the new one exists"""
    prefix = name.rsplit('-', 1)[0] + '-'
    freed = 0
    for d in os.listdir(farm.SNAPS):
        if d.startswith(prefix) and d != name:
            full = os.path.join(farm.SNAPS, d)
            freed += sum(os.path.getsize(os.path.join(r, f)) for r, _, fs in os.walk(full) for f in fs)
            shutil.rmtree(full, ignore_errors=True)
            print('removed superseded snapshot %s' % d, flush=True)
    return freed


def total_size():
    """bytes under out/origfarm/snaps"""
    return sum(os.path.getsize(os.path.join(r, f)) for r, _, fs in os.walk(farm.SNAPS) for f in fs)


def make(game, inject_dir, tag=950, boot_wait=62, purpose='scenes'):
    """cold boot once (the slow way), stop at the save list, freeze; older snapshots of the same game and purpose are deleted afterwards"""
    name = snap_name(game, inject_dir, purpose)
    I = InjInst(tag, game, inject_dir, keep=True)
    I.prepare()
    t0 = time.time()
    I.boot(boot_wait)
    I.launch_game()
    I.write_info()
    time.sleep(1.5)
    d = I.snapshot(name)
    I.stop()
    print('snapshot %s built in %.0f s' % (name, time.time() - t0), flush=True)
    prune(name)
    return name


def restore(name, tag=951):
    """a running instance (farm.Inst, .pid, .desk) at the save list of the snapshot"""
    t0 = time.time()
    I = farm.Inst.from_snapshot(tag, name, keep=False)
    print('restored %s in %.1f s' % (name, time.time() - t0), flush=True)
    return I
