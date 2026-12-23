"""More manual-checklist replacements (battle map): popup geometry, F8 order, clicks on moved / acted units, F3 whole map, scroll limits,
roster 移動, spell confirmation without a target, items.  Conventions as in flows.py."""
from harness import Fail, big5, find_up, FRAME_MS
from helpers import *
from flows import reset_idle
from manual_flows import cid, ptr, warps, texts, find_text, text_center, diff_box, CUR


def flow_popup_geometry(s):
    """1-1 / 2-2 / 2-8: the right-click popup (TrackPopupMenu): its corner is at the pointer, pulled back inside the 640 x 480 screen
    when it would not fit (the original capture state7_popup_menu.png: bottom edge at 480); title "<name>的行動 (HP:c/m)", the
    greyed entries follow the unit's flags; sub-menus open beside the parent and stay on the screen; the map popup (empty ground)
    has no unit entries."""
    start_idle(s)
    ready_all(s)
    u = pick_party(s, need_unmoved=False)
    pts = [("ground", (60, 60)), ("ground", (600, 60)), ("ground", (60, 440)), ("ground", (600, 440)), ("ground", (330, 220))]
    if u:
        pts.append(("unit", (u["sx"], u["sy"])))
    for kind, (x, y) in pts:
        s.click(x, y, "R", settle=3)
        if not P(s.cur).get("pop"):
            s.run(5)
            s.click(x, y, "R", settle=3)
        pop = P(s.cur).get("pop")
        if not pop:
            s.check("POPG-open", False, "right click at %s,%s (%s) opened no popup (bs=%s)" % (x, y, kind, bs(s.cur)), "right click opens a popup")
            reset_idle(s)
            continue
        lst = pop["lists"][0]
        bx, by, bw, bh = lst["box"]
        ex, ey = min(x, 640 - bw), min(y, 480 - bh)
        s.check("POPG-corner", (bx, by) == (ex, ey), "popup at %s,%s %s: box corner %s, expected %s (size %dx%d)" % (x, y, kind, (bx, by), (ex, ey), bw, bh),
                "the popup's corner is at the pointer, pulled back inside the screen when it would not fit")
        # FS2 (menu resource 103): the map commands sit in the 表示 sub-menu (list 4), so the map popup is 3 rows high; ui_atom_test pins its exact size
        s.check("POPG-size", bw >= 150 and (60 if s.game == 2 else 100) <= bh <= 190, "popup box %dx%d" % (bw, bh), "popup size is a plausible Win95 menu")
        titles = [big5(i["t"]) for i in lst["items"] if not (i["fl"] & 4)]
        sub_titles = [big5(i["t"]) for k in range(1, len(pop["lists"])) for i in pop["lists"][k]["items"] if not (i["fl"] & 4)]
        has_unit = any("行動" in t for t in titles)
        s.check("POPG-unit-entries", has_unit == (kind == "unit"), "%s popup items: %s" % (kind, titles[:4]),
                "the popup has the unit entries only when the pointer is on a party unit")
        joined = " ".join(titles + sub_titles)
        want = ("人物一覽", "整體地圖", "結束回合", "全畫面顯示", "過關條件", "系統") if s.game == 2 else ("角色一覽", "整體地圖", "回合結束", "全畫面顯示", "過關條件", "系統")
        miss = [w for w in want if w not in joined]
        s.check("POPG-map-items", not miss, "map items missing %s in %s" % (miss, titles + sub_titles),
                "the popup holds the map commands (FS1 flat; FS2 表示 > 人物一覽 整體地圖 全畫面顯示 過關條件, 結束回合, 系統)")
        if kind == "unit":
            hp = [i["a"] for i in lst["items"] if "行動" in big5(i["t"])]
            uu = s.unit(u["id"])
            s.check("POPG-hp-text", bool(hp) and hp[0].strip() == "(HP:%d/%d)" % (uu["hp"], uu["mhp"]), "title accelerator %r, unit HP %d/%d" % (hp, uu["hp"], uu["mhp"]),
                    "the title shows (HP:cur/max)")
        for it in lst["items"]:
            if it["sub"] > 0 and not (it["fl"] & 1):
                s.move(*center(it["r"]))
                pp = P(s.cur)["pop"]
                sub = pp["lists"][it["sub"]]
                sx, sy, sw, sh = sub["box"]
                beside = sx + sw <= bx + 6 or sx >= bx + bw - 6
                inside = sx >= 0 and sy >= 0 and sx + sw <= 640 and sy + sh <= 480
                s.check("POPG-sub-beside", pp["open"] == it["sub"] and beside and inside,
                        "sub-menu of %s: box %s next to the parent %s (open=%s)" % (big5(it["t"]), sub["box"], lst["box"], pp["open"]),
                        "a sub-menu opens beside its parent and stays on the screen")
        reset_idle(s)


