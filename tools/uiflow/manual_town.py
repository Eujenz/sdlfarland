"""Manual checklist 2-1 .. 2-7 (FS2 town hub, SAVE00 / SAVE01): hotspots, cursor, name balloons, the right-click menu, F2 roster, the shops.
The hotspot table (hit and label rectangles, names) is read straight from the ORIGINAL FS2 FS.EXE (0x45fda0, 15 records of 0x28 bytes), so the
port's hit test is checked against the exe's data, not against itself."""
import os
import re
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


def exe_town_menu():
    """the town name popup of the ORIGINAL exe: menu resource 0x67, sub-menu 6 (named 奧特蘭克達), as nested
    [(text without &, accel, id, children or None)]; the resource texts are Unicode"""
    d = (gamedata(2) / "FS.EXE").read_bytes()
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    nsec = struct.unpack_from("<H", d, pe + 6)[0]
    opt = struct.unpack_from("<H", d, pe + 20)[0]
    secs = []
    o = pe + 24 + opt
    for i in range(nsec):
        vs, va, rs_, rp = struct.unpack_from("<IIII", d, o + 8)
        secs.append((va, max(vs, rs_), rp))
        o += 40

    def off(r):
        for va, sz, rp in secs:
            if va <= r < va + sz:
                return rp + r - va

    rs = off(struct.unpack_from("<I", d, pe + 24 + 96 + 16)[0])

    def ents(o):
        n = struct.unpack_from("<HH", d, o + 12)
        return [struct.unpack_from("<II", d, o + 16 + 8 * i) for i in range(n[0] + n[1])]

    blob = None
    for tid, so in ents(rs):
        if tid == 4:
            for nid, so2 in ents(rs + (so & 0x7FFFFFFF)):
                if nid == 0x67:
                    for lid, so3 in ents(rs + (so2 & 0x7FFFFFFF)):
                        dr, sz = struct.unpack_from("<II", d, rs + so3)
                        blob = d[off(dr):off(dr) + sz]
    assert blob

    def s16(p):
        e = p
        while blob[e:e + 2] != b"\0\0" or (e - p) % 2:
            e += 1
        return blob[p:e].decode("utf-16le"), e + 2

    def parse(p):
        items = []
        while True:
            fl = struct.unpack_from("<H", blob, p)[0]
            p += 2
            if fl & 0x10:
                t, p = s16(p)
                kids, p = parse(p)
                items.append((t, 0, kids))
            else:
                cid = struct.unpack_from("<H", blob, p)[0]
                t, p = s16(p + 2)
                items.append((t, cid, None))
            if fl & 0x80:
                return items, p

    items, _ = parse(4)
    pop = [it for it in items if it[0] == "奧特蘭克達"][0]

    def norm(its):
        out = []
        for (t, cid, kids) in its:
            acc = ""
            if "\t" in t:
                t, acc = t.split("\t", 1)
            t = re.sub(r"\(&(.)\)", lambda m: "(" + m.group(1) + ")", t)
            t = t.replace("&", "")
            out.append((t, acc, cid, norm(kids) if kids is not None else None))
        return out

    return norm(pop[2])


def popup_ui(s):
    """the open popup (state trace "tpop": lists / items / rectangles, texts decoded), or None"""
    p = s.cur.get("tpop")
    if not p:
        return None
    for l in p["lists"]:
        for it in l["items"]:
            if isinstance(it["t"], str) and "t_dec" not in it:
                it["t_dec"] = big5(it["t"])
    return p


def tx(it):
    return it.get("t_dec", it["t"])


