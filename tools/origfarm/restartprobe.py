"""Guest code probe for the spell-wave restart function (FS2 0x40dfc3, V32; FS1 0x409da3, V35).

fn(buf, pos) is what the spell effect handlers call to (re)start a wave: if the buffer is playing it rewinds it (SetCurrentPosition) and then calls Play.  The probe
replaces the first 10 bytes of the function with a jump to a code cave in the guest's .data slack (unused by the game).  The cave logs the caller's return address, the
buffer, the position argument and the buffer status (GetStatus helper; bit 0 = playing) into four guest words, bumps a counter, then executes the replaced instructions
and returns into the function.  guest.Poller reads the words together with the guest clock, so every restart call gets a guest timestamp and the "was the buffer still
playing" bit.  The game's behaviour is unchanged (nothing but our own words is written; the status call has no side effect).  FS2: the class-10 handler 0x4276fd calls the
function from 0x427705 (return address 0x42770a).  FS1: the pattern-1 handler calls it from 0x41e5bb (return 0x41e5c0).
"""
import struct

# FS1: `cmp dword [0x451838], 0` is the third instruction, GetStatus helper 0x409d6d; the cave lives in the .data slack 0x46de00 - 0x46dfff (the section's virtual end is
# 0x46ddf4, .rsrc starts at 0x46e000)
GAMES = {2: dict(site=0x40dfc3, back=0x40dfcd, callee=0x40df8d, cmp=bytes([0x83, 0x3D, 0xE8, 0x37, 0x46, 0x00, 0x00]), cnt=0x481e00, last=0x481e10, cave=0x481e40),
         1: dict(site=0x409da3, back=0x409dad, callee=0x409d6d, cmp=bytes([0x83, 0x3D, 0x38, 0x18, 0x45, 0x00, 0x00]), cnt=0x46de00, last=0x46de10, cave=0x46de40)}


def patch(game=2):
    g = GAMES[game]
    SITE, BACK, CALLEE, CNT, LAST, CAVE = g['site'], g['back'], g['callee'], g['cnt'], g['last'], g['cave']

    def rel(src_end, dst):
        return struct.pack('<i', dst - src_end)
    c = bytearray()
    for i, src in enumerate((bytes([0x8B, 0x04, 0x24]), bytes([0x8B, 0x44, 0x24, 0x04]), bytes([0x8B, 0x44, 0x24, 0x08]))):
        c += src + b'\xA3' + struct.pack('<I', LAST + 4 * i)                # mov eax,[esp+k] ; mov [LAST+4i],eax
    c += bytes([0xFF, 0x74, 0x24, 0x04])                                    # push dword [esp+4]   (the buffer)
    c += b'\xE8' + rel(CAVE + len(c) + 5, CALLEE)                           # call GetStatus helper
    c += bytes([0x83, 0xC4, 0x04])                                          # add esp,4
    c += b'\xA3' + struct.pack('<I', LAST + 12)                             # mov [LAST+12],eax
    c += bytes([0xFF, 0x05]) + struct.pack('<I', CNT)                       # inc dword [CNT]
    c += bytes([0x55, 0x8B, 0xEC]) + g['cmp']                               # replaced: push ebp ; mov ebp,esp ; cmp dword [..],0
    c += b'\xE9' + rel(CAVE + len(c) + 5, BACK)
    site = b'\xE9' + struct.pack('<i', CAVE - (SITE + 5)) + b'\x90' * 5
    return [(CAVE, bytes(c)), (CNT, bytes(32)), (SITE, site)]      # cave first, the jump last


def watch(game=2):
    g = GAMES[game]
    return {'cnt': ['u32', hex(g['cnt'])], 'ret': ['u32', hex(g['last'])], 'pbuf': ['u32', hex(g['last'] + 4)], 'pos': ['u32', hex(g['last'] + 8)],
            'st': ['u32', hex(g['last'] + 12)]}


WATCH = watch(2)
