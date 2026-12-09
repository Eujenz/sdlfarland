#!/usr/bin/env python3
"""Extract compact UI-atom geometry from the original-game captures into tests/data/ui_atoms.txt (coverage audit G3).

The captures (DOSBox screenshots of the original, 640x480, DAC-corrected; NOT in the repository: out/dosref/compare and
manual_verify) are read ONCE; the repository keeps only this small table.  tests/ui_atom_test.c renders the same atoms with the
port, in-process, and checks them against the table.

    python tools/extract_ui_profiles.py CAPTURE_ROOT [--out tests/data/ui_atoms.txt]

CAPTURE_ROOT = the port's `out/dosref/compare` folder.  Which panel is the original: state*.png are [port | original] (the right one has
the DOSBox mouse pointer), v7v8/*_orig_port_diff.png are [original | port | diff], *_original.png are whole originals.

Pixels are classified into Win95 chrome classes by colour (the capture's 6-bit DAC gives 0xFC for white):
    K black, D dark grey (0x80), L light grey (0xC0), W white, N navy (title bar)
Table lines (one atom per `atom` header, coordinates absolute in the 640x480 screen):
    atom NAME GAME SOURCE x y w h     the cut-out rectangle the rest refers to
    rect C x y w h                    a solid rectangle of class C (frame lines are 1 px wide ones), only those with a side >= MINSIDE
    mask x y w h                      pixels set to 'no class' before anything is extracted (the mouse pointer of the capture, caption text)
    ignore x y w h                    zone where rectangles inside it are NOT compared (portraits, sprites)
    kignore x y w h                   zone where only black (K) rectangles are not compared (text strokes: the capture's data differs, the frames in it still count)
    tzone x y w h                     a text zone; the `text` lines after it are its bands
    text x0 y0 x1 y1                  ink bounding box (black / dark pixels) of one text band: rows with ink, separated by an empty row
    bar hp x y len rows               the green HP bar fill: first column / row, length, number of rows that carry it
"""
import argparse
import os
import sys

import numpy as np
from PIL import Image

MINSIDE = 8


def classify(im):
    a = im.astype(int)
    r, g, b = a[..., 0], a[..., 1], a[..., 2]
    cls = np.full(r.shape, ord('.'), dtype=np.uint8)
    grey = (abs(r - g) <= 6) & (abs(g - b) <= 6)
    cls[grey & (r <= 0x30)] = ord('K')
    cls[grey & (r >= 0x70) & (r <= 0x90)] = ord('D')
    cls[grey & (r >= 0xB8) & (r <= 0xC8)] = ord('L')
    cls[grey & (r >= 0xF0)] = ord('W')
    cls[(r <= 0x20) & (g <= 0x20) & (b >= 0x70) & (b <= 0xD0)] = ord('N')
    return cls


def apply_mask(cls, masks):
    for mx, my, mw, mh in masks:
        cls[my:my + mh, mx:mx + mw] = ord('.')


def rects(cls, x0, y0, w, h, ignore, classes="KDWN"):
    """maximal row runs (>= MINSIDE) merged vertically into rectangles; runs inside an ignore zone are dropped."""
    sub = cls[y0:y0 + h, x0:x0 + w]
    out = []
    open_r = {}
    for y in range(h):
        seen = set()
        x = 0
        while x < w:
            c = sub[y, x]
            if chr(c) in classes:
                e = x
                while e < w and sub[y, e] == c:
                    e += 1
                ln = e - x
                if ln >= MINSIDE:
                    key = (x, ln, c)
                    seen.add(key)
                    if key in open_r:
                        open_r[key][3] += 1
                    else:
                        open_r[key] = [x, y, ln, 1, c]
                x = e
            else:
                x += 1
        for key in list(open_r):
            if key not in seen:
                out.append(open_r.pop(key))
    out += list(open_r.values())
    # vertical lines: columns of height >= MINSIDE that are not part of a wide rect
    res = []
    for x, y, ln, hh, c in out:
        res.append((chr(c), x0 + x, y0 + y, ln, hh))
    covered = np.zeros((h, w), bool)
    for c, x, y, ww, hh in res:
        covered[y - y0:y - y0 + hh, x - x0:x - x0 + ww] = True
    for x in range(w):
        y = 0
        while y < h:
            c = sub[y, x]
            if chr(c) in classes and not covered[y, x]:
                e = y
                while e < h and sub[e, x] == c and not covered[e, x]:
                    e += 1
                if e - y >= MINSIDE:
                    res.append((chr(c), x0 + x, y0 + y, 1, e - y))
                y = e
            else:
                y += 1
    def inside_ignore(r):
        c, x, y, ww, hh = r
        for z in ignore:
            ix, iy, iw, ih = z[:4]
            if len(z) > 4 and c != 'K':
                continue
            if x >= ix and y >= iy and x + ww <= ix + iw and y + hh <= iy + ih:
                return True
        return False
    return sorted((r for r in res if not inside_ignore(r)), key=lambda r: (r[2], r[1], r[0]))


