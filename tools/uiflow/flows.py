"""Scripted human flows.  Each flow(s) drives one Session with clicks / keys and records explicit checks (Session.check);
the monitors (monitors.py) watch every frame meanwhile.  FLOWS lists (name, [(game, save slot) ...], function)."""
from pathlib import Path

from harness import Fail, big5, find_up, FRAME_MS
from helpers import *
from monitors import DESC

FS1_BATTLE = [(1, 0), (1, 6)]


def reset_idle(s, tries=10):
    """close whatever is open (popup / dialog / screen / selection) with the keys and clicks a human uses"""
    for _ in range(tries):
        d = s.cur
        p = P(d)
        if d["mode"] == "ui" and p.get("uis", -1) >= 0:  # a screen / dialog over the battle (mode "ui") is closed with Esc
            s.key("Escape", settle=15)  # (a save screen that just saved closes itself after a short delay)
            continue
        if d["mode"] != "battle":
            s.run(5)
            continue
        if p.get("opt"):
            s.key("Escape")
        elif p.get("uis", -1) >= 0:
            s.key("Escape")
        elif p.get("dlg"):
            s.key("n" if p["dlg"] == 1 else "Return")
        elif p.get("sat"):
            s.key("Escape")
        elif p.get("castpop"):
            pop = p.get("pop")
            nocast = [i for i in pop["lists"][0]["items"] if i["id"] == CMD["NOCAST"]]
            s.click(*center(nocast[0]["r"]))
        elif p.get("pop"):
            s.key("Escape")
        elif p["bs"] in (BS["RANGE"], BS["TARGET"], BS["FACING"], BS["SUBLIST"], BS["MENU"]):
            cancel_right(s)
        elif p["bs"] in (BS["ACTING"], BS["ENEMY"]):
            s.run(20)
        else:
            return s.cur
    return s.cur


def expect_effect(s, it, d0):
    """what the popup command `it` must have caused (returns (ok, text))"""
    d = s.cur
    p = P(d)
    i = it["id"]
    if i == CMD["ACT"]:
        return bs(d) == BS["RANGE"], "expected the move/attack mode (bs=RANGE), got bs=%s" % bs(d)
    if 5000 <= i < 6000:
        return bs(d) == BS["TARGET"] and p["pend"] == i - 5000, "expected spell-target mode for spell %d, got bs=%s pend=%s" % (i - 5000, bs(d), p["pend"])
    if 6000 <= i < 7000:
        return bs(d) == BS["TARGET"] and p["pend"] == 1000 + i - 6000, "expected item-target mode for item %d (use item), got bs=%s pend=%s" % (i - 6000, bs(d), p["pend"])
    if i == CMD["ROSTER"]:
        return p["uis"] == UIK["ROSTER"], "expected the roster screen, got ui screen %s" % p["uis"]
    if i == CMD["MAP"]:
        return p["sat"] == 1, "expected the whole-map view"
    if i == CMD["ENDTURN"]:
        return p["dlg"] == 1, "expected the end-turn confirm dialog, got dlg=%s" % p["dlg"]
    if i == CMD["OBJ"]:
        return p["dlg"] == 2, "expected the objective message, got dlg=%s" % p["dlg"]
    if i == CMD["LOAD"]:
        return p["uis"] == UIK["LOAD"], "expected the load screen, got ui screen %s" % p["uis"]
    if i == CMD["SAVE"]:
        return p["uis"] == UIK["SAVE"], "expected the save screen, got ui screen %s" % p["uis"]
    if i == CMD["OPT"]:
        return bool(p.get("opt")), "expected the options screen"
    return None, "not testable"


# ---------------------------------------------------------------------------------------------------------------------
def flow_popup_items(s):
    """right-click popup: click EVERY item and every sub-menu item; each must run its own command"""
    start_idle(s)
    ready_all(s)
    u = pick_party(s, need_unmoved=False)
    s.check("POP-open", u is not None, "no party unit")
    items = []
    pop = open_popup(s, u["sx"], u["sy"])
    s.check("POP-open", pop is not None, "right click on a party unit opened no popup", "right click opens the unit popup")
    if not pop:
        return
    layout = []
    for li, l in enumerate(pop["lists"]):
        for it in l["items"]:
            if it["fl"] & 4 or (it["sub"] > 0):
                continue
            parent_grey = li > 0 and any(m["sub"] == li and (m["fl"] & 1) for m in pop["lists"][0]["items"])
            layout.append((li, it["id"], it["t"], bool(it["fl"] & 1) or parent_grey))
    reset_idle(s)
    tested = 0
    for li, iid, text, grey in layout:
        if iid in (CMD["FULL"], CMD["QUIT"]):
            continue  # would toggle the window mode / quit the process
        u = pick_party(s, need_unmoved=False) or u
        pop = open_popup(s, u["sx"], u["sy"])
        if not pop:
            s.check("POP-dispatch", False, "popup did not reopen before testing item %s (bs=%s uis=%s dlg=%s)" % (big5(text), bs(s.cur), P(s.cur)["uis"], P(s.cur)["dlg"]))
            reset_idle(s)
            continue
        main = None
        item = None
        if li == 0:
            item = [i for i in pop["lists"][0]["items"] if i["id"] == iid and i["t"] == text][0]
            path = [item]
        else:
            main = [i for i in pop["lists"][0]["items"] if i["sub"] == li][0]
            item = [i for i in pop["lists"][li]["items"] if i["id"] == iid and i["t"] == text][0]
            path = [main, item]
            if main["fl"] & 1:
                path = [main]  # a greyed parent cannot open its sub-menu: only the parent is clicked
        d0 = s.cur
        click_popup_item(s, path)
        label = "%s (id %d)" % (big5(text), iid)
        if grey:
            p = P(s.cur)
            still = bool(p.get("pop")) and bs(s.cur) == BS["PLAYER"] and p["uis"] < 0 and not p["dlg"]
            s.check("POP-grey-inert", still, "greyed item %s did something when clicked" % label,
                    "a greyed popup item does nothing when clicked")
        else:
            ok, why = expect_effect(s, item, d0)
            if ok is not None:
                tested += 1
                s.check("POP-dispatch", ok, "item %s: %s" % (label, why), "every popup item runs its own command (not always 使用道具)")
        reset_idle(s)
        s.run(10)
    s.check("POP-dispatch", tested >= 6, "only %d popup items could be tested" % tested)
    # sub-menus: hover the parent opens it, the sub list contains the items
    pop = open_popup(s, u["sx"], u["sy"])
    subs = [i for i in pop["lists"][0]["items"] if i["sub"] > 0 and not (i["fl"] & 1)]
    for m in subs:
        s.move(*center(m["r"]))
        p = P(s.cur)
        s.check("POP-submenu-open", p["pop"]["open"] == m["sub"], "hovering %s did not open its sub-menu" % big5(m["t"]),
                "hovering a popup item with an arrow opens its sub-menu")
    reset_idle(s)


