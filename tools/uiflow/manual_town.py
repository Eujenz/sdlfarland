"""Manual checklist 2-1 .. 2-7 (FS2 town hub, SAVE00 / SAVE01): hotspots, cursor, name balloons, the right-click menu, F2 roster, the shops.
The hotspot table (hit and label rectangles, names) is read straight from the ORIGINAL FS2 FS.EXE (0x45fda0, 15 records of 0x28 bytes), so the
port's hit test is checked against the exe's data, not against itself."""
import os
import struct

from harness import Fail, big5, find_up, FRAME_MS, gamedata
from helpers import *
from flows import reset_idle
from manual_flows import cid, ptr, warps, texts, find_text, text_center, diff_box, CUR
from manual_shop import digits_at, num_right_of


def exe_hotspots():
    """[(index, hit rect (l,t,r,b), label rect, name)] of the FS2 exe"""
    d = (gamedata(2) / "FS.EXE").read_bytes()
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    nsec = struct.unpack_from("<H", d, pe + 6)[0]
    opt = struct.unpack_from("<H", d, pe + 20)[0]
    base = struct.unpack_from("<I", d, pe + 24 + 28)[0]
    secs = []
    o = pe + 24 + opt
    for i in range(nsec):
        vs, va, rs, rp = struct.unpack_from("<IIII", d, o + 8)
        secs.append((va, vs, rp, rs))
        o += 40

    def rd(va, n):
        r = va - base
        for (sva, vs, rp, rs) in secs:
            if sva <= r < sva + max(vs, rs):
                return d[rp + r - sva:rp + r - sva + n]
        return b""

    out = []
    for i in range(15):
        rec = rd(0x45FDA0 + i * 0x28, 0x28)
        v = struct.unpack_from("<10I", rec)
        nm = rd(v[9], 40).split(b"\0")[0].decode("big5", errors="replace")
        out.append((i, tuple(v[0:4]), tuple(v[4:8]), nm))
    return out


def to_town(s):
    s.textlog(True)
    for _ in range(40):
        s.run(10)
        if s.cur["mode"] == "town":
            s.run(10)
            return True
    return False


