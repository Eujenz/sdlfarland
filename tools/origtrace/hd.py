"""Hidden-desktop launcher + keyboard driver for DOSBox-Daum (stdlib + ctypes only).

Every DOSBox instance gets its own Win32 desktop (name "ot_<tag>") created with CreateDesktop, so its windows never
appear on the owner's screen; keystrokes are PostMessage'd (WM_KEYDOWN/UP) to the SDL window, the real keyboard/mouse
are never touched.  Port of out/dosref_c/hd.ps1 (token syntax kept: ENTER, A+D, C+F5, WAIT500 ...)."""
import ctypes
import ctypes.wintypes as W
import os
import time

u32 = ctypes.WinDLL('user32', use_last_error=True)
k32 = ctypes.WinDLL('kernel32', use_last_error=True)

GENERIC_ALL = 0x10000000
WM_KEYDOWN, WM_KEYUP = 0x100, 0x101


class STARTUPINFOW(ctypes.Structure):
    _fields_ = [('cb', W.DWORD), ('lpReserved', W.LPWSTR), ('lpDesktop', W.LPWSTR), ('lpTitle', W.LPWSTR),
                ('dwX', W.DWORD), ('dwY', W.DWORD), ('dwXSize', W.DWORD), ('dwYSize', W.DWORD),
                ('dwXCountChars', W.DWORD), ('dwYCountChars', W.DWORD), ('dwFillAttribute', W.DWORD),
                ('dwFlags', W.DWORD), ('wShowWindow', W.WORD), ('cbReserved2', W.WORD), ('lpReserved2', ctypes.c_void_p),
                ('hStdInput', W.HANDLE), ('hStdOutput', W.HANDLE), ('hStdError', W.HANDLE)]


class PROCESS_INFORMATION(ctypes.Structure):
    _fields_ = [('hProcess', W.HANDLE), ('hThread', W.HANDLE), ('dwProcessId', W.DWORD), ('dwThreadId', W.DWORD)]


u32.CreateDesktopW.restype = W.HANDLE
u32.CreateDesktopW.argtypes = [W.LPCWSTR, W.LPCWSTR, ctypes.c_void_p, W.DWORD, W.DWORD, ctypes.c_void_p]
u32.OpenDesktopW.restype = W.HANDLE
u32.OpenDesktopW.argtypes = [W.LPCWSTR, W.DWORD, W.BOOL, W.DWORD]
u32.CloseDesktop.argtypes = [W.HANDLE]
WNDENUMPROC = ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
u32.EnumDesktopWindows.argtypes = [W.HANDLE, WNDENUMPROC, W.LPARAM]
u32.GetWindowThreadProcessId.argtypes = [W.HWND, ctypes.POINTER(W.DWORD)]
u32.GetClassNameW.argtypes = [W.HWND, W.LPWSTR, ctypes.c_int]
u32.PostMessageW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM]
u32.MapVirtualKeyW.argtypes = [W.UINT, W.UINT]
k32.CreateProcessW.argtypes = [W.LPCWSTR, W.LPWSTR, ctypes.c_void_p, ctypes.c_void_p, W.BOOL, W.DWORD, ctypes.c_void_p,
                               W.LPCWSTR, ctypes.POINTER(STARTUPINFOW), ctypes.POINTER(PROCESS_INFORMATION)]
k32.CloseHandle.argtypes = [W.HANDLE]
k32.WaitForSingleObject.argtypes = [W.HANDLE, W.DWORD]
k32.TerminateProcess.argtypes = [W.HANDLE, W.UINT]

VK = {'ENTER': 0x0D, 'ESC': 0x1B, 'SPACE': 0x20, 'TAB': 0x09, 'LEFT': 0x25, 'UP': 0x26, 'RIGHT': 0x27, 'DOWN': 0x28,
      'BS': 0x08, 'CTRL': 0x11, 'ALT': 0x12, 'SHIFT': 0x10, 'HOME': 0x24, 'END': 0x23, 'PGUP': 0x21, 'PGDN': 0x22,
      'INS': 0x2D, 'DEL': 0x2E}
for _i in range(1, 13):
    VK['F%d' % _i] = 0x6F + _i
for _i in range(10):
    VK['N%d' % _i] = 0x60 + _i          # numpad
EXT = {0x25, 0x26, 0x27, 0x28, 0x2D, 0x2E, 0x24, 0x23, 0x21, 0x22}
MODS = {'C': 0x11, 'A': 0x12, 'S': 0x10}


def vk_of(name):
    if name in VK:
        return VK[name]
    if len(name) == 1:
        return ord(name.upper())
    raise ValueError('unknown key ' + name)