def check_menu(s, hs, en):
    """2-4: the right-click menu. In the original it is a standard Windows popup (menu resource 0x67 sub-menu 6, 18 px rows) with the place list
    inserted at position 0; the port draws it with the same Win95 popup as the battle menu"""
    exe = exe_town_menu()
    s.move(320, 240)
    s.click(320, 240, "R", settle=4)
    pop = popup_ui(s)
    s.check("TOWN-menu-open", pop is not None, "a right click on the ground opened no popup", "a right click opens the popup menu")
    if not pop:
        return
    L0 = pop["lists"][0]
    names = [h[3] for h in hs if en >> h[0] & 1]
    texts0 = [tx(it) for it in L0["items"]]
    want0 = ["移動(M)"] + [e[0] for e in exe]
    s.check("TOWN-menu-items", texts0 == want0, "popup items %s, exe %s" % (texts0, want0), "移動 / 顯示可去的場所 / 人物一覽 / 全畫面顯示 / 系統 as in the exe resource")
    accs = [it["a"] for it in L0["items"]]
    s.check("TOWN-menu-accel", accs == [""] + [e[1] for e in exe], "accelerator texts %s" % accs, "F2 / F4 shown right-aligned like the exe resource")
    box = L0["box"]
    s.check("TOWN-menu-position", box[0] == 320 and box[1] == 240, "box %s for a right click at 320,240" % box, "the popup opens at the pointer")
    rows = [it["r"] for it in L0["items"]]
    s.check("TOWN-menu-rows", all(r[3] == 18 for r in rows) and rows[0][1] == box[1] + 3 and all(b[1] == a[1] + a[3] for a, b in zip(rows, rows[1:])) and box[3] == 18 * len(rows) + 6,
            "rows %s box %s" % (rows, box), "18 px rows inside a 3 px bevel (standard Windows menu metrics)")
    s.check("TOWN-menu-cursor", cid(s) == CUR["ARROW"] or cid(s) == CUR["SYSTEM"], "cursor over the menu %s" % cid(s))
    s.png("town_menu")
    # hovering over 移動 opens the place list: exactly the enabled places, id = 100 + place index
    r0 = L0["items"][0]["r"]
    s.move(r0[0] + 20, r0[1] + 9)
    s.run(3)
    pop = popup_ui(s)
    s.check("TOWN-menu-hot", pop["hot"][0] == 0 and pop["open"] == 1, "hot %s open %s after hovering 移動" % (pop["hot"], pop["open"]), "hovering a row highlights it and opens its sub-menu")
    L1 = pop["lists"][1]
    ids = [it["id"] - 100 for it in L1["items"]]
    s.check("TOWN-move-list", [tx(it) for it in L1["items"]] == names and ids == [h[0] for h in hs if en >> h[0] & 1],
            "移動 list %s ids %s, enabled places %s" % ([tx(it) for it in L1["items"]], ids, names), "移動 lists exactly the enabled places, command = place index")
    s.check("TOWN-move-rows", all(it["r"][3] == 18 for it in L1["items"]), "place rows %s" % [it["r"] for it in L1["items"]], "the place list has 18 px rows too")
    # 系統 sub-menu: the exe's Load / Save / separator / Options / Quit
    sysi = [i for i, e in enumerate(exe) if e[3] is not None][0]
    sys_row = L0["items"][sysi + 1]
    s.move(sys_row["r"][0] + 20, sys_row["r"][1] + 9)
    s.run(3)
    pop = popup_ui(s)
    L2 = pop["lists"][2]
    got = [(tx(it), it["a"]) if not it["fl"] & 4 else ("", "") for it in L2["items"]]
    wantsys = [(e[0], e[1]) for e in exe[sysi][3]]
    s.check("TOWN-system-list", pop["open"] == 2 and got == wantsys, "系統 list %s, exe %s" % (got, wantsys), "系統 lists 讀取 F1 / 儲存 F5 / --- / 環境設定 F11 / 結束遊戲 ALT+F4 like the exe")
    if s.slot == 0:  # V22: box widths measured on the live original (right click at 200,150: main 166, 移動 list 84, 系統 list 158; a sub-menu overlaps its parent by 6 px)
        b0, b1, b2 = pop["lists"][0]["box"], pop["lists"][1]["box"], pop["lists"][2]["box"]
        s.check("TOWN-menu-width", b0[2] == 166 and b1[2] == 84 and b2[2] == 158 and b1[0] == b0[0] + b0[2] - 6 and b2[0] == b0[0] + b0[2] - 6,
                "widths main %s, 移動 %s, 系統 %s; sub x %s %s (main x %s)" % (b0[2], b1[2], b2[2], b1[0], b2[0], b0[0]),
                "the popup boxes are as wide as the original's (166 / 84 / 158), sub-menus overlap their parent by 6 px")
    s.check("TOWN-system-sep", [bool(it["fl"] & 4) for it in L2["items"]] == [e[2] == 0 for e in exe[sysi][3]] and L2["items"][2]["r"][3] == 9,
            "separator flags %s" % [it["fl"] for it in L2["items"]], "the separator is a 9 px row")
    s.key("Escape")
    s.run(3)
    s.check("TOWN-menu-esc", popup_ui(s) is None, "Esc left the popup open", "Esc closes the popup")

    def open_menu():
        s.move(320, 240)
        s.click(320, 240, "R", settle=3)
        return popup_ui(s)

    # click dispatch: names toggle (and the popup closes), roster, load, save
    all0 = s.cur["town"]["all"]
    pop = open_menu()
    ok = pop is not None and click_item(s, pop, 200)
    s.check("TOWN-menu-names", ok and s.cur["town"]["all"] == 1 - all0 and popup_ui(s) is None, "顯示可去的場所: all %s -> %s" % (all0, s.cur["town"]["all"]), "顯示可去的場所 toggles all names and closes the popup")
    if s.cur["town"]["all"] != all0:
        s.click(5, 5, settle=3)
    for ident, kind, nm in ((201, "ROSTER", "人物一覽"), (203, "LOAD", "讀取"), (204, "SAVE", "儲存")):
        pop = open_menu()
        ok = pop is not None and click_item(s, pop, ident)
        s.check("TOWN-menu-" + kind.lower(), ok and P(s.cur)["uis"] == UIK[kind], "%s: uis=%s" % (nm, P(s.cur)["uis"]), "%s opens its screen" % nm)
        s.key("Escape")
        s.run(15)
    # a click outside closes the popup and does not toggle the names
    pop = open_menu()
    all0 = s.cur["town"]["all"]
    s.click(5, 5, settle=3)
    s.check("TOWN-menu-outside", popup_ui(s) is None and s.cur["town"]["all"] == all0, "click outside: popup %s all %s" % (popup_ui(s) is not None, s.cur["town"]["all"]), "a click outside only closes the popup")
    # keyboard: Down, Right opens the place list; Esc, Esc close
    pop = open_menu()
    s.key("Down")
    s.key("Right")
    s.run(3)
    pop = popup_ui(s)
    s.check("TOWN-menu-keys", pop is not None and pop["open"] == 1 and pop["focus"] == 1, "Down+Right: %s" % (pop and [pop["hot"], pop["open"], pop["focus"]],), "the keyboard walks the menu like a Windows menu")
    s.key("Escape")
    s.key("Escape")
    s.run(3)
    s.check("TOWN-menu-closed", popup_ui(s) is None, "popup still open after Esc Esc", "Esc closes the sub-menu then the popup")