def flow_town(s):
    """2-1 / 2-2 / 2-7 / 2-4"""
    ok = to_town(s)
    s.check("TOWN-reached", ok, "the save did not land in the town hub (mode %s)" % s.cur["mode"], "the FS2 town save loads into the town map")
    if not ok:
        return
    hs = exe_hotspots()
    en = s.cur["town"]["en"]
    on = [h for h in hs if en >> h[0] & 1]
    s.check("TOWN-enabled", len(on) >= 2, "enabled hotspot mask %s" % en, "some places are enabled")
    s.move(5, 5)
    s.run(4)
    base = s.image("town_idle")
    s.check("TOWN-idle-arrow", cid(s) == CUR["ARROW"] and s.cur["town"]["hov"] == -1, "idle cursor %s hover %s" % (cid(s), s.cur["town"]["hov"]), "away from the places the cursor is the arrow (102)")
    for (i, hit, lab, nm) in hs:
        cx, cy = (hit[0] + hit[2]) // 2, (hit[1] + hit[3]) // 2
        s.move(cx, cy)
        s.run(2)
        hov = s.cur["town"]["hov"]
        if en >> i & 1:
            s.check("TOWN-hover", hov == i, "pointer at the middle %s,%s of hotspot %d (%s): hover %s" % (cx, cy, i, nm, hov), "the pointer over an enabled place selects it")
            s.check("TOWN-hand", cid(s) == CUR["TOWN"], "over place %d (%s) the cursor is %s, expected the pointing hand 161" % (i, nm, cid(s)), "over a place the cursor is the pointing hand (161)")
            im = s.image("town_hot%d" % i)
            lb = (lab[0], lab[1], lab[2], lab[3])
            s.check("TOWN-balloon", diff_box(base, im, lb) > 40, "no name balloon appeared in the label rectangle %s of %s" % (lb, nm), "the place's name balloon appears in its label rectangle")
            # just outside the hit rectangle (and outside all the others): no hover
            for (ox, oy) in ((hit[0] - 3, cy), (hit[2] + 3, cy)):
                s.move(ox, oy)
                s.run(2)
                hv = s.cur["town"]["hov"]
                inside_other = [h2 for h2 in hs if (en >> h2[0] & 1) and h2[1][0] <= ox < h2[1][2] and h2[1][1] <= oy < h2[1][3]]
                s.check("TOWN-hit-edge", (hv == -1) == (not inside_other) and hv != i, "pointer 3 px outside the hit rectangle of %s at %s,%s: hover %s" % (nm, ox, oy, hv), "the hit area ends at the exe's rectangle")
        else:
            others = [h2 for h2 in hs if (en >> h2[0] & 1) and h2[1][0] <= cx < h2[1][2] and h2[1][1] <= cy < h2[1][3]]
            s.check("TOWN-disabled", (hov == -1) or bool(others), "disabled place %d (%s) is selectable (hover %s)" % (i, nm, hov), "a disabled place does not react")
    # click on empty ground toggles all names
    s.move(5, 5)
    s.click(5, 5, settle=3)
    s.check("TOWN-show-all-on", s.cur["town"]["all"] == 1, "a click on empty ground did not show all names", "a click on empty ground shows all the names")
    s.click(5, 5, settle=3)
    s.check("TOWN-show-all-off", s.cur["town"]["all"] == 0, "the second click did not hide the names", "a second click hides them again")
    # right-click menu
    base2 = set(texts(s))
    s.click(320, 240, "R", settle=4)
    ents = sorted([(t[1], t[5].strip()) for t in texts(s) if t not in base2 and 320 <= t[0] <= 340 and t[5].strip()])
    labs = [e[1] for e in ents]
    s.check("TOWN-menu-items", labs[:5] == ["移動", "顯示可去的場所", "人物一覽", "全畫面顯示", "系統"], "right-click menu: %s" % labs, "the right-click menu: 移動 / 顯示可去的場所 / 人物一覽 / 全畫面顯示 / 系統")
    s.check("TOWN-menu-position", bool(ents) and 320 <= min(t[0] for t in texts(s) if t[5].strip() == "移動") <= 335 and 240 <= ents[0][0] <= 255,
            "first menu row text at %s for a right click at 320,240" % (ents[:1],), "the menu opens at the pointer")
    s.check("TOWN-menu-cursor", cid(s) == CUR["ARROW"] or cid(s) == CUR["SYSTEM"], "cursor over the menu %s" % cid(s))
    # 移動 sub-list: the enabled places
    mv = [t for t in texts(s) if t[5].strip() == "移動" and t[0] < 400]
    if mv:
        s.move(*text_center(mv[0]))
        s.run(3)
        sub = sorted([(t[1], t[5].strip()) for t in texts(s) if t not in base2 and t[0] != 329 and t[5].strip() and t[5].strip() not in (">", "F2", "F4")])
        names = [h[3] for h in hs if en >> h[0] & 1]
        s.check("TOWN-move-list", set(names) <= {x[1] for x in sub} and len(sub) >= len(names), "移動 sub-list %s, enabled places %s" % ([x[1] for x in sub], names),
                "移動 lists exactly the enabled places")
    s.key("Escape")
    s.run(3)
    # F2 roster of the hub
    s.key("F2")
    s.run(4)
    s.check("TOWN-roster", P(s.cur)["uis"] == UIK["ROSTER"], "F2 opened no roster in the town (uis=%s)" % P(s.cur)["uis"], "F2 opens the roster in the town")
    if P(s.cur)["uis"] == UIK["ROSTER"]:
        names = [t for t in texts(s) if t[0] == 88 and t[3] == 18 and t[5].strip()]
        mvb = find_text(s, "移動")
        s.check("TOWN-roster-count", len(names) >= 2, "roster rows %s" % [t[5] for t in names], "the roster lists the party")
        s.png("town_roster")
        s.key("Escape")
        s.run(3)
        s.check("TOWN-roster-closes", P(s.cur)["uis"] < 0 and s.cur["mode"] == "town", "Esc left mode %s uis %s" % (s.cur["mode"], P(s.cur)["uis"]), "Esc closes the roster and returns to the town")