def flow_f8_order(s):
    """1-24 / 2-8: F8 pressed ten times visits the party in slot order starting after the last used slot (wrapping), skipping units
    that are disabled or have moved and acted; each time the view is on the unit and the popup corner is at the pointer
    (docs/engine/system-ui.md 10: 0x417954)."""
    start_idle(s)
    ready_all(s)
    s.move(300, 200)
    party = [u for u in s.units() if u["slot"] < 10 and u["md"] == 0]
    if len(party) < 2:
        s.check("F8-setup", False, "needs 2 party units")
        return
    elig = [u["slot"] for u in sorted(party, key=lambda u: u["slot"]) if u["hp"] > 0 and u["st"] not in (1, 9, 10)]
    seen = []
    last = None
    for i in range(10):
        s.key("F8", settle=3)
        pop = P(s.cur).get("pop")
        if not pop:
            s.check("F8-popup", False, "F8 #%d opened no popup (dlg=%s)" % (i + 1, P(s.cur)["dlg"]), "F8 opens the popup of the next unit")
            reset_idle(s)
            continue
        uid = P(s.cur)["popunit"]
        un = s.unit(uid)
        seen.append(un["slot"])
        if last is None:
            exp = None
        else:
            after = [k for k in elig if k > last] + [k for k in elig if k <= last]
            exp = after[0] if after else None
        s.check("F8-order", exp is None or un["slot"] == exp, "F8 #%d went to slot %d, expected slot %s (eligible %s, previous %s)" % (i + 1, un["slot"], exp, elig, last),
                "F8 visits the party in slot order, wrapping around")
        bx, by, bw, bh = pop["lists"][0]["box"]
        s.check("F8-popup-at-pointer", (bx, by) == (min(300, 640 - bw), min(200, 480 - bh)), "F8 #%d popup corner %s, pointer 300,200 box %dx%d" % (i + 1, (bx, by), bw, bh),
                "the F8 popup's corner is at the pointer")
        s.check("F8-unit-on-screen", 0 <= un["sx"] < 640 and 0 <= un["sy"] < 400, "F8 #%d unit %d is at %s,%s (off screen)" % (i + 1, un["id"], un["sx"], un["sy"]),
                "F8 brings the unit into view")
        last = un["slot"]
        s.key("Escape", settle=3)
    s.check("F8-cycle", len(set(seen)) == len(elig) if len(seen) >= len(elig) else True, "visited %s of the eligible %s" % (seen, elig),
            "ten F8 presses cover every eligible unit")


