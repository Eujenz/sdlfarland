"""Guest code probe for the FS2 spell-wave restart function 0x40dfc3 (V32).

0x40dfc3(buf, pos) is what the spell effect handlers call to (re)start a wave: if the buffer is playing it rewinds it (0x40e1fc =
SetCurrentPosition) and then calls Play.  The probe replaces the first 10 bytes of the function with a jump to a code cave in the
guest's .data slack (unused by the game).  The cave logs the caller's return address, the buffer, the position argument and the buffer
status (0x40df8d = GetStatus; bit 0 = playing) into four guest words, bumps a counter, then executes the replaced instructions and
returns into the function.  guest.Poller reads the words together with the guest clock, so every restart call gets a guest timestamp
and the "was the buffer still playing" bit.  The game's behaviour is unchanged (nothing but our own words is written; the status call
has no side effect).  The class-10 handler 0x4276fd calls the function from 0x427705, so its return address is 0x42770a.
"""
import struct

SITE = 0x40dfc3
BACK = 0x40dfcd          # the `je` after the replaced `cmp`
CALLEE = 0x40df8d
CNT = 0x481e00
LAST = 0x481e10          # ret, buf, pos, status
CAVE = 0x481e40


def patch():
    def rel(src_end, dst):
        return struct.pack('<i', dst - src_end)
    c = bytearray()
    for i, src in enumerate((b'\x8B\x04\x24', b'\x8B\x44\x24\x04', b'\x8B\x44\x24\x08')):
        c += src + b'\xA3' + struct.pack('<I', LAST + 4 * i)                # mov eax,[esp+k] ; mov [LAST+4i],eax
    c += b'\xFF\x74\x24\x04'                                                # push dword [esp+4]   (the buffer)
    c += b'\xE8' + rel(CAVE + len(c) + 5, CALLEE)                           # call GetStatus helper
    c += b'\x83\xC4\x04'                                                    # add esp,4
    c += b'\xA3' + struct.pack('<I', LAST + 12)                             # mov [LAST+12],eax
    c += b'\xFF\x05' + struct.pack('<I', CNT)                               # inc dword [CNT]
    c += b'\x55\x8B\xEC\x83\x3D\xE8\x37\x46\x00\x00'                        # replaced: push ebp ; mov ebp,esp ; cmp dword [0x4637e8],0
    c += b'\xE9' + rel(CAVE + len(c) + 5, BACK)
    site = b'\xE9' + struct.pack('<i', CAVE - (SITE + 5)) + b'\x90' * 5
    return [(CAVE, bytes(c)), (CNT, bytes(32)), (SITE, site)]      # cave first, the jump last


WATCH = {'cnt': ['u32', hex(CNT)], 'ret': ['u32', hex(LAST)], 'pbuf': ['u32', hex(LAST + 4)], 'pos': ['u32', hex(LAST + 8)], 'st': ['u32', hex(LAST + 12)]}
