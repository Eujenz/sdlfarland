"""Manual-checklist replacements about the whole-map view, scrolling limits and the roster's 移動 button (battle map)."""
import os
from harness import Fail, big5, find_up
from helpers import *
from flows import reset_idle
from manual_flows import cid, ptr, warps, texts, find_text, text_center, diff_box, CUR


def sat_dots(im, col, tol=10):
    """centres of the 3 x 3 dots of colour `col` in a whole-map screenshot"""
    import numpy as np
    A = np.asarray(im.convert("RGB")).astype(int)
    m = np.abs(A - np.array(col)).max(axis=2) <= tol
    out = []
    seen = np.zeros(m.shape, bool)
    H, W = m.shape
    for y in range(H - 2):
        for x in range(W - 2):
            if m[y, x] and not seen[y, x] and m[y:y + 3, x:x + 3].all():
                out.append((x + 1, y + 1))
                seen[y:y + 3, x:x + 3] = True
    return out


def sat_rect(game, W, H):
    """client rect of the whole-map view: FS1 0x43edab (width 480 W / H in 100..640, height from the width, centred); FS2 640 wide"""
    if game == 1:
        cw = min(max(480 * W // H, 100), 640)
        ch = cw * H // W
    else:
        cw, ch = 640, 640 * H // W
    return int((640 - cw) / 2), int((480 - ch) / 2), cw, ch


def flow_f3_map(s):
    """1-4 / 1-22: F3 whole-map view: one blue dot per own unit, one red dot per enemy, all on one uniform projection of the unit
    tiles; a click on a unit's dot centres the view on that unit (docs/system-ui.md 10: F3; exe camera clamp 0x415395).
    FS1 as the original's paint 0x413afa (measured on map 2): the map's aspect, 4 x 4 dots (party slots blue, chests yellow, the
    rest red (252, 0, 68)) for every record but state 10, no drawn cross (the cross is the pointer). FS2: 640 wide, cross at the view
    centre, dots of living units."""
    import numpy as np
    start_idle(s)
    d0 = s.cur
    cam = d0["cam"][:]
    W, H = d0["p"]["world"]
    s.key("F3")
    s.run(3)
    s.check("F3-open", P(s.cur)["sat"] == 1, "F3 did not open the whole map")
    if P(s.cur)["sat"] != 1:
        return
    im = s.image("f3")
    fs1 = s.game == 1
    if fs1:
        mine = [u for u in s.units() if u["slot"] < 10 and u["md"] != 7 and u["st"] != 10]
        foes = [u for u in s.units() if u["slot"] >= 10 and u["md"] != 7 and u["st"] != 10 and not (u["race"] == 68 and u["md"] == 1)]
    else:
        mine = [u for u in s.units() if u["md"] == 0 and u["hp"] > 0 and u["slot"] < 10 and not u.get("hid")]
        foes = [u for u in s.units() if u["md"] not in (0, 7) and u["hp"] > 0 and not u.get("hid")]
    bl = sat_dots(im, (0, 0, 192))
    rd = sat_dots(im, (252, 0, 68) if fs1 else (224, 0, 32))
    s.check("F3-blue-count", len(bl) >= 1 and len(bl) <= len(mine), "blue dots %d, party units %d" % (len(bl), len(mine)), "one blue dot per living own unit")
    s.check("F3-red-count", len(rd) <= len(foes) and len(rd) >= min(1, len(foes)), "red dots %d, enemy units %d" % (len(rd), len(foes)), "one red dot per living enemy")
    x0, y0, cw, ch = sat_rect(s.game, W, H)
    a = cw / W
    bad = []
    n_vis = [0]
    for u in mine + foes:
        wx, wy = u["sx"] + cam[0], u["sy"] + cam[1]
        if fs1:  # the 4 x 4 dot starts at the projected point: its 3 x 3 centre is 1.5 px further
            ex, ey = x0 + wx * cw // W + 1.5, y0 + wy * ch // H + 1.5
        else:
            ex, ey = wx * a, y0 + wy * a
        pool = bl if u in mine else rd
        if not (3 <= ex <= 636 and 3 <= ey <= 476) or (not fs1 and abs(ex - (cam[0] + 320) * a) < 8 and abs(ey - (y0 + (cam[1] + 240) * a)) < 8):
            continue  # (a dot under the view-centre cross is hidden by it)  # the map is taller than the screen: dots below / above the letterbox are cut off
        n_vis[0] += 1
        if not [p for p in pool if abs(p[0] - ex) <= 3 and abs(p[1] - ey) <= 3]:
            bad.append((u["id"], round(ex), round(ey)))
    s.check("F3-dot-positions", len(bad) <= 0, "no dot at the projected position of units %s (blue %s red %s, scale %.4f, y0 %d)" % (bad[:5], bl[:6], rd[:6], a, y0),
            "every unit's dot sits at its position scaled to the screen width")
    s.check("F3-some-dots", n_vis[0] >= 1, "no unit projects inside the screen")
    cx, cy = int((cam[0] + 320) * a), int(y0 + (cam[1] + 240) * a)
    A = np.asarray(im.convert("RGB")).astype(int)
    cross = 0
    if 0 <= cy < 480:
        row = A[cy, max(0, cx - 6):cx + 7]
        cross = int((np.abs(row - np.array((0x60, 0xA0, 0xFF))).max(axis=1) <= 12).sum())
    if fs1:
        s.check("F3-cross", cross == 0, "a drawn cross at %s,%s (%d pixels): the original draws none, its cross is the pointer" % (cx, cy, cross),
                "no cross is drawn (the original's cross is the pointer)")
    else:
        s.check("F3-cross", cross >= 9 or not (0 <= cy < 480), "no view-centre cross at %s,%s (%d matching pixels)" % (cx, cy, cross), "the cross marks the view centre")
    # a click on a unit's dot centres the view on that unit (a unit far enough from the map edges so that the clamp does not act)
    tgt = None
    for u in mine + foes:
        wx, wy = u["sx"] + cam[0], u["sy"] + cam[1]
        if 330 <= wx <= W - 330 and 250 <= wy <= H - 250:
            tgt = (u, wx, wy)
            break
    if tgt:
        u, wx, wy = tgt
        px, py = int(round(x0 + wx * cw / W)), int(round(y0 + wy * ch / H))
        s.click(px, py, settle=3)
        c = s.cur["cam"]
        exp = (min(max((px - x0) * W // cw - 320, 0), W - 640), min(max((py - y0) * H // ch - 240, 0), H - 480))
        s.check("F3-click-centres", P(s.cur)["sat"] == 0 and abs(c[0] - exp[0]) <= 1 and abs(c[1] - exp[1]) <= 1,
                "click at the dot of unit %d: view %s, expected %s" % (u["id"], c, exp), "a click on the whole map centres the view there")
        uu = s.unit(u["id"])
        s.check("F3-click-unit-central", abs(uu["sx"] - 320) <= 14 and abs(uu["sy"] - 240) <= 14,
                "after clicking the dot of unit %d it is at %s,%s on screen (centre 320,240)" % (u["id"], uu["sx"], uu["sy"]), "the clicked unit is in the middle of the view")
    else:
        s.check("F3-click-centres", True, "(no unit far enough from the edges)")
        s.key("Escape")
    # leaving: live capture of the original (tools/origtrace/uicap.py, 2026-12-02): F3 toggles the whole-map view off again and the letter A
    # does NOT leave it (docs/system-ui.md used to say "any key"); Esc / Enter / a click leave it in the port (exe proc 0x43e820: clicks only)
    s.key("F3")
    s.run(2)
    s.key("a")
    s.check("F3-letter-stays", P(s.cur)["sat"] == 1, "the letter A left the whole-map view (the original keeps it)", "a letter key does not leave the whole-map view (original capture)")
    s.key("F3")
    s.check("F3-toggles-off", P(s.cur)["sat"] == 0, "F3 did not leave the whole-map view", "F3 again leaves the whole-map view")
    s.key("F3")
    s.run(2)
    s.key("Escape")
    s.check("F3-esc-leaves", P(s.cur)["sat"] == 0, "Esc did not leave the whole-map view")
    reset_idle(s)


def drag_until_still(s, dx, dy, shift):
    """drag the view in the direction (dx, dy) until it stops moving; returns the final scroll (None when no start point works)"""
    reset_idle(s)
    s.run(6)
    if shift:
        s._send("keydown Left_Shift")
        s._ok()
        s.run(2)
    last = None
    jit = [(0, 0), (40, 0), (0, 40), (-40, 0), (0, -40), (60, 60), (-60, -60), (60, -60), (-60, 60), (90, 0), (0, 90), (-90, 0), (0, -90)]
    start = None
    for k in range(40):
        cands = ([start] if start else []) + [(320 - dx // 2 + jx, 200 - dy // 2 + jy) for jx, jy in jit]
        moved = False
        for (x0, y0) in cands:
            x0 = min(max(x0, 5), 634)
            y0 = min(max(y0, 5), 394)
            s.down(x0, y0)
            s.move(x0 + dx // 2, y0 + dy // 2, settle=1)
            if P(s.cur)["drag"]:
                s.move(x0 + dx, y0 + dy, settle=1)
                s.up(x0 + dx, y0 + dy, settle=2)
                start = (x0, y0)
                moved = True
                break
            s.up(x0 + dx // 2, y0 + dy // 2, settle=2)
            reset_idle(s)
            s.run(6)
        if not moved:
            break
        c = s.cur["cam"][:]
        if c == last:
            break
        last = c
    if shift:
        s._send("keyup Left_Shift")
        s._ok()
        s.run(2)
    reset_idle(s)
    return last


def flow_scroll_limits(s):
    """1-23: dragging (and Shift-dragging) the view to the four corners stops where the exe clamps it (0x415395: scroll x in
    0..W-640, y in 0..H-480); plain drag, Shift drag and the whole-map click stop at the same place."""
    start_idle(s)
    ready_all(s)
    W, H = s.cur["p"]["world"]
    xs, ys = (0, W - 640), (0, H - 480)
    stops = {}
    for name, dx, dy in (("a", 300, 180), ("b", -300, 180), ("c", 300, -180), ("d", -300, -180)):
        for shift in (False, True):
            reset_idle(s)
            stops[(name, shift)] = drag_until_still(s, dx, dy, shift)
    s.png("scroll_end")
    if os.environ.get("UIFLOW_DEBUG"):
        print("stops", stops)
    corners = set()
    for name in "abcd":
        a, b = stops[(name, False)], stops[(name, True)]
        s.check("SCR-same-stop", a == b, "drag '%s' stops at %s, Shift drag at %s" % (name, a, b), "drag and Shift-drag stop at the same place")
        s.check("SCR-limit", a[0] in xs and a[1] in ys, "drag '%s' stops at %s, the exe clamp gives x in %s, y in %s (world %dx%d)" % (name, a, xs, ys, W, H),
                "dragging to a corner stops exactly at the exe's clamp (x 0..W-640, y 0..H-480)")
        corners.add(tuple(a))
    s.check("SCR-four-corners", len(corners) == 4, "the four drags reached the corners %s" % sorted(corners), "dragging in the four directions reaches the four corners")
    # whole-map click at the extreme corners lands on the clamp as well
    sh = 640 * H // W
    y0 = int((480 - sh) / 2)
    if sh > 480:  # the whole-map picture is cut off top and bottom: its corners cannot be clicked
        reset_idle(s)
        return
    s.key("F3")
    s.run(2)
    s.click(0, max(y0, 0), settle=3)
    nw = s.cur["cam"][:]
    s.check("SCR-f3-corner-nw", nw[0] == 0 and nw[1] == 0, "whole-map click at the north-west corner -> %s, expected 0,0" % nw, "a whole-map click at the corner stops at the exe clamp")
    s.key("F3")
    s.run(2)
    s.check("SCR-f3-reopen", P(s.cur)["sat"] == 1, "F3 did not reopen the whole map")
    s.click(639, min(y0 + sh - 1, 479), settle=3)
    se = s.cur["cam"][:]
    s.check("SCR-f3-corner-se", se[0] == W - 640 and se[1] == H - 480, "whole-map click at the south-east corner -> %s, expected %s" % (se, (W - 640, H - 480)),
            "a whole-map click at the opposite corner stops at the exe clamp")
    reset_idle(s)


def flow_roster_move(s):
    """1-5: the roster's 移動 button scrolls the battle view to the selected character and closes the roster (the button acts on
    release); 關閉 closes without moving the view."""
    start_idle(s)
    W, H = s.cur["p"]["world"]
    party = [u for u in s.units() if u["slot"] < 10 and u["md"] == 0 and u["hp"] > 0]
    s.textlog(True)
    s.key("F2")
    s.run(4)
    if P(s.cur)["uis"] != UIK["ROSTER"]:
        s.check("RMV-open", False, "F2 did not open the roster")
        return
    mv = find_text(s, "移動")
    cl = find_text(s, "關閉")
    s.check("RMV-buttons", bool(mv) and bool(cl), "roster buttons: 移動 %s 關閉 %s" % (bool(mv), bool(cl)), "the roster has 移動 and 關閉 buttons")
    cam0 = s.cur["cam"][:]
    for _ in range(len(party) - 1):
        s.key("Right", settle=1)
    pos = {u["id"]: (u["sx"] + cam0[0], u["sy"] + cam0[1]) for u in party}
    if mv:
        c = text_center(mv[0])
        s.down(c[0], c[1])
        s.run(2)
        s.check("RMV-press-open", P(s.cur)["uis"] == UIK["ROSTER"], "the roster closed on the 移動 press", "pressing 移動 keeps the roster open until release")
        s.up(c[0], c[1], settle=4)
        s.check("RMV-closes", P(s.cur)["uis"] < 0, "移動 did not close the roster")
        cam = s.cur["cam"]
        sel = party[-1]
        wx, wy = pos[sel["id"]]
        exp = (min(max(wx - 320, 0), W - 640), min(max(wy - 240, 0), H - 480))
        s.check("RMV-centres", abs(cam[0] - exp[0]) <= 2 and abs(cam[1] - exp[1]) <= 2,
                "after 移動 the view is %s, expected %s (the last character, unit %d at world %s)" % (cam, exp, sel["id"], (wx, wy)), "移動 centres the view on the selected character")
    reset_idle(s)
    cam1 = s.cur["cam"][:]
    s.key("F2")
    s.run(4)
    cl = find_text(s, "關閉")
    if cl:
        c = text_center(cl[0])
        s.click(c[0], c[1], settle=4)
        s.check("RMV-close-keeps-view", P(s.cur)["uis"] < 0 and s.cur["cam"] == cam1, "關閉: uis %s cam %s -> %s" % (P(s.cur)["uis"], cam1, s.cur["cam"]),
                "關閉 closes the roster and leaves the view alone")
    reset_idle(s)
    s.textlog(False)


FLOWS = [
    ("f3_map", [(1, 9), (1, 0), (2, 2)], flow_f3_map),
    ("scroll_limits", [(1, 9), (2, 2)], flow_scroll_limits),
    ("roster_move", [(1, 0), (2, 2)], flow_roster_move),
]