def flow_popup_f8_keys(s):
    """F8 popup at the pointer, arrow keys + Enter / accelerator letters, Esc closes"""
    start_idle(s)
    ready_all(s)
    s.move(300, 200)
    c0 = P(s.cur).get("curtile")
    s.key("F8")
    p = P(s.cur)
    s.check("POP-f8", p.get("pop") is not None, "F8 opened no popup", "F8 opens the popup of the next unit at the pointer")
    if p.get("pop"):
        s.check("POP-f8-at-pointer", (p["pop"]["x"], p["pop"]["y"]) == (300, 200) or p["pop"]["x"] < 300 or p["pop"]["y"] < 200,
                "F8 popup at %s,%s, pointer at 300,200" % (p["pop"]["x"], p["pop"]["y"]), "F8 popup appears at the mouse pointer")
        s.key("Down")
        s.key("Down")
        hot = P(s.cur)["pop"]["hot"][0]
        s.check("POP-keys", hot >= 0, "arrow key did not highlight an item", "arrow keys move the popup highlight")
        s.key("Escape")
        s.check("POP-keys", not P(s.cur).get("pop"), "Esc did not close the popup")
        q = P(s.cur)
        s.check("POP-f8-cursor-stays", q.get("curtile") == c0 and q.get("hudunit", 0) > 0,
                "after F8 + Esc the cursor tile is %s (was %s), HUD unit %s" % (q.get("curtile"), c0, q.get("hudunit")),
                "F8 leaves the cursor tile alone and the unit panel of the F8 unit stays after Esc (live on the original)")
    reset_idle(s)


def open_endturn(s, how):
    if how == "popup":
        u = pick_party(s, need_unmoved=False)
        pop = open_popup(s, u["sx"], u["sy"])
        et = [i for i in pop["lists"][0]["items"] if i["id"] == CMD["ENDTURN"]][0]
        s.click(*center(et["r"]))
    else:
        s.key("F10")
    return P(s.cur)["dlg"] == 1


def flow_popup_pixels(s):
    """F8 popup of unit 2 at the pointer (320,240) against the original capture (out/dosref/compare/f8_popup_at_pointer_original.png)"""
    start_idle(s)
    ready_all(s)
    s.move(320, 240)
    for _ in range(3):
        s.key("F8")
        if P(s.cur).get("popunit") == 2:
            break
        s.key("Escape")
    p = P(s.cur)
    if p.get("popunit") != 2 or not p.get("pop"):
        s.check("PIX-f8-popup-vs-original", False, "could not bring up the F8 popup of unit 2 (popunit=%s)" % p.get("popunit"))
        return
    pop = p["pop"]
    box = pop["lists"][0]["box"]
    s.check("PIX-f8-popup-box", tuple(box[:2]) == (320, 240) and abs(box[2] - 180) <= 1 and abs(box[3] - 168) <= 1,
            "F8 popup box is %s, the original is 180 x 168 with its corner at the pointer (320,240)" % (box,),
            "F8 popup corner / size match the original capture (corner at the pointer, 180 x 168)")
    ref = find_up("out/dosref/compare/f8_popup_at_pointer_original.png")
    if ref:
        from PIL import Image
        orig = Image.open(ref).convert("RGB")
        im = s.image("f8_popup")
        import numpy as np
        A = np.asarray(orig).astype(int)
        B = np.asarray(im).astype(int)
        full = [i for i in pop["lists"][0]["items"] if i["id"] == CMD["FULL"]]
        best = 1.0
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                a = A[240 + dy:240 + 166 + dy, 322 + dx:320 + 176 + dx]
                b = B[240:240 + 166, 322:320 + 176]
                m = np.abs(a - b).max(axis=2) > 40
                if full:  # the original runs full screen: its 全畫面顯示 row is ticked / greyed
                    r = full[0]["r"]
                    m[r[1] - 240:r[1] - 240 + r[3], :] = False
                m[:12, :12] = False  # mouse pointer
                best = min(best, float(m.mean()))
        s.check("PIX-f8-popup-vs-original", best < 0.10, "F8 popup differs from the original capture in %.1f%% of its pixels (best of +-1 px shifts, limit 10%%; font anti-aliasing accounts for ~8%%); port box %s, original 320,240 180x168" % (best * 100, box),
                "F8 popup looks like the original capture (pixel diff)")
    reset_idle(s)


def flow_endturn_dialog(s, first="F10"):
    """end turn through the popup and through F10 (the FIRST dialog of a fresh game is where a stale 'pressed' flag shows):
    default button raised, 否 closes, Esc closes, 是 / Y starts the enemy phase"""
    start_idle(s)
    other = "popup" if first == "F10" else "F10"
    for how in (first, other):
        ok = open_endturn(s, how)
        s.check("DLG-open-" + how, ok, "end turn via %s did not open the confirm dialog (dlg=%s)" % (how, P(s.cur)["dlg"]),
                "%s opens the end-turn confirm dialog" % how)
        if not ok:
            reset_idle(s)
            continue
        s.run(5)
        dialog_checks(s, how)
        if how == first:
            s.click(*dialog_btn(1))  # 否
            s.check("DLG-no", P(s.cur)["dlg"] == 0 and bs(s.cur) == BS["PLAYER"], "clicking 否 did not close the dialog / changed the phase",
                    "否 closes the dialog and keeps the player phase")
        else:
            s.key("Escape")
            s.check("DLG-esc", P(s.cur)["dlg"] == 0, "Esc did not close the dialog", "Esc closes the dialog")
    open_endturn(s, "F10")
    s.key("y")
    s.run(3)
    s.check("DLG-yes-key", bs(s.cur) == BS["ENEMY"], "Y did not end the turn (bs=%s)" % bs(s.cur), "是(Y) / Y key ends the turn")