def text_bands(cls, im, x0, y0, w, h, minrow=1):
    """rows with dark ink (K / D) in the zone, grouped into bands separated by an empty row; returns (x0, y0, x1, y1) boxes."""
    sub = cls[y0:y0 + h, x0:x0 + w]
    ink = (sub == ord('K')) | (sub == ord('D'))
    rows = ink.sum(axis=1)
    bands = []
    y = 0
    while y < h:
        if rows[y] >= minrow:
            e = y
            while e < h and rows[e] >= minrow:
                e += 1
            cols = np.where(ink[y:e].any(axis=0))[0]
            bands.append((x0 + int(cols[0]), y0 + y, x0 + int(cols[-1]), y0 + e - 1))
            y = e
        else:
            y += 1
    return bands


def green_bars(im, x0, y0, w, h):
    """horizontal runs of the HP / MP bar fill colours (green / blue) >= 12 px; returns (x, y, len, kind)."""
    a = im[y0:y0 + h, x0:x0 + w].astype(int)
    r, g, b = a[..., 0], a[..., 1], a[..., 2]
    green = (g > r + 40) & (g > b + 40)
    blue = (b > r + 60) & (b > g + 20)
    out = []
    for kind, m in (("hp", green), ("mp", blue)):
        for y in range(h):
            x = 0
            while x < w:
                if m[y, x]:
                    e = x
                    while e < w and m[y, e]:
                        e += 1
                    if e - x >= 12:
                        out.append((x0 + x, y0 + y, e - x, kind))
                    x = e
                else:
                    x += 1
    return out


def load(path, panel):
    im = Image.open(path).convert('RGB')
    w = im.size[0]
    if w > 640:
        off = panel * (644 if w == 1284 else 640)
        im = im.crop((off, 0, off + 640, 480))
    return np.asarray(im)