def click_item(s, pop, ident):
    for li, l in enumerate(pop["lists"]):
        for it in l["items"]:
            if it["id"] == ident and ident != 0:
                if li:
                    par = [p for p in pop["lists"][0]["items"] if p["sub"] == li][0]
                    s.move(par["r"][0] + 20, par["r"][1] + 9)
                    s.run(2)
                s.click(it["r"][0] + 20, it["r"][1] + 9, settle=4)
                return True
    return False


def check_menu_goto(s, hs, en):
    """choosing a place in the 移動 list = clicking it on the map"""
    s.move(320, 240)
    s.click(320, 240, "R", settle=3)
    pop = popup_ui(s)
    first = [h for h in hs if en >> h[0] & 1][0]
    ok = pop is not None and click_item(s, pop, 100 + first[0])
    s.run(10)
    s.check("TOWN-menu-goto", ok and s.cur["mode"] != "town", "choosing %s from 移動 did not leave the hub (mode %s)" % (first[3], s.cur["mode"]), "choosing a place in 移動 enters it")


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
    check_menu(s, hs, en)
    # F2 roster of the hub
    s.key("F2")
    s.run(4)
    s.check("TOWN-roster", P(s.cur)["uis"] == UIK["ROSTER"], "F2 opened no roster in the town (uis=%s)" % P(s.cur)["uis"], "F2 opens the roster in the town")
    if P(s.cur)["uis"] == UIK["ROSTER"]:
        # unit names: FS1 list from x 22 (+66), FS2's narrower dialog from x 56 (+66, 1 px left for its 細明體)
        names = [t for t in texts(s) if (t[0] == 121 if s.game == 2 else t[0] == 88 and t[3] == 18) and t[5].strip()]
        mvb = find_text(s, "移動")
        s.check("TOWN-roster-count", len(names) >= 2, "roster rows %s" % [t[5] for t in names], "the roster lists the party")
        s.png("town_roster")
        s.key("Escape")
        s.run(3)
        s.check("TOWN-roster-closes", P(s.cur)["uis"] < 0 and s.cur["mode"] == "town", "Esc left mode %s uis %s" % (s.cur["mode"], P(s.cur)["uis"]), "Esc closes the roster and returns to the town")
    check_menu_goto(s, hs, en)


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