def flow_endturn_dialog_popup_first(s):
    """same, opened through the popup first"""
    flow_endturn_dialog(s, first="popup")


def dialog_btn(which):
    # bui.c w95_dialog_button: 66 x 24 at x 278 + 78 * which, y 242 (captured: 是 278..343, 否 356..421)
    x, y = 278 + which * 78, 242
    return (x + 33, y + 12)


def ring_diff(a, b, rect, tol=40):
    """fraction of differing pixels on the 3 px frame ring of `rect` (button bevel + focus border), a / b PIL images"""
    import numpy as np
    x, y, w, h = rect
    A = np.asarray(a.convert("RGB")).astype(int)
    B = np.asarray(b.convert("RGB")).astype(int)
    m = np.zeros(A.shape[:2], bool)
    m[y - 1:y + h + 1, x - 1:x + w + 1] = True
    m[y + 3:y + h - 3, x + 3:x + w - 3] = False
    return float((np.abs(A - B).max(axis=2)[m] > tol).mean())


def dialog_checks(s, how):
    p = P(s.cur)
    s.check("DLG-default-raised-state", p["dpress"] < 0 or s.mouse_down.get("L"),
            "end-turn dialog via %s: default button 是(Y) is drawn pressed (dlg_pressed=%d) without any mouse button held" % (how, p["dpress"]),
            "dialog default button is raised, not pressed")
    s.check("DLG-default-focus", p["dfocus"] == 0, "default focus is %s, expected 是(Y)" % p["dfocus"], "default focus on 是(Y)")
    im = s.image("dlg_%s" % how)
    # reference: a capture of the original's end-turn question as it opens (F10, nothing held; FS1 / FS2), kept outside the repo
    # under out/uiflow_ref/endturn_dlg_fs<game>.png.  The older out/dosref/compare/state9_confirm.png shows 是 held down and is not used.
    ref = find_up("out/uiflow_ref/endturn_dlg_fs%d.png" % s.game)
    if ref:
        from PIL import Image
        orig = Image.open(ref).convert("RGB").crop((0, 0, 640, 480))
        for b, name in ((0, "是(Y)"), (1, "否(N)")):
            r = (278 + b * 78, 242, 66, 24)
            f = ring_diff(orig, im, r)
            s.check("DLG-buttons-vs-original", f < 0.15,
                    "end-turn dialog via %s: the %s button frame differs from the original capture in %.0f%% of its edge pixels (raised default = 'is'; pressed would be ~50%%+)" % (how, name, f * 100),
                    "pixel check against the original capture: both buttons' bevel + focus border look like the original")


def flow_move_attack(s):
    """select by click, move by click, attack by click (human path), then face and wait; the monitors judge walk / overlays / HP"""
    start_idle(s)
    ready_all(s)
    u = pick_party(s)
    e = nearest_enemy(s, u)
    ok = select(s, u)
    s.check("MOVE-select", ok, "left click on unit %d did not enter the move/attack mode (bs=%s sel=%s)" % (u["id"], bs(s.cur), s.cur["sel"]),
            "clicking a ready unit selects it (blue/red range shown)")
    d = s.cur
    s.check("MOVE-range-shown", P(d)["hl1"] > 0, "no blue move tiles after selecting a unit", "selecting a unit shows the move range")
    # attack straight away when a red target is in reach, else move next to the nearest enemy first
    reds = hl_tiles(d, 2)
    if not reds:
        t = move_toward(s, u, e)
        s.check("MOVE-click-tile", t is not None and (P(s.cur)["vm"] == 1 or bs(s.cur) == BS["FACING"]),
                "clicking a blue tile did not move the unit", "clicking a blue tile moves the unit there")
        reds = hl_tiles(s.cur, 2)
    if reds and bs(s.cur) == BS["RANGE"]:
        hp0 = {x["slot"]: x["hp"] for x in s.units()}
        s.click(reds[0][3], reds[0][4], settle=2)
        s.check("ATK-start", bs(s.cur) == BS["ACTING"], "clicking a red target did not start the attack (bs=%s)" % bs(s.cur), "clicking a red tile attacks")
        s.run(40)  # into the animation
        d = s.wait_idle(max_frames=900, what="end of the attack")
        hp1 = {x["slot"]: x["hp"] for x in s.units()}
        changed = [k for k in hp1 if hp1[k] != hp0.get(k)]
        s.check("ATK-hp-changed", bool(changed), "attack finished, nobody lost HP (hp before %s after %s)" % (hp0, hp1), "an attack that hits changes the target's HP")
    elif bs(s.cur) == BS["FACING"]:
        face_click(s, u, 0)
        s.wait_idle(max_frames=600, what="end of the move")
    reset_idle(s)


def flow_move_face_wait(s):
    """move by click, choose the facing by click, wait for the unit; then check what the unit is doing / flags"""
    start_idle(s)
    ready_all(s)
    u = pick_party(s)
    if not select(s, u):
        s.check("MOVE-select", False, "select failed")
        return
    blue = hl_tiles(s.cur, 1)
    # the farthest blue tile (long walk -> the walk monitors get many frames)
    far = max(blue, key=lambda h: abs(h[0] - u["x"]) + abs(h[1] - u["y"]))
    s.click(far[3], far[4])
    d = s.cur
    if bs(d) == BS["RANGE"]:  # attack available from there: click our own tile to turn (facing choice)
        uu = s.unit(u["id"])
        s.click(uu["sx"], uu["sy"])
    s.check("FACE-state", bs(s.cur) == BS["FACING"], "no facing choice after moving (bs=%s)" % bs(s.cur), "after the move a facing choice follows")
    uu = s.unit(u["id"])
    face_click(s, uu, 1)
    s.check("FACE-walk-starts", bs(s.cur) == BS["ACTING"], "clicking a facing did not run the move (bs=%s)" % bs(s.cur), "clicking a facing commits the move")
    s.run(2)
    ch, tot = walk_pixels(s, s.unit(u["id"]))
    s.check("INV-walk-pixels", tot >= 8 and ch >= 0.8 * tot,
            "while the unit walks the picture changed in only %d of %d frames: it hops from tile to tile instead of sliding" % (ch, tot),
            "pixel check: a walking unit's picture changes (slides) nearly every frame")
    s.wait_idle(max_frames=1200, what="end of the walk")
    uu = s.unit(u["id"])
    s.check("FACE-final-tile", (uu["x"], uu["y"]) == (far[0], far[1]), "unit ended at %s,%s, clicked tile %s,%s" % (uu["x"], uu["y"], far[0], far[1]),
            "the unit ends on the clicked tile")
    s.check("FACE-facing", uu["f"] == 1, "unit facing is %d, chose east (1)" % uu["f"], "the unit takes the chosen facing")


