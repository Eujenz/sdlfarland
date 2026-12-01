"""Keyboard battle helpers for the ORIGINAL (FS2 addresses): tile cursor 0x46f200/0x46f204 (i32 x, y; verified live: arrows change
them, F8 / Enter use them), UI state word 0x46f1d8.  Keys are PostMessage'd and sometimes lost right after an idle period, so every
step re-reads the cursor and repeats."""
import struct
import time

CUR = 0x46f200
UI = 0x46f1d8


class Kbd:
    def __init__(self, desk, mem):
        self.d, self.m = desk, mem

    def cursor(self):
        return struct.unpack('<ii', self.m.read(CUR, 8))

    def ui(self):
        return self.m.u16(UI)

    def press(self, k, wait=0.5):
        self.d.keys(k)
        time.sleep(wait)

    def goto(self, tx, ty, tries=40):
        """Move the tile cursor to (tx, ty) with arrow keys; returns True when it stands there."""
        for _ in range(tries):
            x, y = self.cursor()
            if (x, y) == (tx, ty):
                return True
            if x != tx:
                k = 'RIGHT' if tx > x else 'LEFT'
            else:
                k = 'DOWN' if ty > y else 'UP'
            self.press(k, 0.45)
            if self.cursor() == (x, y):          # lost key or blocked: try the other axis once
                if y != ty and x != tx:
                    self.press('DOWN' if ty > y else 'UP', 0.45)
        return self.cursor() == (tx, ty)