def px(im, x, y):
    return im.getpixel((x, y))[:3]


def flow_lists(s):
    """V22: the BGM list (right-click popup item 選擇BGM, only with CompleteFlag; test aid FARLAND_TEST_COMPLETE) is the original's Win95 dialog 0xa0:
    window 214 x 313 at (213, 69), navy caption, white list box, navy selection on the current BGM, 確定 / 取消 (measured on a live capture)"""
    ok = to_town(s)
    s.check("LIST-town", ok, "the save did not land in the town hub", "the FS2 town save loads into the town map")
    if not ok:
        return
    s.click(200, 150, "R", settle=6)
    pop = popup_ui(s)
    names = [tx(it) for it in pop["lists"][0]["items"]] if pop else []
    s.check("LIST-bgm-item", any("BGM" in n for n in names), "popup items %s (no BGM item with CompleteFlag)" % names, "CompleteFlag adds the BGM item to the right-click popup")
    s.key("b", settle=10)
    s.check("LIST-bgm-open", P(s.cur)["uis"] == UIK["BGM"], "uis %s after the popup letter B" % P(s.cur)["uis"], "the BGM item opens the BGM list")
    if P(s.cur)["uis"] != UIK["BGM"]:
        return
    im = s.image("bgm_list")
    cap = px(im, 230, 80)
    s.check("LIST-bgm-caption", cap == (0, 0, 128), "caption colour %s at (230, 80)" % (cap,), "navy Win95 caption bar at window y 72..89")
    s.check("LIST-bgm-window", px(im, 213, 69) in ((192, 192, 192), (223, 223, 223)) and px(im, 426, 381) == (0, 0, 0), "corner pixels %s %s" % (px(im, 213, 69), px(im, 426, 381)), "the window is 214 x 313 at (213, 69)")
    s.check("LIST-bgm-listbox", px(im, 330, 330) == (255, 255, 255) and px(im, 330, 94) == (255, 255, 255), "list background %s %s" % (px(im, 330, 330), px(im, 330, 94)), "the list box is white, 15 rows of 16 px from y 93")
    sel = s.cur["bgm"] if "bgm" in s.cur else None
    row1 = px(im, 380, 117)  # item 01 = the save's BGM, highlighted navy
    s.check("LIST-bgm-selection", row1 == (0, 0, 128), "pixel of row 01 %s" % (row1,), "the current BGM is selected (navy row) when the list opens")
    s.key("Down", settle=4)
    s.check("LIST-bgm-down", px(s.image("bgm_down"), 380, 133) == (0, 0, 128), "Down did not move the selection to row 02", "Down moves the selection")
    s.key("Escape", settle=6)
    s.check("LIST-bgm-esc", P(s.cur)["uis"] == -1, "uis %s after Esc" % P(s.cur)["uis"], "Esc closes the BGM list")


flow_lists.env = {"FARLAND_TEST_COMPLETE": "1"}

FLOWS = [
    ("town_lists", [(2, 0)], flow_lists),
    ("town_hub", [(2, 0), (2, 1)], flow_town),
    ("town_shops", [(2, 0), (2, 1)], flow_town_shops),
]