# (name, game, file under CAPTURE_ROOT, panel, x, y, w, h, masks, ignore zones, text zones)
ATOMS = [
    ("popup_f8", 1, "f8_popup_at_pointer_original.png", 0, 318, 238, 186, 170,
     [(318, 238, 18, 22)], [(344, 246, 130, 156)], [(344, 246, 130, 156), (480, 258, 18, 24)]),
    ("yesno_endturn", 1, "yesno_endturn_original.png", 0, 202, 172, 238, 112,
     [(206, 175, 80, 20), (318, 238, 20, 28), (436, 172, 4, 112)], [(214, 200, 60, 70), (284, 200, 150, 36)], [(284, 200, 150, 36)]),
    # the right-hand unit panel of the F8 capture (the popup covers the panel's upper left: masked); only the HP bar and the text are
    # compared (the white-on-texture text and the ornate frame art are not made of chrome-class colours: not covered)
    ("hud_panel_right", 1, "f8_popup_at_pointer_original.png", 0, 352, 376, 288, 104,
     [(352, 376, 150, 33), (318, 238, 18, 22)], [(352, 376, 288, 104)], []),
    # the four F2 roster pages (v7v8 panel 0 = original).  The capture's party and the test's differ: portraits and sprites are ignored, the
    # text strokes (K) of the list and of the page are not compared, the frames and bevels around them are.  The caption text is masked.
    ("roster_stats", 1, "v7v8/roster_stats_orig_port_diff.png", 0, 14, 10, 624, 436,
     [(316, 236, 22, 26), (20, 14, 56, 16)], [(24, 34, 62, 396), (88, 34, 232, 396, "k"), (338, 60, 190, 172), (336, 238, 240, 170, "k")], []),
    ("roster_equip", 1, "v7v8/roster_equip_orig_port_diff.png", 0, 14, 10, 624, 436,
     [(316, 236, 22, 26), (20, 14, 56, 16)], [(24, 34, 62, 396), (88, 34, 232, 396, "k"), (336, 60, 240, 340, "k")], []),
    ("roster_skill", 1, "v7v8/roster_skill_orig_port_diff.png", 0, 14, 10, 624, 436,
     [(316, 236, 22, 26), (20, 14, 56, 16)], [(24, 34, 62, 396), (88, 34, 232, 396, "k"), (336, 60, 240, 340, "k")], []),
    ("roster_items", 1, "v7v8/roster_items_orig_port_diff.png", 0, 14, 10, 624, 436,
     [(316, 236, 22, 26), (20, 14, 56, 16)], [(24, 34, 62, 396), (88, 34, 232, 396, "k"), (336, 60, 240, 340, "k")], []),
    # the save list with 30 empty slots (v7v8 ingame_save panel 0 = original): list text is not compared, frames / bevels / buttons are
    ("slots_save", 1, "v7v8/ingame_save_orig_port_diff.png", 0, 106, 38, 430, 380,
     [(316, 236, 22, 26), (108, 44, 60, 16)], [(118, 68, 392, 296, "k")], []),
    # recaptured 2026-12-10 with the reference driver (out/origtrace/uicap.py, the FS1 original SAVE files injected): the save list with used slots (row 3 selected) and the overwrite ask
    # (the same dialog 126 frame as the end-turn box, two message lines; the save list shows behind it: its strips outside the window are masked)
    ("slots_save_used", 1, "save_used_row3_original.png", 0, 106, 38, 430, 380,
     [(316, 236, 22, 26), (108, 44, 60, 16), (106, 38, 6, 380)], [(118, 68, 392, 296, "k")], [(118, 68, 392, 296)]),
    ("slots_load_used", 1, "load_used_row3_original.png", 0, 106, 38, 430, 380,
     [(316, 236, 22, 26), (108, 44, 60, 16), (106, 38, 6, 380)], [(118, 68, 392, 296, "k")], [(118, 68, 392, 296)]),
    ("yesno_overwrite", 1, "save_overwrite_original.png", 0, 202, 172, 238, 112,
     [(206, 175, 80, 20), (318, 238, 20, 28), (436, 172, 4, 112), (202, 172, 2, 112)], [(214, 200, 60, 70), (284, 200, 150, 36)], [(284, 200, 150, 36)]),
    # FS2 (the town F2 roster stat page and the save list; v7v8 panel 0 = original).  The unit rows and the stat text are not compared; the 移動 button (greyed in the town) is masked
    ("roster_stats_fs2", 2, "v7v8/fs2_town_f2_orig_port_diff.png", 0, 46, 6, 552, 440,
     [(316, 236, 22, 26), (56, 14, 56, 16), (356, 406, 90, 30)], [(56, 34, 272, 400), (338, 60, 240, 176), (336, 238, 240, 170, "k")], []),
    ("slots_save_fs2", 2, "v7v8/fs2_town_save_orig_port_diff.png", 0, 64, 40, 512, 380,
     [(316, 236, 22, 26), (70, 48, 60, 16)], [(88, 68, 448, 296)], []),
]
BARS = {"hud_panel_right"}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("root")
    ap.add_argument("--out", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tests", "data", "ui_atoms.txt"))
    a = ap.parse_args()
    lines = ["# UI atom geometry extracted from the original's captures by tools/extract_ui_profiles.py (see its header for the format)"]
    for name, game, fn, panel, x, y, w, h, masks, ign, txt in ATOMS:
        p = os.path.join(a.root, fn)
        if not os.path.exists(p):
            print("missing capture:", p)
            continue
        im = load(p, panel)
        cls = classify(im)
        apply_mask(cls, masks)
        lines.append("atom %s %d %s %d %d %d %d" % (name, game, fn, x, y, w, h))
        for mx, my, mw, mh in masks:
            lines.append("mask %d %d %d %d" % (mx, my, mw, mh))
        for z in ign:
            lines.append("%s %d %d %d %d" % ("kignore" if len(z) > 4 else "ignore", z[0], z[1], z[2], z[3]))
        for c, rx, ry, rw, rh in rects(cls, x, y, w, h, ign):
            lines.append("rect %s %d %d %d %d" % (c, rx, ry, rw, rh))
        for tx, ty, tw, th in txt:
            lines.append("tzone %d %d %d %d" % (tx, ty, tw, th))
            for b in text_bands(cls, im, tx, ty, tw, th):
                lines.append("text %d %d %d %d" % b)
        if name in BARS:
            gb = [b for b in green_bars(im, x, y, w, h) if b[3] == "hp"]
            if gb:
                first = gb[0]
                rows = sum(1 for b in gb if b[0] == first[0] and b[2] == first[2])
                lines.append("bar hp %d %d %d %d" % (first[0], first[1], first[2], rows))
    open(a.out, "w", newline="\n").write("\n".join(lines) + "\n")
    print("\n".join(lines))


if __name__ == "__main__":
    sys.exit(main())
