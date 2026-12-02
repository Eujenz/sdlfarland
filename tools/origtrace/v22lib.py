"""V22: synthesise MOUSE input for the original inside the guest, without touching the real mouse.

The host cannot deliver mouse messages to the Win95 guest (docs/system-ui.md 11), but the guest's own FS.EXE window proc can be
asked to receive them: the code-cave stub of v3lib (WM_KEYDOWN case 6 = VK_END) is replaced by one that does
`PostMessageA(hwnd, [msg], [wparam], [lparam])` with three words read from guest memory.  `mouse(msg, x, y)` writes the words and
presses a real END.  The window proc then sees WM_MOUSEMOVE / WM_LBUTTONDOWN / WM_RBUTTONDOWN with client coordinates exactly as
if the pointer had been there (the game never reads the position from anywhere else, except the popup position = GetCursorPos).

Also `patch_flag()`: CompleteFlag (registry main/CompleteFlag) is read through 0x445411 at the call sites; the BGM list and the
Shift episode chooser are unlocked by patching the `test eax,eax / je` after that call in guest memory (code, not game data).
"""
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from v3lib import Orig  # noqa: E402

WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP, WM_LBUTTONDBLCLK = 0x200, 0x201, 0x202, 0x203
WM_RBUTTONDOWN, WM_RBUTTONUP = 0x204, 0x205
WM_COMMAND, WM_KEYDOWN = 0x111, 0x100


class MOrig(Orig):
    # stub variables live in the zero padding after .text, next to the v3lib cave (FS2 0x45d900 / 0x45da00; FS1 0x44ae00 / 0x44af00)
    MV = {1: 0x44af20, 2: 0x45da20}
    MC = {1: 0x44ae40, 2: 0x45d940}

    IMP = {1: dict(post=0x44b174, setcur=0x44b28c), 2: dict(post=0x45c284, setcur=0x45c298)}
    # FS2 main window proc 0x42a25c dispatches by game mode through a jump table (data, so patching it needs no code-cache flush):
    # mode 9 (town map) = entry 0x42a7d2 -> 0x42a35b (call 0x43d3df).  Patching executed CODE from the host leaves stale DOSBox translations.
    TOWN_DEFAULT = 0x42a35b
    TOWN_SLOT = 0x42a7d2

    def _common(self):
        imp, v = self.IMP[self.game], self.MV[self.game]
        code = b''
        for off in (16, 12):                                     # SetCursorPos(x, y): the window procs read the pointer with GetCursorPos
            code += bytes([0xFF, 0x35]) + struct.pack('<I', v + off)
        code += bytes([0xFF, 0x15]) + struct.pack('<I', imp['setcur'])
        for off in (8, 4, 0):                                    # PostMessageA(hwnd, msg, wParam, lParam)
            code += bytes([0xFF, 0x35]) + struct.pack('<I', v + off)
        code += bytes([0xFF, 0x75, 0x08, 0xFF, 0x15]) + struct.pack('<I', imp['post'])
        return code

    def mhook_install(self, town=False):
        """town=False: the battle / field window proc (VK_END = case 6 of the key table); town=True: FS2 town window proc (patched `jmp`)"""
        h = self.HOOK[self.game]
        c, v = self.MC[self.game], self.MV[self.game]
        common = self._common()
        if town:
            dflt = self.TOWN_DEFAULT
            pre = bytes([0x81, 0x7D, 0x0C, 0x00, 0x01, 0x00, 0x00])           # cmp [ebp+0xc], 0x100
            code = pre + bytes([0x0F, 0x85]) + struct.pack('<i', 0)           # jne DEF (fixed below)
            j1 = len(code)
            code += bytes([0x83, 0x7D, 0x10, 0x23]) + bytes([0x0F, 0x85]) + struct.pack('<i', 0)   # cmp [ebp+0x10], 0x23 ; jne DEF
            j2 = len(code)
            code += common
            tail = c + len(code)
            code += bytes([0xE9]) + struct.pack('<i', dflt - (tail + 5))
            code = bytearray(code)
            struct.pack_into('<i', code, len(pre) + 2, len(code) - 5 - (len(pre) + 6))   # jne -> the final jmp
            struct.pack_into('<i', code, j2 - 4, len(code) - 5 - j2)
            code = bytes(code)
        else:
            dflt = h['dflt']
            code = common
            jmp = c + len(code)
            code += bytes([0xE9]) + struct.pack('<i', dflt - (jmp + 5))
        self.m.write(c, code)
        self.m.write(v, bytes(24))
        assert self.m.read(c, len(code)) == code, 'stub write failed'
        if town:
            self.patch(self.TOWN_SLOT, struct.pack('<I', c))
        else:
            self.m.write(h['jt'], struct.pack('<I', c))

    def post(self, msg, wp=0, lp=0, wait=0.25, at=None):
        v = self.MV[self.game]
        if at is None:
            at = (lp & 0xFFFF, lp >> 16)
        self.m.write(v, struct.pack('<5I', msg, wp, lp, at[0], at[1]))
        self.d.keys('END')
        time.sleep(wait)

    def mouse(self, kind, x, y, wait=0.3):
        """kind: move / ld / lu / rd / ru / lclick / rclick / dclick; x, y in client pixels (640 x 480)"""
        lp = (y << 16) | (x & 0xFFFF)
        if kind == 'move':
            self.post(WM_MOUSEMOVE, 0, lp, wait)
        elif kind == 'ld':
            self.post(WM_LBUTTONDOWN, 1, lp, wait)
        elif kind == 'lu':
            self.post(WM_LBUTTONUP, 0, lp, wait)
        elif kind == 'rd':
            self.post(WM_RBUTTONDOWN, 2, lp, wait)
        elif kind == 'ru':
            self.post(WM_RBUTTONUP, 0, lp, wait)
        elif kind == 'lclick':
            self.post(WM_MOUSEMOVE, 0, lp, 0.15)
            self.post(WM_LBUTTONDOWN, 1, lp, 0.15)
            self.post(WM_LBUTTONUP, 0, lp, wait)
        elif kind == 'rclick':
            self.post(WM_MOUSEMOVE, 0, lp, 0.15)
            self.post(WM_RBUTTONDOWN, 2, lp, 0.15)
            self.post(WM_RBUTTONUP, 0, lp, wait)
        else:
            raise ValueError(kind)

    def patch(self, va, data):
        for _ in range(5):
            self.m.write(va, data)
            if self.m.read(va, len(data)) == data:
                return True
            time.sleep(0.3)
        return False
