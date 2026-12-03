"""Make a savestate-capable copy of DOSBox-Daum.exe (the original file is never modified).

Why: after `boot -l c` (Win95 as a guest OS) DOSBox frees its DOS kernel objects (devices, file table); the Daum build's
"Save State" / "Load State" then walk those null pointers in the `Dos` component and die with an access violation
(0x4851df, 0x48528a, 0x48520f ...).  The two (de)serialisers of that component (VA 0x4906cd save, 0x48950a load, `__thiscall`
with one stack argument) are turned into an immediate `ret 4`: the `Dos` entry of the state stays empty (nothing of the DOS
kernel is needed once Win95 runs).  Everything else in the state (CPU, memory, VGA, mixer, PIC, ...) is untouched.

  python tools/origfarm/patch_dosbox.py <DOSBox-Daum.exe> <patched.exe>
"""
import hashlib
import sys

PATCHES = [(0x4906cd, bytes.fromhex('55568b'), bytes.fromhex('c20400')),      # Dos component, save side
           (0x48950a, bytes.fromhex('55568b'), bytes.fromhex('c20400'))]      # Dos component, load side      # (virtual address, expected bytes, new bytes)
IMAGE_BASE, TEXT_VA, TEXT_RAW = 0x400000, 0x401000, 0x400


def patch(src, dst):
    d = bytearray(open(src, 'rb').read())
    for va, old, new in PATCHES:
        off = va - TEXT_VA + TEXT_RAW
        if bytes(d[off:off + len(old)]) != old:
            raise SystemExit('unexpected bytes at %#x (not the DOSBox-Daum build this patch was made for)' % va)
        d[off:off + len(new)] = new
    open(dst, 'wb').write(d)
    return hashlib.sha1(bytes(d)).hexdigest()


if __name__ == '__main__':
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    print(patch(sys.argv[1], sys.argv[2]))