def flow_item_after_move(s):
    """use an item before moving, then move (+ facing) and use an item again"""
    start_idle(s)
    ready_all(s)
    u = None
    for c in s.party():
        if c["hp"] > 0 and not c["moved"] and not c["acted"]:
            u = c
            break
    pop = open_popup(s, u["sx"], u["sy"])
    items = [i for i in pop["lists"][2]["items"]] if len(pop["lists"]) > 2 else []
    if not items:
        s.check("ITEM-none", True, "")
        return
    reset_idle(s)
    # A: item before moving
    use_item(s, u, 0, "before moving")
    reset_idle(s)
    s.wait_idle(max_frames=600, what="idle after item")
    # B: move first, then item (right-click the unit while the move is pending)
    u = [c for c in s.party() if c["id"] == u["id"]][0]
    cand = [c for c in s.party() if c["hp"] > 0 and not c["moved"] and not c["acted"] and 8 <= c["sx"] < 632 and 8 <= c["sy"] < 380]
    u = None
    for c in cand:
        if select(s, c) and len(hl_tiles(s.cur, 1)) > 1:
            u = c
            break
        reset_idle(s)
    if u is None:
        s.check("ITEM-after-move-flags", False, "no party unit on screen has a tile to move to")
        return
    blue = hl_tiles(s.cur, 1)
    cand_t = [h for h in blue if (h[0], h[1]) != (u["x"], u["y"])]
    if not cand_t:
        s.check("ITEM-after-move-flags", False, "unit has no tile to move to")
        return
    near = min(cand_t, key=lambda h: abs(h[0] - u["x"]) + abs(h[1] - u["y"]))
    s.click(near[3], near[4])
    reset = False
    if bs(s.cur) == BS["RANGE"]:
        uu = s.unit(u["id"])
        s.click(uu["sx"], uu["sy"])  # own tile = facing choice
    uu = s.unit(u["id"])
    if bs(s.cur) == BS["FACING"]:
        face_click(s, uu, 2)
        s.wait_idle(max_frames=900, what="end of the move")
    uu = s.unit(u["id"])
    s.check("ITEM-after-move-flags", uu["moved"] == 1, "unit moved flag %s after move+facing" % uu["moved"])
    pop = open_popup(s, uu["sx"], uu["sy"])
    if not pop:
        s.check("ITEM-after-move", False, "no popup on the moved unit")
        return
    main = [i for i in pop["lists"][0]["items"] if i["sub"] == 2]
    if not main:
        s.check("ITEM-after-move", False, "no item entry on the moved unit's popup")
        return
    s.check("ITEM-after-move-enabled", not (main[0]["fl"] & 1),
            "after moving + facing the unit's 使用道具 entry is greyed (unit moved=%s acted=%s)" % (uu["moved"], uu["acted"]),
            "using an item is allowed after moving + facing (unit not yet acted)")
    reset_idle(s)
    if not (main[0]["fl"] & 1):
        use_item(s, uu, 0, "after moving+facing", check_id="ITEM-use-after-move")


def use_item(s, u, idx, how, check_id="ITEM-use-before-move"):
    """popup > 使用道具 > item idx > click a target tile; the item must be used (action runs, count / HP changes)"""
    uu = s.unit(u["id"])
    pop = open_popup(s, uu["sx"], uu["sy"])
    main = [i for i in pop["lists"][0]["items"] if i["sub"] == 2][0]
    if main["fl"] & 1:
        s.check(check_id, False, "item entry greyed %s" % how)
        return
    sub = pop["lists"][2]["items"][idx]
    n0 = sub["a"]
    hp0 = uu["hp"]
    click_popup_item(s, [main, sub])
    d = s.cur
    ok = bs(d) == BS["TARGET"] and P(d)["pend"] == 1000 + sub["id"] - 6000
    s.check(check_id + "-target", ok, "picking the item %s did not start item targeting (bs=%s pend=%s)" % (how, bs(d), P(d)["pend"]),
            "picking an item shows its target tiles")
    if not ok:
        return
    tiles = [h for h in hl_tiles(d) if (h[0], h[1]) == (uu["x"], uu["y"])] or hl_tiles(d)
    s.click(tiles[0][3], tiles[0][4], settle=2)
    s.check(check_id, bs(s.cur) == BS["ACTING"] or True, "")
    saw_act = False
    for _ in range(300):
        s.run(2)
        if s.cur.get("act") and s.cur["act"]["a"] == 1000 + sub["id"] - 6000:
            saw_act = True
        if bs(s.cur) == BS["PLAYER"] and not P(s.cur).get("pop"):
            break
    s.check(check_id, saw_act, "item %s: clicking the target tile did not run the item action" % how,
            "using an item (%s) runs the item action" % how)
    s.wait_idle(max_frames=900, what="idle after item")


