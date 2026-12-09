"""python dis.py FS|FS2 ADDR [COUNT]   disassemble from a virtual address (capstone)"""
import sys
import capstone
import pefile
sys.path.insert(0, __file__.rsplit('dlcap', 1)[0])
import fsroot
pe = pefile.PE(fsroot.gamedata() + '/%s/FS.EXE' % sys.argv[1])
img = pe.get_memory_mapped_image()
a = int(sys.argv[2], 16)
n = int(sys.argv[3]) if len(sys.argv) > 3 else 60
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
for i, ins in enumerate(md.disasm(img[a - 0x400000:a - 0x400000 + 0x600], a)):
    if i >= n:
        break
    print('%08x  %s %s' % (ins.address, ins.mnemonic, ins.op_str))