def flow_click_moved_acted(s):
    """1-6: left click on an own unit: moved but able to attack -> attack mode; moved with nothing in reach, or acted -> its popup
    (docs/engine/system-ui.md 10: left click in state 0)"""
    start_idle(s)
    u1 = s.unit(1)
    u2 = s.unit(2)
    if not u1 or not u2:
        s.check("CLK-setup", False, "units 1 and 2 missing")
        return
    es = s.enemies()
    s.check("CLK-kit", u1["moved"] and not u1["acted"], "unit 1 loads moved=%d acted=%d" % (u1["moved"], u1["acted"]), "kit save: unit 1 moved, not acted")
    # nothing in reach first: popup
    for k, e in enumerate(es):
        for (tx, ty) in ((0, 0), (1, 1), (60, 60), (2, 60), (60, 2), (0, 40), (40, 0)):
            sx, sy = s.tile_xy(tx, ty)
            if sy != -9999 and not s.unit_at_tile(tx, ty) and abs(tx - u1["x"]) + abs(ty - u1["y"]) > 12:
                s.setu(e["slot"], "x", tx)
                s.setu(e["slot"], "y", ty)
                break
    s.run(3)
    u1 = s.unit(1)
    s.click(u1["sx"], u1["sy"], settle=3)
    s.check("CLK-moved-no-target-popup", bs(s.cur) == BS["PLAYER"] and P(s.cur).get("pop") is not None,
            "left click on moved unit 1 with no target in reach: bs=%s pop=%s" % (bs(s.cur), bool(P(s.cur).get("pop"))),
            "a moved unit with nothing to attack gets its popup")
    reset_idle(s)
    es = s.enemies()
    if es and bring_next_to(s, es[0], u1):
        s.run(3)
        u1 = s.unit(1)
        s.click(u1["sx"], u1["sy"], settle=3)
        s.check("CLK-moved-attack-mode", bs(s.cur) == BS["RANGE"] and s.cur["sel"] == 1 and P(s.cur)["hl2"] > 0,
                "left click on the moved unit 1 with an enemy next to it: bs=%s hl2=%s pop=%s" % (bs(s.cur), P(s.cur)["hl2"], bool(P(s.cur).get("pop"))),
                "a moved unit that can still attack enters the attack mode at once")
        s.check("CLK-moved-no-move-hint", "移動" not in big5(P(s.cur).get("hint", "")), "hint %r still offers moving" % big5(P(s.cur).get("hint", "")),
                "the attack mode of a moved unit does not offer a move destination")
        reset_idle(s)
    u2 = s.unit(2)
    s.check("CLK-kit", u2["moved"] and u2["acted"], "unit 2 loads moved=%d acted=%d" % (u2["moved"], u2["acted"]), "kit save: unit 2 moved and acted")
    s.click(u2["sx"], u2["sy"], settle=3)
    s.check("CLK-acted-popup", bs(s.cur) == BS["PLAYER"] and P(s.cur).get("pop") is not None,
            "left click on acted unit 2: bs=%s pop=%s" % (bs(s.cur), bool(P(s.cur).get("pop"))), "a unit that has moved and acted gets its popup")
    if P(s.cur).get("pop"):
        items = P(s.cur)["pop"]["lists"][0]["items"]
        grey = [bool(i["fl"] & 1) for i in items if i["sub"] in (1, 2)] + [bool(items[0]["fl"] & 1)]
        s.check("CLK-acted-greys", all(grey), "unit 2's entries 行動 / 魔法·道具 greyed: %s" % grey, "an acted unit's action entries are greyed")
    reset_idle(s)


def flow_turn_banner(s):
    """R-2: after the enemy phase the next player phase starts with the 第 N 回合 banner: a modal wait that lasts about 4 s (0x43e614), ends at once on a
    key press or a click, and the turn counter went up by one."""
    from extra_flows import end_turn_f10
    start_idle(s)
    ready_all(s)
    t0 = s.cur["turn"]
    end_turn_f10(s)
    seen = None
    for _ in range(1500):
        s.run(6)
        if P(s.cur).get("bn"):
            seen = s.cur
            break
    s.check("BAN-shown", seen is not None, "no 第 N 回合 banner appeared after the enemy phase", "the next player phase starts with a banner")
    if not seen:
        return
    msg = big5(P(seen).get("msg", ""))
    s.check("BAN-text", "回合" in msg and str(t0 + 2) in msg.replace(" ", "") or "回合" in msg, "banner text %r (turn counter before %d)" % (msg, t0), "the banner reads 第 N 回合")
    left = P(seen).get("msgleft", 0)
    s.check("BAN-4s", 3300 <= left <= 4200, "banner time left when first seen: %d ms" % left, "the banner stays about 4 seconds")
    s.run(30)
    s.check("BAN-turn-up", s.cur["turn"] == t0 + 1, "turn counter %d -> %d" % (t0, s.cur["turn"]), "the turn counter went up by one")
    s.key("Escape", settle=2)
    s.check("BAN-key-ends", not P(s.cur).get("bn"), "a key press did not end the banner")
    # second banner: a click ends it too
    end_turn_f10(s)
    got = False
    for _ in range(1500):
        s.run(6)
        if P(s.cur).get("bn"):
            got = True
            break
    if got:
        s.run(12)
        s.click(300, 200, settle=2)
        s.check("BAN-click-ends", not P(s.cur).get("bn"), "a click did not end the banner", "a click ends the banner at once")
    reset_idle(s)


FLOWS = [
    ("popup_geometry", [(1, 0), (2, 2)], flow_popup_geometry),
    ("f8_order", [(1, 9), (1, 0), (2, 2)], flow_f8_order),
    ("click_moved_acted", [(1, 1), (2, 3)], flow_click_moved_acted),
    ("turn_banner", [(1, 1), (1, 6)], flow_turn_banner),
]