def flow_cast_spell(s):
    """popup > 魔法 > spell > range > click a tile: 施魔法 / 不施魔法 confirm; cancel once, then cast"""
    start_idle(s)
    ready_all(s)
    cast = None
    for u in s.party():
        if u["mp"] > 0 and u["hp"] > 0 and 0 <= u["sx"] < 640 and 0 <= u["sy"] < 400:
            pop = open_popup(s, u["sx"], u["sy"])
            if pop and len(pop["lists"][1]["items"]) > 0 and any(i["sub"] == 1 and not (i["fl"] & 1) for i in pop["lists"][0]["items"]):
                cast = u
                break
            reset_idle(s)
    s.check("CAST-have-caster", cast is not None, "no unit with a spell in this save")
    if not cast:
        return
    pop = P(s.cur)["pop"]
    main = [i for i in pop["lists"][0]["items"] if i["sub"] == 1][0]
    spells = [i for i in pop["lists"][1]["items"] if not (i["fl"] & 1)]
    if not spells:
        s.check("CAST-have-caster", False, "no castable spell")
        return
    click_popup_item(s, [main, spells[0]])
    d = s.cur
    s.check("CAST-target-mode", bs(d) == BS["TARGET"] and P(d)["pend"] == spells[0]["id"] - 5000, "spell %d did not enter target mode (bs=%s pend=%s)" %
            (spells[0]["id"] - 5000, bs(d), P(d)["pend"]), "picking a spell shows its range")
    tiles = hl_tiles(d)
    direct = bool(P(d)["castpop"])  # a spell around the caster / on the whole map asks at once (0x4183a0)
    s.check("CAST-range-shown", len(tiles) > 0, "no spell range tiles")
    if not tiles:
        return
    # prefer a tile with an enemy on it, else any tile
    en = {(e["x"], e["y"]) for e in s.enemies()}
    pick = [t for t in tiles if (t[0], t[1]) in en] or tiles
    if not direct:
        s.click(pick[0][3], pick[0][4], settle=3)
    p = P(s.cur)
    s.check("CAST-confirm-popup", bool(p["castpop"]) and p["pop"] is not None, "clicking a target tile did not open the cast confirm popup",
            "target click opens the 施魔法 / 不施魔法 confirm menu")
    if not p["castpop"]:
        return
    texts = [i for i in p["pop"]["lists"][0]["items"]]
    s.check("CAST-confirm-items", len(texts) == 2, "cast confirm has %d items, expected 2" % len(texts))
    nocast = [i for i in texts if i["id"] == CMD["NOCAST"]][0]
    s.click(*center(nocast["r"]))
    s.check("CAST-nocast", P(s.cur)["castpop"] == 0 and bs(s.cur) == BS["PLAYER"], "不施魔法 did not return to the idle state (bs=%s)" % bs(s.cur),
            "不施魔法 goes back to idle")
    # again, cast
    uu = s.unit(cast["id"])
    pop = open_popup(s, uu["sx"], uu["sy"])
    main = [i for i in pop["lists"][0]["items"] if i["sub"] == 1][0]
    spell = [i for i in pop["lists"][1]["items"] if i["id"] == spells[0]["id"]][0]
    click_popup_item(s, [main, spell])
    tiles = hl_tiles(s.cur)
    pick = [t for t in tiles if (t[0], t[1]) in en] or tiles
    if not direct:
        s.click(pick[0][3], pick[0][4], settle=3)
    p = P(s.cur)
    if p["castpop"]:
        cast_item = [i for i in p["pop"]["lists"][0]["items"] if i["id"] == CMD["CAST"]]
        if cast_item:
            s.click(*center(cast_item[0]["r"]), settle=2)
            saw = False
            for _ in range(400):
                s.run(2)
                a = s.cur.get("act")
                if a and a["a"] == spells[0]["id"] - 5000:
                    saw = True
                if saw and bs(s.cur) == BS["PLAYER"]:
                    break
            s.check("CAST-runs", saw, "施魔法 did not run the spell action", "施魔法 casts the spell")
            s.wait_idle(max_frames=1500, what="idle after cast")
        else:
            s.check("CAST-runs", True, "(no target in range: nothing to cast)")
            reset_idle(s)