class Desktop:
    """A private desktop + the DOSBox process started on it."""

    def __init__(self, tag):
        self.name = 'ot_' + tag
        self.hdesk = None
        self.pid = 0
        self.hproc = None

    def start(self, exe, args, cwd):
        d = u32.OpenDesktopW(self.name, 0, False, GENERIC_ALL)
        if not d:
            d = u32.CreateDesktopW(self.name, None, None, 0, GENERIC_ALL, None)
        if not d:
            raise OSError('CreateDesktop failed %d' % ctypes.get_last_error())
        self.hdesk = d
        si = STARTUPINFOW()
        si.cb = ctypes.sizeof(si)
        si.lpDesktop = self.name
        pi = PROCESS_INFORMATION()
        old = os.environ.get('SDL_VIDEODRIVER')
        os.environ['SDL_VIDEODRIVER'] = 'windib'
        try:
            ok = k32.CreateProcessW(None, '"%s" %s' % (exe, args), None, None, False, 0, None, cwd, ctypes.byref(si),
                                    ctypes.byref(pi))
        finally:
            if old is None:
                os.environ.pop('SDL_VIDEODRIVER', None)
            else:
                os.environ['SDL_VIDEODRIVER'] = old
        if not ok:
            raise OSError('CreateProcess failed %d' % ctypes.get_last_error())
        self.pid = pi.dwProcessId
        self.hproc = pi.hProcess
        k32.CloseHandle(pi.hThread)
        return self.pid

    def attach(self, pid):
        """Drive an already running instance (started by another process) on this desktop."""
        if not self.name.startswith('ot_'):
            raise OSError('refusing foreign desktop ' + self.name)
        self.hdesk = u32.OpenDesktopW(self.name, 0, False, GENERIC_ALL)
        if not self.hdesk:
            raise OSError('OpenDesktop %s failed' % self.name)
        self.pid = pid

    def windows(self):
        out = []

        def cb(h, l):
            out.append(h)
            return True
        u32.EnumDesktopWindows(self.hdesk, WNDENUMPROC(cb), 0)
        res = []
        for h in out:
            pid = W.DWORD()
            u32.GetWindowThreadProcessId(h, ctypes.byref(pid))
            if pid.value == self.pid:
                buf = ctypes.create_unicode_buffer(128)
                u32.GetClassNameW(h, buf, 128)
                res.append((h, buf.value))
        return res

    def sdl_window(self):
        for h, c in self.windows():
            if c.startswith('SDL'):
                return h
        return None

    def grab(self, path):
        """PrintWindow of the DOSBox window into a PNG (no key reaches the guest, unlike the Ctrl+F5 capture)"""
        from PIL import Image
        h = self.sdl_window()
        if not h:
            return False
        g32 = ctypes.windll.gdi32
        r = W.RECT()
        u32.GetClientRect(h, ctypes.byref(r))
        w, hh = r.right, r.bottom
        wdc = u32.GetDC(h)
        mdc = g32.CreateCompatibleDC(wdc)
        bmp = g32.CreateCompatibleBitmap(wdc, w, hh)
        g32.SelectObject(mdc, bmp)
        ok = u32.PrintWindow(h, mdc, 3)          # PW_CLIENTONLY | PW_RENDERFULLCONTENT
        buf = ctypes.create_string_buffer(w * hh * 4)
        bi = (ctypes.c_uint32 * 10)(40, w, (-hh) & 0xffffffff, 1 | (32 << 16), 0, 0, 0, 0, 0, 0)
        g32.GetDIBits(mdc, bmp, 0, hh, buf, bi, 0)
        g32.DeleteObject(bmp)
        g32.DeleteDC(mdc)
        u32.ReleaseDC(h, wdc)
        Image.frombuffer('RGB', (w, hh), buf.raw, 'raw', 'BGRX', 0, 1).save(path)
        return bool(ok)

    def _key(self, h, vk, up):
        sc = u32.MapVirtualKeyW(vk, 0)
        lp = 1 | (sc << 16)
        if up:
            lp |= 0xC0000000
        if vk in EXT:
            lp |= 1 << 24
        u32.PostMessageW(h, WM_KEYUP if up else WM_KEYDOWN, vk, lp)

    def key(self, tok, hold=0.08):
        """One token like 'ENTER', 'A+D', 'C+F5' (modifiers held around the key)."""
        h = self.sdl_window()
        if not h:
            raise RuntimeError('no SDL window')
        mods = []
        while len(tok) > 2 and tok[1] == '+' and tok[0] in MODS:
            mods.append(MODS[tok[0]])
            tok = tok[2:]
        vk = vk_of(tok)
        for m in mods:
            self._key(h, m, False)
            time.sleep(0.04)
        self._key(h, vk, False)
        time.sleep(hold)
        self._key(h, vk, True)
        for m in reversed(mods):
            time.sleep(0.04)
            self._key(h, m, True)

    def keys(self, seq, gap=0.15):
        for t in seq.split():
            if t.startswith('WAIT'):
                time.sleep(int(t[4:]) / 1000.0)
            else:
                self.key(t)
                time.sleep(gap)

    def hold(self, name):
        h = self.sdl_window()
        if h:
            self._key(h, vk_of(name), False)

    def release(self, name):
        h = self.sdl_window()
        if h:
            self._key(h, vk_of(name), True)

    def alive(self):
        return bool(self.hproc) and k32.WaitForSingleObject(self.hproc, 0) == 0x102

    def kill(self):
        if self.hproc:
            k32.TerminateProcess(self.hproc, 1)
            k32.WaitForSingleObject(self.hproc, 5000)
            k32.CloseHandle(self.hproc)
            self.hproc = None
        if self.hdesk:
            u32.CloseDesktop(self.hdesk)
            self.hdesk = None
