"""V25: mouse input for the ORIGINAL inside MODAL dialogs (shop, save list, BGM list).

v22lib's stub is entered through the main window proc (a real END key), which does not run while a dialog's own modal loop runs.  Here the first END
press (while the main window proc still gets keys) additionally installs a thread TIMER with a callback in the code cave:
`SetTimer(NULL, 0x7777, 40 ms, TimerProc)`.  A timer with a callback is dispatched by DispatchMessage in ANY message loop of the thread, including the
loops inside DialogBoxParam / TrackPopupMenu.  TimerProc checks the "armed" word and, when set, does what v22lib's stub does -- `SetCursorPos(x, y)`
(the game's window procs read the pointer with GetCursorPos) and `PostMessageA(target, msg, wParam, lParam)` -- but the target window is
`GetActiveWindow()` (the dialog) unless the host wrote an explicit hwnd.  Only data / zero padding is patched (the jump-table slot, the cave).

Words (MV + off): 0 msg, 4 wParam, 8 lParam, 12 x, 16 y, 20 armed, 24 target hwnd used last, 28 timer tick counter, 32 installed, 36 explicit hwnd (0 = active window), 40 target mode (1 = the focused control)
"""
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from v22lib import MOrig, WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP, WM_LBUTTONDBLCLK, WM_RBUTTONDOWN, WM_RBUTTONUP  # noqa: E402,F401

WM_MOUSEWHEEL = 0x20A
WM_CANCELMODE = 0x1F
WM_COMMAND = 0x111
WM_CLOSE = 0x10