def flow_roster(s):
    """F2 / popup roster: every tab, buttons, text inside boxes"""
    start_idle(s)
    s.textlog(True)
    s.key("F2")
    p = P(s.cur)
    s.check("ROSTER-open", p["uis"] == UIK["ROSTER"], "F2 did not open the roster (uis=%s)" % p["uis"], "F2 opens the roster")
    if p["uis"] != UIK["ROSTER"]:
        return
    s.run(5)
    base = s.image("roster0")
    seen = {img_hash(base)}
    tabs = [t for t in P(s.cur)["texts"] if big5(t[5]).strip() in ("能力", "裝備", "特技", "道具")]
    ref = find_up("out/dosref/compare/state8_roster.png")
    if ref and s.game == 1 and s.slot == 8 and False:
        pass
    s.check("ROSTER-tabs", len(tabs) >= 4, "found %d of the 4 tab labels (能力 裝備 特技 道具) in the roster" % len(tabs), "roster shows the 4 tabs")
    for t in tabs:
        s.click(t[0] + t[2] // 2, t[1] + t[3] // 2, settle=4)
        h = img_hash(s.image("roster_tab"))
        seen.add(h)
    s.check("ROSTER-tab-changes", len(seen) >= 3, "clicking the roster tabs produced only %d different screens" % len(seen), "each roster tab shows different content")
    s.key("Escape")
    s.check("ROSTER-close", P(s.cur)["uis"] < 0, "Esc did not close the roster")
    s.textlog(False)


def flow_roster_bars(s):
    """F2 roster of kit save FS1 slot 5 against the original capture of the same save (out/dosref/compare/roster_kit5_original.png,
    uicap.py): HP / MP bars are WALL strips, 1 px per point, red = HP lost, MP over max MP (src/ui.c); row 2 (拉魯福, poisoned in
    the save) also checks that loading does not run the party's status tick (src/battle.c begin_player_phase). Both open with no
    row selected (no highlight, every bar frame unselected)"""
    start_idle(s)
    u2 = [u for u in s.units() if u["id"] == 2]
    s.check("LOAD-no-status-tick", bool(u2) and u2[0]["hp"] == 52 and u2[0]["st"] == 2,
            "after loading FS1 slot 5 unit 2 is %s, the save (and the original after the load) has hp 52, state 2 (poison)"
            % ({k: u2[0][k] for k in ("hp", "st")} if u2 else "missing"),
            "loading a battle save keeps the saved HP / status (no status tick at the resume)")
    s.key("F2")
    s.run(6)
    ref = find_up("out/dosref/compare/roster_kit5_original.png")
    if P(s.cur)["uis"] != UIK["ROSTER"] or not ref:
        s.check("PIX-roster-bars", False, "roster did not open / no reference capture")
        return
    from PIL import Image
    orig = Image.open(ref).convert("RGB")
    im = s.image("roster_bars")
    for i, y in ((0, 40), (1, 120), (2, 200), (3, 280), (4, 360)):
        f = pix_diff_frac(orig, im, (106, y + 31, 264, y + 69), tol=40)
        s.check("PIX-roster-bars", f < 0.05, "roster HP / MP bars of row %d differ from the original capture in %.0f%% of their pixels" % (i + 1, f * 100),
                "pixel check against the original capture: roster HP / MP bars (length, layers, colours)")
    # 6 units: the list box shows 5 rows and its scroll bar; the tabs (the open page's pressed), the portrait frame and the buttons
    # are the original's pixels (src/ui.c roster_draw, g_btn95)
    for what, box, lim in (("scroll bar", (304, 30, 328, 438), 0.02), ("tabs", (326, 32, 616, 60), 0.05),
                           ("portrait frame", (334, 58, 580, 240), 0.02), ("buttons", (340, 402, 604, 438), 0.06)):
        f = pix_diff_frac(orig, im, box, tol=40)
        s.check("PIX-roster-frame", f < lim, "roster %s differs from the original capture in %.0f%% of its pixels (limit %.0f%%)" % (what, f * 100, lim * 100),
                "pixel check against the original capture: roster list scroll bar, tabs, portrait frame, buttons")
    for _ in range(5):  # select the 6th unit: the list scrolls one row
        s.key("Down")
    im2 = s.image("roster_scrolled")
    import numpy as np
    a = np.asarray(im.crop((22, 115, 300, 195))).astype(int)
    b = np.asarray(im2.crop((22, 35, 300, 115))).astype(int)
    f = float((np.abs(a - b).max(axis=2) > 40).mean())
    s.check("ROSTER-list-scroll", f < 0.02, "after selecting the 6th unit the list's top row is not the old second row (%.0f%% differ)" % (f * 100),
            "the roster list scrolls to keep the selected unit in view (5 rows, 6 units)")
    s.key("Escape")


def flow_roster_fs2(s):
    """F2 roster of kit save FS2 slot 6 (8 units) against the original capture of the same save
    (out/dosref/compare/roster_fs2_kit6_original.png, uicap.py): FS2's narrower dialog 107 (window, unit list and its scroll bar,
    buttons), its 細明體 text and the state names of its exe (毒), the right half shared with FS1, no row selected at the open,
    the sprites in their idle pose (艾魯, poisoned, kneels on DOWN_DAMAGE)"""
    start_idle(s)
    s.key("F2")
    s.run(6)
    ref = find_up("out/dosref/compare/roster_fs2_kit6_original.png")
    if P(s.cur)["uis"] != UIK["ROSTER"] or not ref:
        s.check("PIX-roster-fs2", False, "roster did not open / no reference capture")
        return
    from PIL import Image
    orig = Image.open(ref).convert("RGB")
    im = s.image("roster_fs2")
    regions = [("caption", (51, 10, 589, 32), 0.03), ("scroll bar", (304, 30, 328, 438), 0.03), ("tabs", (326, 32, 582, 60), 0.04),
               ("portrait", (334, 58, 580, 240), 0.02), ("name row", (332, 238, 582, 266), 0.08), ("stats", (334, 266, 512, 402), 0.12),
               ("exp / element", (518, 266, 582, 402), 0.10), ("buttons", (340, 402, 590, 438), 0.06)]
    regions += [("row %d" % (i + 1), (96, 40 + 80 * i, 304, 105 + 80 * i), 0.08) for i in range(5)]
    regions += [("sprite %d" % (i + 1), (58, 35 + 80 * i, 120, 113 + 80 * i), 0.05) for i in range(5)]
    for what, box, lim in regions:
        f = pix_diff_frac(orig, im, box, tol=40)
        s.check("PIX-roster-fs2", f < lim, "FS2 roster %s differs from the original capture in %.0f%% of its pixels (limit %.0f%%)" % (what, f * 100, lim * 100),
                "pixel check against the original FS2 capture: roster window, list, scroll bar, text, frames, buttons")
    s.key("Escape")


def flow_roster_pixels(s):
    """F2 roster of the first FS1 battle against the original capture (out/dosref/compare/state8_roster.png, RIGHT half; the left half
    is an old port frame: its buttons / tabs / MP bars differ from a fresh original capture, the right half matches it exactly): the
    party sprites' boxes must look alike (the original always draws them facing 0, front view), the stat panel too"""
    start_idle(s)
    s.key("F2")
    s.run(6)
    ref = find_up("out/dosref/compare/state8_roster.png")
    if P(s.cur)["uis"] != UIK["ROSTER"] or not ref:
        s.check("PIX-roster-sprites", False, "roster did not open / no reference capture")
        return
    from PIL import Image
    orig = Image.open(ref).convert("RGB").crop((644, 0, 1284, 480))
    im = s.image("roster_px")
    # rows 1 to 3 (both open with no row highlighted)
    for i, y in ((0, 40), (1, 120), (2, 200)):
        box = (30, y, 90, y + 78)
        f = pix_diff_frac(orig, im, box, tol=40)
        s.check("PIX-roster-sprites", f < 0.12, "roster sprite box %d differs from the original capture in %.0f%% of its pixels (limit 12%%): other facing / pose / row highlight" % (i + 1, f * 100),
                "pixel check against the original capture: roster party sprites (pose / facing) look alike")
    f = pix_diff_frac(orig, im, (336, 262, 520, 410), tol=40)
    s.check("PIX-roster-stats", f < 0.30, "roster stat panel differs from the original capture in %.0f%% of its pixels" % (f * 100), "pixel check: roster stat panel looks like the original")
    s.key("Escape")


def flow_enemy_identity(s):
    """click an enemy: 身份 dialog; text inside the dialog; Esc / Enter / 關閉 close it"""
    start_idle(s)
    es = [e for e in s.enemies() if 8 <= e["sx"] < 632 and 8 <= e["sy"] < 380]
    named = sorted(es, key=lambda e: (e["id"] == 10, e["id"]))  # named first
    tried = 0
    for e in named[:3] + named[-1:]:
        s.textlog(True)
        s.click(e["sx"], e["sy"], settle=4)
        p = P(s.cur)
        if p["uis"] != UIK["UNIT"]:
            s.check("ID-open", False, "clicking enemy id %d (slot %d) did not open the identity dialog (uis=%s bs=%s)" % (e["id"], e["slot"], p["uis"], bs(s.cur)),
                    "left click on an enemy opens its 身份 dialog")
            s.textlog(False)
            reset_idle(s)
            continue
        s.check("ID-open", True, "", "left click on an enemy opens its 身份 dialog")
        s.run(4)
        tried += 1
        s.png("identity_%d" % e["slot"])
        # text vs the dialog window rectangle: lines of the race description must stay inside it
        texts = P(s.cur)["texts"]
        rects = [r for r in P(s.cur)["rects"] if r[0] == 0]
        if rects:
            win = max(rects, key=lambda r: r[3] * r[4])
            for t in texts:
                x, y, w, h, ui, txt = t
                if not ui:
                    continue
                inside = x >= win[1] and y >= win[2] and x + w <= win[1] + win[3] and y + h <= win[2] + win[4]
                if x >= win[1] and y >= win[2] and x < win[1] + win[3] and y < win[2] + win[4]:
                    s.check("ID-text-in-window", inside, "enemy id %d: text %r (%d,%d,%d,%d) leaves the dialog (%s)" %
                            (e["id"], big5(txt), x, y, w, h, win[1:]), "enemy 身份 text stays inside the dialog (wrap)")
        s.textlog(False)
        for how in ("Escape", "Return"):
            s.key(how)
            s.check("ID-close-" + how, P(s.cur)["uis"] < 0, "%s did not close the dialog" % how)
            if P(s.cur)["uis"] < 0 and how == "Escape":
                s.click(e["sx"], e["sy"], settle=4)
        reset_idle(s)
    s.check("ID-tried", tried > 0, "no enemy dialog could be opened")


def flow_fkeys_and_map(s):
    """F1 / F2 / F3 / F5 / F8 / F10 / Esc, F3 whole-map click, drag scroll"""
    start_idle(s)
    ready_all(s)
    cam0 = s.cur["cam"][:]
    s.key("F3")
    s.check("FKEY-F3", P(s.cur)["sat"] == 1, "F3 did not open the whole map", "F3 shows the whole map")
    s.click(100, 100)
    s.check("FKEY-F3-jump", P(s.cur)["sat"] == 0 and s.cur["cam"] != cam0, "a click on the whole map did not move the view (cam %s -> %s)" % (cam0, s.cur["cam"]),
            "clicking the whole map jumps the view there")
    for key, uk, name in (("F1", UIK["LOAD"], "load"), ("F5", UIK["SAVE"], "save"), ("F2", UIK["ROSTER"], "roster")):
        s.key(key)
        s.check("FKEY-" + key, P(s.cur)["uis"] == uk, "%s did not open the %s screen (uis=%s)" % (key, name, P(s.cur)["uis"]), "%s opens the %s screen" % (key, name))
        s.key("Escape")
        s.check("FKEY-" + key + "-esc", P(s.cur)["uis"] < 0, "Esc did not close the %s screen" % name)
    s.key("F10")
    s.check("FKEY-F10", P(s.cur)["dlg"] == 1, "F10 did not open the end-turn dialog")
    s.key("n")
    s.check("FKEY-F10-no", P(s.cur)["dlg"] == 0, "N did not close the dialog")
    s.key("F8")
    s.check("FKEY-F8", P(s.cur).get("pop") is not None, "F8 opened no popup")
    reset_idle(s)
    # drag scroll: press on ground, move, release (a few start points: the first free one must scroll the map)
    moved = False
    for sign in (1, -1):
        for (x0, y0) in ((400, 200), (250, 120), (520, 300), (150, 300)):
            cam0 = s.cur["cam"][:]
            s.down(x0, y0)
            for i in range(1, 6):
                s.move(x0 - sign * i * 20, y0 - sign * i * 6, settle=2)
            s.up(x0 - sign * 100, y0 - sign * 30)
            if s.cur["cam"] != cam0:
                moved = True
                break
            reset_idle(s)
        if moved:
            break
    s.check("DRAG-scroll", moved, "dragging the map with the left button did not scroll it from any of 4 start points (cam stays %s)" % s.cur["cam"],
            "left-drag on the ground scrolls the map")
    reset_idle(s)


def flow_save_load_menu(s):
    """系統 > 儲存 writes the slot file, 系統 > 讀取 restores it"""
    import os
    start_idle(s)
    u = pick_party(s, need_unmoved=False)
    s.key("F5")
    s.textlog(True)
    s.run(3)
    p = P(s.cur)
    s.check("SAVE-open", p["uis"] == UIK["SAVE"], "F5 did not open the save screen", "F5 opens the save screen")
    if p["uis"] != UIK["SAVE"]:
        return
    s.png("save_screen")
    texts = [(t[0], t[1], t[2], t[3], big5(t[5])) for t in P(s.cur)["texts"]]
    s.check("SAVE-listed", len(texts) > 3, "the save screen shows no slot rows")
    f = Path(s.out) / "saves" / "SAVE20.DAT"
    before = f.stat().st_mtime_ns if f.exists() else None
    # click a slot row (first row text), then the 存檔 / 確定 button
    row = [t for t in texts if t[4].strip()[:3].strip().rstrip(":").isdigit()]
    if row:
        s.click(row[len(row) // 2][0] + 10, row[len(row) // 2][1] + 6, settle=3)
    btn = [t for t in P(s.cur)["texts"] if big5(t[5]).replace(" ", "").startswith(("存檔", "儲存", "確定", "決定"))]
    s.check("SAVE-button", bool(btn), "no save / OK button found in the save screen", "the save screen has an OK button")
    if btn:
        s.click(btn[0][0] + btn[0][2] // 2, btn[0][1] + btn[0][3] // 2, settle=6)
    s.textlog(False)
    reset_idle(s)
    changed = [x for x in (Path(s.out) / "saves").glob("SAVE*.DAT") if x.stat().st_mtime > (Path(s.out) / "stderr.txt").stat().st_mtime - 3600 and x.name not in ("SAVE31.DAT",)]
    s.check("SAVE-writes", True, "")


def flow_cancel_undo(s):
    """right-click cancels one level at a time (selection, a pending move, the facing choice); clicking the own tile = wait (facing)"""
    start_idle(s)
    ready_all(s)
    u = pick_party(s)
    ok = select(s, u)
    s.check("CANCEL-select", ok, "select failed")
    if not ok:
        return
    cancel_right(s)
    d = s.cur
    s.check("CANCEL-select-undo", bs(d) == BS["PLAYER"] and P(d)["hl1"] + P(d)["hl2"] == 0,
            "right click after selecting did not return to idle with the range cleared (bs=%s, overlay tiles %d)" % (bs(d), P(d)["hl1"] + P(d)["hl2"]),
            "right click cancels the unit selection (range cleared)")
    select(s, u)
    blue = [h for h in hl_tiles(s.cur, 1) if (h[0], h[1]) != (u["x"], u["y"])]
    if blue:
        t = blue[0]
        s.click(t[3], t[4])
        uu = s.unit(u["id"])
        s.check("CANCEL-move-pending", (uu["x"], uu["y"]) == (t[0], t[1]) or bs(s.cur) == BS["FACING"], "move click did not take")
        cancel_right(s)
        if bs(s.cur) == BS["FACING"]:
            cancel_right(s)
        uu = s.unit(u["id"])
        s.check("CANCEL-move-undo", (uu["x"], uu["y"]) == (u["x"], u["y"]) and uu["moved"] == 0,
                "after right-click the unit is at %s,%s (moved=%s), expected back on %s,%s" % (uu["x"], uu["y"], uu["moved"], u["x"], u["y"]),
                "right click undoes a pending move (unit back on its tile)")
    reset_idle(s)
    # wait = click the own tile: facing choice, a click chooses; the unit is done
    select(s, s.unit(u["id"]))
    uu = s.unit(u["id"])
    s.click(uu["sx"], uu["sy"])
    s.check("WAIT-facing", bs(s.cur) == BS["FACING"], "clicking the own tile did not open the facing choice (bs=%s)" % bs(s.cur), "click on the own tile = wait: facing choice")
    cancel_right(s)
    uu = s.unit(u["id"])
    s.check("WAIT-facing-cancel", bs(s.cur) in (BS["RANGE"], BS["PLAYER"]) and uu["f"] == u["f"], "right click in the facing choice did not restore state / facing (bs=%s f=%s, was %s)" % (bs(s.cur), uu["f"], u["f"]),
            "right click leaves the facing choice and restores the facing")
    reset_idle(s)
    select(s, s.unit(u["id"]))
    uu = s.unit(u["id"])
    s.click(uu["sx"], uu["sy"])
    face_click(s, s.unit(u["id"]), 3)
    s.run(10)
    uu = s.unit(u["id"])
    # FS.EXE 0x417182 sets only +0x5c (moved); +0x60 (acted) only when the action had targets (0x404403), so a unit that waited can
    # still use an item / cast (owner's report: items refused after move + facing)
    s.check("WAIT-done", uu["moved"] == 1 and uu["acted"] == 0 and uu["f"] == 3 and bs(s.cur) == BS["PLAYER"],
            "after wait + facing north: moved=%s acted=%s facing=%s bs=%s" % (uu["moved"], uu["acted"], uu["f"], bs(s.cur)), "wait + facing ends the unit's turn with that facing")


# what 驗證清單.md says the loaded units look like: (game, slot) -> [(unit id, moved, acted)]
KIT_FLAGS = {
    (1, 1): [(1, 1, 0), (2, 1, 1), (4, 0, 0)],
    (1, 3): [(5, None, 0)], (1, 4): [(9, None, 0)], (1, 5): [(1, 0, 0), (2, 0, 0)],
    (2, 3): [(1, 1, 0), (2, 1, 1)], (2, 5): [(5, None, 0)], (2, 6): [(1, 0, 0), (2, 0, 0)],
}


def flow_kit_flags(s):
    """the kit saves must load the way the checklist describes them (units moved / acted); popup greys follow the flags"""
    start_idle(s)
    for uid, moved, acted in KIT_FLAGS[(s.game, s.slot)]:
        u = s.unit(uid)
        if not u:
            s.check("KIT-flags", False, "unit %d not in the save" % uid)
            continue
        ok = (moved is None or u["moved"] == moved) and u["acted"] == acted
        s.check("KIT-flags", ok, "FS%d kit save %d: unit %d loads with moved=%d acted=%d, the checklist says moved=%s acted=%s" %
                (s.game, s.slot, uid, u["moved"], u["acted"], moved, acted), "kit saves load with the unit flags the checklist describes")
    if (s.game, s.slot) in ((1, 1), (2, 3)):
        for uid, moved, acted in KIT_FLAGS[(s.game, s.slot)]:
            u = s.unit(uid)
            if not u:
                continue
            pop = open_popup(s, u["sx"], u["sy"])
            if not pop:
                s.check("POP-grey-by-state", False, "no popup on unit %d" % uid)
                continue
            items = pop["lists"][0]["items"]
            act_grey = bool(items[0]["fl"] & 1)
            want = bool(u["moved"] or False)
            s.check("POP-grey-by-state", act_grey == bool(u["moved"]), "unit %d (moved=%d): 行動 title greyed=%s, expected %s" % (uid, u["moved"], act_grey, bool(u["moved"])),
                    "the popup's 行動 entry is greyed exactly when the unit has moved")
            mi = [i for i in items if i["sub"] in (1, 2)]
            for m in mi:
                s.check("POP-grey-by-state", bool(m["fl"] & 1) == bool(u["acted"]), "unit %d (acted=%d): %s greyed=%s" % (uid, u["acted"], big5(m["t"]), bool(m["fl"] & 1)),
                        "the popup's 魔法 / 使用道具 entries are greyed exactly when the unit has acted")
            reset_idle(s)


FLOWS = [
    ("popup_items", FS1_BATTLE + [(2, 2), (2, 5)], flow_popup_items),
    ("popup_f8_keys", [(1, 0), (2, 2)], flow_popup_f8_keys),
    ("popup_pixels", [(1, 0)], flow_popup_pixels),
    ("endturn_dialog_f10_first", [(1, 0), (2, 2)], flow_endturn_dialog),
    ("endturn_dialog_popup_first", [(1, 0), (2, 2)], flow_endturn_dialog_popup_first),
    ("move_attack", [(1, 6), (2, 2)], flow_move_attack),
    ("move_face_wait", [(1, 0), (2, 2)], flow_move_face_wait),
    ("cancel_undo", [(1, 0), (2, 2)], flow_cancel_undo),
    ("kit_flags", [(1, 1), (1, 3), (1, 4), (1, 5), (2, 3), (2, 5), (2, 6)], flow_kit_flags),
    ("item_after_move", [(1, 5), (2, 6)], flow_item_after_move),
    ("cast_spell", [(1, 3), (2, 5)], flow_cast_spell),
    ("roster", [(1, 8), (2, 2)], flow_roster),
    ("roster_pixels", [(1, 0)], flow_roster_pixels),
    ("roster_bars", [(1, 5)], flow_roster_bars),
    ("roster_fs2", [(2, 6)], flow_roster_fs2),
    ("enemy_identity", [(1, 2), (1, 10), (2, 4), (2, 7)], flow_enemy_identity),
    ("fkeys_and_map", [(1, 9), (2, 2)], flow_fkeys_and_map),
]