def flow_town_shops(s):
    """2-3 / 2-6: the weapon shop and the general store of the hub: click the place, click through the scene to the shop screen, check its rows,
    buy equipment (who dialog) and a consumable (quantity dialog), sell in the roster"""
    ok = to_town(s)
    s.check("TSHOP-town", ok, "no town")
    if not ok:
        return
    hs = exe_hotspots()
    en = s.cur["town"]["en"]
    for idx, what in ((3, "weapon"), (4, "store")):
        h = hs[idx]
        if not en >> idx & 1:
            s.check("TSHOP-enabled", False, "place %s not enabled in this save (mask %d)" % (h[3], en))
            continue
        cx, cy = (h[1][0] + h[1][2]) // 2, (h[1][1] + h[1][3]) // 2
        s.move(cx, cy)
        s.click(cx, cy, settle=3)
        reached = False
        for i in range(160):
            s.run(8)
            if P(s.cur)["uis"] == UIK["SHOP"]:
                reached = True
                break
            if s.cur["mode"] in ("script", "scene"):
                s.click(300, 300, settle=1)
        s.check("TSHOP-reached", reached, "clicking the %s did not reach a shop screen (mode %s)" % (what, s.cur["mode"]), "the %s place leads to its shop screen" % what)
        if not reached:
            continue
        s.run(6)
        s.png("tshop_%s" % what)
        rows = sorted([(t[1], t[5].strip()) for t in texts(s) if t[3] == 20 and t[5].strip() and t[0] < 300 and t[1] > 100])
        ys = [y for y, _ in rows]
        s.check("TSHOP-rows", len(rows) >= 3, "shop rows %s" % rows[:5], "the shop lists items")
        s.check("TSHOP-row-pitch", len(set(b - a for a, b in zip(ys, ys[1:]))) <= 1, "row y positions %s" % ys, "the rows are evenly spaced")
        buy = find_text(s, "購買")
        g0 = s.cur["gold"]
        if rows and buy:
            s.click(200, rows[0][0] + 10, settle=3)
            s.click(*text_center(buy[0]), settle=3)
            q = find_text(s, "幾個")
            who = find_text(s, "誰要買")
            s.check("TSHOP-buy-dialog", bool(q) or bool(who), "購買 opened neither the quantity nor the who dialog", "購買 opens the quantity / who dialog")
            if q:
                yes = [t for t in texts(s) if t[5].strip() == "買了！"]
                s.check("TSHOP-qty-buttons", bool(yes) and bool([t for t in texts(s) if t[5].strip() == "不買"]), "FS2 quantity dialog buttons 買了！ / 不買 missing")
                if yes:
                    s.click(*text_center(yes[0]), settle=4)
                    s.check("TSHOP-gold-down", s.cur["gold"] < g0, "gold %d -> %d after buying" % (g0, s.cur["gold"]), "buying takes gold")
            elif who:
                names = [t for t in texts(s) if 150 <= t[0] <= 300 and 140 <= t[1] <= 300 and t[3] == 20]
                if names:
                    s.click(180, names[0][1] + 8, settle=3)
                    ok_b = [t for t in texts(s) if t[5].strip() in ("買了", "買了！")]
                    s.check("TSHOP-who-ok-button", bool(ok_b), "no 買了 button in the who dialog")
                    if ok_b:
                        s.click(*text_center(ok_b[0]), settle=4)
                        s.check("TSHOP-gold-down", s.cur["gold"] < g0, "gold %d -> %d after buying equipment" % (g0, s.cur["gold"]), "buying takes gold")
        leave = find_text(s, "走出商店")
        if leave:
            s.click(*text_center(leave[0]), settle=3)
            s.key("y")
            s.run(40)
            for _ in range(60):
                if s.cur["mode"] == "town":
                    break
                s.click(300, 300, settle=2)
                s.run(6)
            s.check("TSHOP-back-to-town", s.cur["mode"] == "town", "after leaving the shop the game is in mode %s" % s.cur["mode"], "leaving the shop returns to the town")


FLOWS = [
    ("town_hub", [(2, 0), (2, 1)], flow_town),
    ("town_shops", [(2, 0), (2, 1)], flow_town_shops),
]
