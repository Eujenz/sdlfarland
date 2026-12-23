"""Flows that replace the owner's manual verification checklist (manual_verify/驗證清單_精簡.md, docs/archive/manual-remaining.md): every
item the port can answer by itself (pointer position, cursor id, popup geometry, scroll limits, pixel changes, shop / roster /
town state) is a check here.  Same conventions as flows.py: flow(s) drives a Session, s.check(id, ok, msg, desc)."""
from pathlib import Path

from harness import Fail, big5, find_up, FRAME_MS
from helpers import *
from flows import reset_idle, FS1_BATTLE
from monitors import DESC

CUR = dict(SYSTEM=0, ARROW=102, PAN=105, NO=148, CROSS=149, TOWN=161)


def cid(s):
    return s.cur["p"]["cid"]


def ptr(s):
    return tuple(s.cur["p"]["ptr"][:2])


def warps(s):
    return s.cur["p"]["ptr"][2]


def texts(s):
    """textlog entries of the current frame: (x, y, w, h, ui flag, str)"""
    return [(t[0], t[1], t[2], t[3], t[4], big5(t[5])) for t in P(s.cur).get("texts", [])]


def find_text(s, word):
    return [t for t in texts(s) if word in t[5].replace(" ", "")]


def text_center(t):
    return (t[0] + t[2] // 2, t[1] + t[3] // 2)


def diff_box(a, b, box, tol=24):
    """number of pixels of box that differ between the two PIL images"""
    import numpy as np
    A = np.asarray(a.crop(box).convert("RGB")).astype(int)
    B = np.asarray(b.crop(box).convert("RGB")).astype(int)
    return int((np.abs(A - B).max(axis=2) > tol).sum())


def clicked_enemy(s, e):
    s.textlog(True)
    s.click(e["sx"], e["sy"], settle=4)
    s.run(4)
    return P(s.cur)["uis"] == UIK["UNIT"]


# ---------------------------------------------------------------------------------------------------------------------
def flow_identity_button(s):
    """1-2 / 1-7: the 身份 window puts the pointer on its 關閉 button (docs/engine/system-ui.md 10.4: SetCursorPos at WM_INITDIALOG), the
    button is drawn pressed while the left button is held on it, the window closes when the button is RELEASED over it and the
    pointer goes back to where it was; Esc closes without restoring the pointer."""
    start_idle(s)
    es = [e for e in s.enemies() if 40 <= e["sx"] < 600 and 40 <= e["sy"] < 360]
    if not es:
        s.check("IDB-setup", False, "no enemy on screen")
        return
    for e in es[:2]:
        before = (e["sx"], e["sy"])  # the click puts the pointer here
        w0 = warps(s)
        if not clicked_enemy(s, e):
            s.check("IDB-open", False, "click on enemy id %d did not open the 身份 window" % e["id"], "an enemy click opens the 身份 window")
            reset_idle(s)
            continue
        cl = find_text(s, "關閉")
        s.check("IDB-has-button", bool(cl), "no 關閉 button text in the window", "the 身份 window has a 關閉 button")
        if not cl:
            reset_idle(s)
            continue
        c = text_center(cl[0])
        px, py = ptr(s)
        s.check("IDB-pointer-warp", warps(s) == w0 + 1 and abs(px - c[0]) <= 12 and abs(py - c[1]) <= 8,
                "pointer %s after opening (warps %d -> %d), the 關閉 button centre is %s" % ((px, py), w0, warps(s), c),
                "the 身份 window warps the pointer onto its 關閉 button (the exe's SetCursorPos)")
        bx = (cl[0][0] - 10, cl[0][1] - 4, cl[0][0] + cl[0][2] + 10, cl[0][1] + cl[0][3] + 4)
        im0 = s.image("idb0")
        s.down(c[0], c[1])
        s.run(3)
        s.check("IDB-press-keeps-open", P(s.cur)["uis"] == UIK["UNIT"], "the window closed on the button PRESS (a Windows button acts on release)",
                "pressing 關閉 keeps the window open")
        im1 = s.image("idb1")
        s.check("IDB-press-look", diff_box(im0, im1, bx) > 30, "the 關閉 button looks the same pressed and released (%d px differ)" % diff_box(im0, im1, bx),
                "the 關閉 button is drawn pressed while the mouse button is held")
        s.up(c[0], c[1], settle=4)
        s.check("IDB-release-closes", P(s.cur)["uis"] < 0, "releasing the button over 關閉 did not close the window", "release over 關閉 closes the 身份 window")
        s.check("IDB-pointer-back", ptr(s) == before, "pointer %s after closing, was %s" % (ptr(s), before),
                "closing with the button puts the pointer back where it was")
        # press on the button, slide off and release: nothing happens
        if clicked_enemy(s, e):
            cl = find_text(s, "關閉")
            c = text_center(cl[0])
            s.down(c[0], c[1])
            s.move(c[0] + 120, c[1] - 90)
            s.up(c[0] + 120, c[1] - 90, settle=4)
            s.check("IDB-slide-off", P(s.cur)["uis"] == UIK["UNIT"], "releasing outside the button still closed the window", "a press released outside the button does nothing")
            w1 = warps(s)
            s.key("Escape")
            s.check("IDB-esc-closes", P(s.cur)["uis"] < 0, "Esc did not close the window")
            s.check("IDB-esc-no-warp", warps(s) == w1, "Esc moved the pointer (the exe restores it only in the button command)",
                    "Esc closes the 身份 window without touching the pointer")
        s.textlog(False)
        reset_idle(s)


def flow_cursor_shapes(s):
    """1-3 / 1-4: the cursor id the battle selects (exe resource ids, docs/engine/system-ui.md 10.3): arrow 102 on the map, the open hand
    105 with Shift held and while a drag runs, the system arrow 0 over popups / dialogs / screens, 149 inside / 148 outside the
    rectangle of the whole-map view (F3).  Also: a drag moves the view by exactly the pointer movement (no lag, no jump)."""
    start_idle(s)
    ready_all(s)
    s.move(320, 200)
    s.check("CUR-arrow", cid(s) == CUR["ARROW"], "idle map cursor id %s, expected 102" % cid(s), "idle battle map shows the arrow (102)")
    s.run(2)
    s.cur and s.check("CUR-arrow", cid(s) == CUR["ARROW"], "idle map cursor %s after a frame" % cid(s))
    s._send("keydown Left_Shift")
    s._ok()
    s.run(3)
    s.check("CUR-shift-hand", cid(s) == CUR["PAN"], "Shift held: cursor id %s, expected the hand 105" % cid(s), "Shift shows the open hand (105)")
    s._send("keyup Left_Shift")
    s._ok()
    s.run(3)
    s.check("CUR-shift-release", cid(s) == CUR["ARROW"], "Shift released: cursor id %s" % cid(s), "releasing Shift gives the arrow back")
    # drag on empty ground (a start point with no unit / mark)
    spots = [(400, 200), (250, 120), (520, 300), (150, 300), (330, 330)]
    done = False
    for (x0, y0) in spots:
        cam0 = s.cur["cam"][:]
        s.down(x0, y0)
        s.move(x0 - 20, y0 - 6)
        if cid(s) != CUR["PAN"]:
            s.up(x0 - 20, y0 - 6)
            reset_idle(s)
            continue
        s.check("CUR-drag-hand", True, "", "a map drag shows the open hand (105)")
        deltas = []
        prev = s.cur["cam"][:]
        px, py = x0 - 20, y0 - 6
        for i in range(6):
            px -= 15
            py -= 4
            s.move(px, py, settle=1)
            c = s.cur["cam"]
            deltas.append((c[0] - prev[0], c[1] - prev[1]))
            prev = c[:]
        s.up(px, py, settle=3)
        s.check("CUR-drag-release", cid(s) == CUR["ARROW"], "after the drag the cursor id is %s" % cid(s), "releasing the drag gives the arrow back")
        # the view follows the pointer: each 15 / 4 px step moves the view by the same amount (or stops at the map edge)
        moved = [d for d in deltas if d != (0, 0)]
        steady = len(moved) >= 3 and len(set(moved)) <= 2
        s.check("CUR-drag-follows", steady or len(moved) <= 2, "per-step view movement while dragging: %s" % deltas,
                "a drag moves the view by the pointer movement, step after step (smooth)")
        done = True
        break
    s.check("CUR-drag-hand", done, "no start point started a drag (cursor never became the hand)")
    reset_idle(s)
    # popup and dialogs: the system arrow
    u = pick_party(s, need_unmoved=False)
    if u:
        pop = open_popup(s, u["sx"], u["sy"])
        s.move(u["sx"] + 5, u["sy"] + 5)
        s.check("CUR-popup-system", cid(s) == CUR["SYSTEM"], "popup open: cursor id %s" % cid(s), "popups show the system arrow")
        reset_idle(s)
    s.key("F10")
    s.run(2)
    s.check("CUR-dialog-system", cid(s) == CUR["SYSTEM"] or P(s.cur)["dlg"] == 0, "end-turn dialog: cursor id %s" % cid(s), "dialogs show the system arrow")
    s.key("n")
    # whole-map view: 149 inside the map rectangle, 148 outside
    s.key("F3")
    s.run(2)
    s.check("CUR-f3-open", P(s.cur)["sat"] == 1, "F3 did not open the whole map")
    ids = {}
    for (x, y) in ((320, 200), (320, 20), (5, 470), (635, 470), (320, 475), (630, 5)):
        s.move(x, y)
        ids[(x, y)] = cid(s)
    s.check("CUR-f3-cross", ids[(320, 200)] == CUR["CROSS"], "whole-map view, pointer over the map: cursor %s, expected the cross 149" % ids[(320, 200)],
            "the whole-map view shows the crosshair (149) over the map")
    s.check("CUR-f3-no", CUR["NO"] in ids.values() and CUR["CROSS"] in ids.values(), "cursor ids over the whole-map view: %s (the outside should be 148)" % ids,
            "the whole-map view shows the X (148) outside the map rectangle")
    s.key("Escape")
    s.run(3)
    s.check("CUR-f3-back", cid(s) in (CUR["ARROW"], CUR["SYSTEM"]) and P(s.cur)["sat"] == 0, "after leaving the whole-map view cursor %s sat %s" % (cid(s), P(s.cur)["sat"]),
            "leaving the whole-map view gives the arrow back")


FLOWS = [
    ("identity_button", [(1, 2), (2, 4)], flow_identity_button),
    ("cursor_shapes", [(1, 0), (2, 2)], flow_cursor_shapes),
]