class TOrig(MOrig):
    def __init__(self, *a, **k):
        super().__init__(*a, **k)
        self.m.pt_first = True  # translate the exe image through its page table directly (the page directory can be stale in modal loops)

    TIMER = {1: dict(settimer=0x44b254, getactive=0x44b26c, getfocus=0x44b1d4), 2: dict(settimer=0x45c250, getactive=0x45c280, getfocus=0x45c1cc)}
    # variables must live in the WRITABLE .data / .bss tail: a store into the .text padding faults (the first attempt crashed the game)
    TV = {1: 0x46dd60, 2: 0x481ce0}
    TP = {1: 0x44af80, 2: 0x45dc80}          # timer proc (zero padding after .text, behind the v22 variables)

    def _timer_proc(self):
        v = self.TV[self.game]
        t = self.TIMER[self.game]
        pi = lambda a: struct.pack('<I', a)
        c = b''
        c += bytes([0xFF, 0x05]) + pi(v + 28)                                   # inc [tick]
        c += bytes([0x83, 0x3D]) + pi(v + 20) + b'\x00'                          # cmp [armed], 0
        je = len(c)
        c += bytes([0x74, 0x00])                                                 # je done
        c += bytes([0xC7, 0x05]) + pi(v + 20) + pi(0)                            # mov [armed], 0
        c += bytes([0xFF, 0x15]) + pi(t['getactive'])                            # call GetActiveWindow
        c += bytes([0x83, 0x3D]) + pi(v + 40) + bytes([1, 0x75, 6])               # cmp [mode], 1 ; jne +6
        c += bytes([0xFF, 0x15]) + pi(t['getfocus'])                             # call GetFocus (the focused control: list box, button ...)
        c += bytes([0x83, 0x3D]) + pi(v + 36) + b'\x00'                          # cmp [explicit], 0
        c += bytes([0x74, 0x05, 0xA1]) + pi(v + 36)                              # je +5 ; mov eax, [explicit]
        c += bytes([0xA3]) + pi(v + 24)                                          # mov [hwnd], eax
        for off in (16, 12):                                                     # SetCursorPos(x, y)
            c += bytes([0xFF, 0x35]) + pi(v + off)
        c += bytes([0xFF, 0x15]) + pi(self.IMP[self.game]['setcur'])
        for off in (8, 4, 0, 24):                                                # PostMessageA(hwnd, msg, wParam, lParam)
            c += bytes([0xFF, 0x35]) + pi(v + off)
        c += bytes([0xFF, 0x15]) + pi(self.IMP[self.game]['post'])
        c = bytearray(c)
        c[je + 1] = len(c) - (je + 2)
        c += bytes([0xC2, 0x10, 0x00])                                           # ret 16
        return bytes(c)

    # FS1 main loop (0x421e15): `jmp [mode * 4 + 0x421eb5 - 4]`, entries are code addresses (data, safe to patch); every spin of the main loop passes here
    LOOP_TABLE = {1: (0x421eb5, [0, 1, 2, 3, 7])}

    def timer_install_modes(self):
        """no END key needed: redirect the main-loop mode dispatch slots to `call install; jmp original`; the install routine sets the timer once"""
        v = self.TV[self.game]
        c = self.MC[self.game]
        t = self.TIMER[self.game]
        pi = lambda a: struct.pack('<I', a)
        tp = self._timer_proc()
        self.m.write(v, bytes(48))
        self.m.write(self.TP[self.game], tp)
        assert self.m.read(self.TP[self.game], len(tp)) == tp
        sub = (bytes([0x83, 0x3D]) + pi(v + 32) + bytes([0]) + bytes([0x75, 30]) +
               bytes([0xC7, 0x05]) + pi(v + 32) + pi(1) +
               bytes([0x68]) + pi(self.TP[self.game]) + bytes([0x6A, 40]) + bytes([0x68]) + pi(0x7777) + bytes([0x6A, 0]) +
               bytes([0xFF, 0x15]) + pi(t['settimer']) + bytes([0xC3]))
        tab, idx = self.LOOP_TABLE[self.game]
        code = bytearray(sub)
        slots = []
        for i in idx:
            orig = struct.unpack('<I', self.m.read(tab + 4 * i, 4))[0]
            at = c + len(code)
            code += bytes([0xE8]) + struct.pack('<i', c - (at + 5))
            code += bytes([0xE9]) + struct.pack('<i', orig - (c + len(code) + 5))
            slots.append((tab + 4 * i, at))
        assert c + len(code) <= self.MV[self.game]
        self.m.write(c, bytes(code))
        assert self.m.read(c, len(code)) == bytes(code)
        for a, at in slots:
            self.patch(a, struct.pack('<I', at))

    def tick(self):
        return self.m.u32(self.TV[self.game] + 28)

    def tmouse(self, msg, wp, x, y, hwnd=0, wait=0.4, focus=False):
        """one mouse message through the timer proc (works in modal loops); lParam = client (x, y)"""
        v = self.TV[self.game]
        self.m.write(v + 36, struct.pack('<I', hwnd))
        self.m.write(v + 40, struct.pack('<I', 1 if focus else 0))
        self.m.write(v, struct.pack('<5I', msg, wp, (y << 16) | (x & 0xFFFF), x, y))
        self.m.write(v + 20, struct.pack('<I', 1))
        time.sleep(wait)

    def tclick(self, x, y, wait=0.4):
        self.tmouse(WM_MOUSEMOVE, 0, x, y, wait=0.2)
        self.tmouse(WM_LBUTTONDOWN, 1, x, y, wait=0.2)
        self.tmouse(WM_LBUTTONUP, 0, x, y, wait=wait)

    def tdbl(self, x, y, wait=0.5):
        self.tmouse(WM_MOUSEMOVE, 0, x, y, wait=0.2)
        self.tmouse(WM_LBUTTONDOWN, 1, x, y, wait=0.1)
        self.tmouse(WM_LBUTTONUP, 0, x, y, wait=0.1)
        self.tmouse(WM_LBUTTONDBLCLK, 1, x, y, wait=0.1)
        self.tmouse(WM_LBUTTONUP, 0, x, y, wait=wait)

    def twheel(self, x, y, delta, wait=0.5):
        wp = (delta & 0xFFFF) << 16
        self.tmouse(WM_MOUSEWHEEL, wp, x, y, wait=wait)
