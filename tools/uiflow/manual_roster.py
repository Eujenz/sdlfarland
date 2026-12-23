"""Manual checklist 1-20 / 1-21 (FS1 SAVE08) and 2-4 / 2-5 / 2-6: the roster's equipment, skill and item pages, the right-click / double-click
menus, selling.  Spec: docs/engine/system-ui.md 5.3 -- pack item menu 裝備 (only when ITEM.mask allows the unit) / 用N販賣 (N = price / 2) / 交給 / 取消,
equipped slot the same with 解開 as its first entry, consumables sell at the full price through the dialog 153 (賣了！ / 不賣)."""
import os
import re
import struct

from harness import Fail, big5, find_up, FRAME_MS, gamedata
from helpers import *
from flows import reset_idle
from manual_flows import cid, ptr, warps, texts, find_text, text_center, diff_box, CUR


def item_table(game):
    """{name: (price, category, mask)} from ITEM.DAT (56-byte records: name 0, price u16 at 0x14, category u16 at 0x2e, mask u16 at 0x36)"""
    raw = (gamedata(game) / "DATA" / "ITEM.DAT").read_bytes()
    out = {}
    for i in range(len(raw) // 56):
        r = raw[i * 56:(i + 1) * 56]
        name = r[:20].split(b"\0")[0].decode("big5", errors="replace")
        if name:
            out.setdefault(name, (struct.unpack_from("<H", r, 0x14)[0], struct.unpack_from("<H", r, 0x2E)[0], struct.unpack_from("<H", r, 0x36)[0]))
    return out


def flat(lines):
    """text without blanks and line breaks (the port joins the line breaks of the data, README)"""
    return re.sub(r"\s", "", "".join(lines))


def item_desc_text(game, name):
    """the ITEMCOM.DAT text of the item called name without blanks and line breaks (u32 offset table padded to 0x400, index = ITEM.DAT record), None if unknown"""
    raw = (gamedata(game) / "DATA" / "ITEM.DAT").read_bytes()
    com = (gamedata(game) / "DATA" / "ITEMCOM.DAT").read_bytes()
    for i in range(min(len(raw) // 56, 255)):
        if raw[i * 56:i * 56 + 20].split(b"\0")[0].decode("big5", errors="replace") == name:
            off = struct.unpack_from("<I", com, i * 4)[0]
            if not 0x400 <= off < len(com):
                return None
            t = com[off:com.index(b"\0", off)].replace(b"\r", b"")
            return flat([t.decode("big5", errors="replace")])
    return None


def begin(s):
    s.run(5)
    if s.cur["mode"] == "battle":
        start_idle(s)
    else:
        s.run(90)


def open_roster(s):
    s.textlog(True)
    s.key("F2")
    s.run(4)
    return P(s.cur)["uis"] == UIK["ROSTER"]


def tab(s, name):
    t = [x for x in texts(s) if x[5].strip() == name and x[1] < 60]
    if t:
        s.click(t[0][0] + t[0][2] // 2, t[0][1] + t[0][3] // 2, settle=4)
    return bool(t)


def pack_rows(s):
    """[(y, name)] of the 持有物 list of the equipment page (text x 404)"""
    return sorted([(t[1], t[5].strip()) for t in texts(s) if t[0] == (403 if s.game == 2 else 404) and 225 <= t[1] <= 320 and t[5].strip()])


def menu_entries(s, base):
    """[(y, label without its hot key, x)] of the Win95 popup that appeared on top of the page (its rows share one x, 18 px pitch)"""
    new = [t for t in texts(s) if t not in base and t[5].strip()]
    xs = [t[0] for t in new if re.search(r"販賣\(S\)$|賣呢？\(S\)$|販賣嗎\(S\)$", t[5].strip())]
    return sorted([(t[1], re.sub(r"\([A-Z]\)$", "", t[5].strip()), t[0]) for t in new if xs and t[0] == xs[0]])


def pick(s, e):
    s.click(e[2] + 4, e[0] + 6, settle=4)


def flow_roster_equip(s):
    """1-20: equipment page of SAVE08 and the FS2 roster pages (2-4 / 2-5 / 2-6 part)"""
    items = item_table(s.game)
    begin(s)
    if not open_roster(s):
        s.check("REQ-open", False, "F2 did not open the roster")
        return
    gold0 = s.cur["gold"]
    s.check("REQ-tab-equip", tab(s, "裝備"), "no 裝備 tab")
    labels = [x[5].strip() for x in texts(s)]
    carry = "所持物" if s.game == 2 else "持有物"  # dialog 119 of each exe
    s.check("REQ-slot-labels", all(w in labels for w in ("武器", "防具", carry)), "equipment page labels: %s" % labels[-30:],
            "the equipment page shows 武器 / 防具 / 裝備1 / 裝備2 / %s (dialog 119 of this game)" % carry)
    # dialog 119 (FS1 0x4393fa, FS2 0x44117b): the text box shows the template's hint until an item row is drawn selected; a click on a
    # worn slot writes its text and clears the slot's selection at once (no highlight stays); hovering does nothing
    def desc_now():
        return [x[5] for x in texts(s) if x[0] == 337 and x[1] >= 325 and x[5].strip()]

    def blue_in(r):
        im = s.image()
        return sum(1 for yy in range(r[1], r[1] + r[3]) for xx in range(r[0], r[0] + r[2]) if im.getpixel((xx, yy)) == (0, 0, 128))
    hint = "連續按兩下滑鼠鈕即會顯示" + ("選項" if s.game == 2 else "選單")
    d_open = desc_now()
    s.check("REQ-hint-open", [d.strip() for d in d_open] == [hint], "text box at the open: %s" % d_open, "the 裝備 page opens with the hint %s (static 1026 of dialog 119)" % hint)
    s.check("REQ-no-sel-open", blue_in((381, 73, 196, 23)) == 0, "the 武器 slot is highlighted at the open", "no slot is selected when the page opens")
    wl = [x for x in texts(s) if x[5].strip() == "武器"]
    wn = [x[5].strip() for x in texts(s) if wl and x[0] > 380 and abs(x[1] - wl[0][1]) <= 6 and x[5].strip()]
    s.move(470, 84 + 39, settle=3)  # hover the 防具 slot: nothing changes
    s.check("REQ-hover-nothing", desc_now() == d_open, "hovering the 防具 slot changed the text box to %s" % desc_now(), "hovering a slot changes nothing")
    s.click(470, 84, settle=3)  # click the 武器 slot
    desc = desc_now()
    want = item_desc_text(s.game, wn[0]) if wn else None
    s.check("REQ-desc-lines", bool(wn) and desc != d_open and (want is None or flat(desc) == want), "weapon %s: shown %s, the text is %s" % (wn[:1], desc, want),
            "a click on a slot shows the whole item text, the bonus line included (12 px on a 13 px pitch, as the original)")
    s.check("REQ-slot-no-sel", blue_in((381, 73, 196, 23)) == 0, "the clicked 武器 slot stays highlighted", "a clicked worn slot keeps no highlight (the original clears its selection at once)")
    s.move(470, 84 + 39, settle=3)
    s.check("REQ-text-stays", desc_now() == desc, "moving off the slot changed the text box", "the text box keeps the clicked item's text")
    s.key("Down", settle=3)  # port extra: the keyboard selection highlights its row
    s.check("REQ-key-highlight", blue_in((381, 73, 196, 23)) > 0, "Down left no highlighted row (the 武器 slot was the current row)",
            "the port's keyboard selection highlights the current row (no original counterpart)")
    rows = pack_rows(s)
    for i in range(1, 6):  # the first unit may carry nothing: look through the roster
        if rows:
            break
        s.click(150, 70 + 80 * i, settle=3)
        rows = pack_rows(s)
    s.check("REQ-pack-rows", len(rows) >= 1 or s.game == 2, "no pack items on the equipment page of any unit of this save")
    if not rows:  # (FS2 SAVE01: the party carries nothing yet; the menus are exercised on the FS1 save)
        s.key("Escape")
        return
    y0, name = rows[0]
    price, cat, mask = items.get(name, (None, None, None))
    # ---- menu by right click
    base = set(texts(s))
    s.click(450, y0 + 9, "R", settle=4)
    ent = menu_entries(s, base)
    s.check("REQ-menu-open", len(ent) >= 2, "right click on the pack item %r opened %s" % (name, ent), "a right click on a pack item opens its menu")
    labs = [e[1] for e in ent]
    s.check("REQ-menu-plain", name not in labs and "取消" not in labs, "menu entries %s" % labs, "the popup has no title and no 取消 entry, as the original's TrackPopupMenu")
    s.check("REQ-menu-sell", any(l.startswith("用") and l.endswith("販賣") for l in labs), "no 用N販賣 entry in %s" % labs, "the menu offers 用N販賣")
    sell = [l for l in labs if l.startswith("用") and l.endswith("販賣")]
    if sell and price is not None:
        n = int(sell[0][1:-2])
        s.check("REQ-sell-price", n == price // 2, "item %s: menu says %d, price %d (half = %d)" % (name, n, price, price // 2), "equipment sells for half its price (用N販賣)")
    s.check("REQ-menu-give", "交給" not in labs, "menu entries %s" % labs, "the menu lists 交給<name> per unit in reach (no second menu)")
    equippable = (cat is not None and cat < 3 and (mask == 0 or True))
    if cat is not None and cat >= 3:
        s.check("REQ-consumable-no-equip", any("無法裝備" in l for l in labs), "consumable %s: entries %s" % (name, labs), "a consumable cannot be equipped (此項無法裝備)")
    s.key("Escape")
    s.run(3)
    s.check("REQ-menu-esc", not menu_entries(s, base), "Esc did not close the menu")
    # ---- double click opens the same menu
    s._send("dclick L 450 %d" % (y0 + 9))
    s._ok()
    s.run(4)
    s.check("REQ-menu-dblclick", len(menu_entries(s, base)) >= 2, "a double click on a pack item opened no menu", "a double click on a pack item opens its menu")
    # sell it
    ent = menu_entries(s, base)
    sellrow = [e for e in ent if e[1].startswith("用")]
    if sellrow and price is not None:
        g1 = s.cur["gold"]
        sure, keep = ("確定要販賣嗎", "還是放棄好了") if s.game == 2 else ("真的要賣呢？", "還是不賣")
        pick(s, sellrow[0])
        conf = {e[1]: e for e in menu_entries(s, base)}
        s.check("REQ-sell-confirm", sure in conf and keep in conf and s.cur["gold"] == g1, "after 用N販賣: entries %s, gold %d -> %d" % (list(conf), g1, s.cur["gold"]),
                "用N販賣 asks again before it sells (menu 103, 販賣)")
        if keep in conf:
            pick(s, conf[keep])
            s.check("REQ-sell-declined", s.cur["gold"] == g1 and len(pack_rows(s)) == len(rows), "declining changed the gold or the pack", "declining keeps the item")
            s.click(450, y0 + 9, "R", settle=4)
            pick(s, sellrow[0])
        if sure in conf:
            pick(s, conf[sure])
        s.check("REQ-sold-gold", s.cur["gold"] == g1 + price // 2, "gold %d -> %d after selling %s (price %d)" % (g1, s.cur["gold"], name, price), "selling adds half the price to the gold")
        rows2 = pack_rows(s)
        s.check("REQ-sold-removed", len(rows2) == len(rows) - 1, "pack rows %d -> %d after the sale" % (len(rows), len(rows2)), "the sold item leaves the pack list")
    s.key("Escape")
    s.textlog(False)


def flow_roster_items(s):
    """1-21: the 道具 page (consumables) and its sell dialog: the full price per piece, 賣了！ / 不賣 buttons, the held count falls"""
    items = item_table(s.game)
    begin(s)
    if not open_roster(s):
        s.check("RIT-open", False, "F2 did not open the roster")
        return
    s.check("RIT-tab", tab(s, "道具"), "no 道具 tab")
    ix = 355 if s.game == 2 else 356  # FS2's 細明體 glyphs are drawn 1 px left (src/ui.c T)
    rows = sorted([(t[1], t[5].strip()) for t in texts(s) if t[0] == ix and 100 <= t[1] <= 300 and t[5].strip()])
    s.check("RIT-rows", len(rows) >= 3, "item rows %s" % rows, "the item page lists the consumables")
    gold_w = "所持金額" if s.game == 2 else "持有金"  # dialog 118 of each exe
    gold_t = find_text(s, gold_w)
    s.check("RIT-gold", gold_t is not None and bool(gold_t), "no %s on the item page" % gold_w, "the item page labels the gold %s (dialog 118 of this game)" % gold_w)
    sellb = find_text(s, "販賣")
    s.check("RIT-sell-button", bool(sellb), "no 販賣 button")
    # FS2 selects the first item when the page is created (LB_SETCURSEL 0, 0x44247f): its text instead of the hint; FS1 shows the hint
    d_first = [t[5].strip() for t in texts(s) if t[0] == 337 and t[1] >= 325 and t[5].strip()]
    hint_shown = d_first == ["連續按兩下滑鼠鈕即可販賣"]
    s.check("RIT-open-state", hint_shown == (s.game == 1), "item page text box at the creation: %s" % d_first,
            "the item page opens with the sell hint in FS1 and with the first item selected in FS2")
    if not rows or not sellb:
        return
    y0, name = rows[0]
    price = items.get(name, (None,))[0]
    s.click(400, y0 + 9, settle=3)
    desc0 = [t[5] for t in texts(s) if t[0] == 337 and t[1] >= 325]
    want = item_desc_text(s.game, name)
    s.check("RIT-desc-lines", want is None or flat(desc0) == want, "%s: shown %s, the text is %s" % (name, desc0, want),
            "the description box shows the whole item text (12 px on a 13 px pitch, as the original; the last line is often the bonus)")
    if len(rows) >= 2:
        # a list box: hovering another row keeps the selection, a drag with the button held moves it
        y1 = rows[1][0]
        s.move(400, y1 + 9, settle=3)
        desc_h = [t[5] for t in texts(s) if t[0] == 337 and t[1] >= 325]
        s.check("RIT-hover-keeps", desc_h == desc0, "hovering row 2 changed the description %s -> %s" % (desc0, desc_h),
                "hovering another item row does not move the selection (Windows list box)")
        s.down(400, y0 + 9)
        s.move(400, y1 + 9, settle=3)
        s.up(400, y1 + 9)
        desc_d = [t[5] for t in texts(s) if t[0] == 337 and t[1] >= 325]
        s.check("RIT-drag-moves", desc_d != desc0, "dragging to row 2 kept the description %s" % desc0,
                "dragging with the button held moves the selection (Windows list box)")
        s.click(400, y0 + 9, settle=3)
    s.click(*text_center(sellb[0]), settle=4)
    q = find_text(s, "請問要賣幾個呢")
    s.check("RIT-sell-dialog", bool(q), "販賣 opened no 請問要賣幾個呢？ dialog", "販賣 opens the sell dialog (請問要賣幾個呢？)")
    if not q:
        return
    labels = [x[5].strip() for x in texts(s)]
    ok_txt = "賣了" + ("" if s.game == 2 else "！")
    no_txt = "不賣" + ("！" if s.game == 2 else "")
    s.check("RIT-sell-buttons", ok_txt in labels and no_txt in labels, "sell dialog buttons: %s (the original resource has %s / %s)" % ([l for l in labels if l in ("賣了！", "賣了", "不賣", "不賣！", "販賣", "不買", "買了！")], ok_txt, no_txt),
            "the sell dialog buttons read 賣了 / 不賣 as in the original resource (dialog 153)")
    held_t = [t[5] for t in texts(s) if "持有" in t[5].replace(" ", "") and "個" in t[5]]
    m = [int("".join(ch for ch in h if ch.isdigit()) or 0) for h in held_t]
    gold0 = s.cur["gold"]
    amount = [t[5] for t in texts(s) if 288 <= t[0] <= 297 and t[1] in (266, 267)]   # V29: FS2 text moved 1 px up (best-fit against the capture of the original)
    s.check("RIT-sell-amount", price is None or (amount and amount[0].strip() == str(price)), "amount shown %s, price %s" % (amount, price), "the amount for one piece is the full price (docs/engine/system-ui.md 5.3)")
    ok_b = [t for t in texts(s) if t[5].strip() == ok_txt]
    s.click(*text_center(ok_b[0]), settle=4)
    s.check("RIT-sell-gold", price is None or s.cur["gold"] == gold0 + price, "gold %d -> %d, price %s" % (gold0, s.cur["gold"], price), "selling one piece adds its full price")
    s.run(4)
    rows2 = sorted([(t[1], t[5].strip()) for t in texts(s) if t[0] == ix and 100 <= t[1] <= 300 and t[5].strip()])
    s.check("RIT-still-listed", len(rows2) >= len(rows) - 1, "rows %d -> %d" % (len(rows), len(rows2)))
    # double click = the sell dialog too
    s._send("dclick L 400 %d" % (rows2[0][0] + 9 if rows2 else y0 + 9))
    s._ok()
    s.run(4)
    s.check("RIT-dblclick", bool(find_text(s, "請問要賣幾個呢")), "a double click on an item row opened no sell dialog", "a double click on an item row opens the sell dialog")
    if find_text(s, "請問要賣幾個呢"):
        no = [t for t in texts(s) if t[5].strip() == no_txt]
        if no:
            s.click(*text_center(no[0]), settle=3)
            s.check("RIT-cancel", not find_text(s, "請問要賣幾個呢"), "%s did not close the sell dialog" % no_txt, "不賣 closes the sell dialog")
    s.key("Escape")
    s.textlog(False)


def flow_roster_skills(s):
    """1-21: the 特技 page lists the unit's spells with their MP; every caster of the party has rows"""
    begin(s)
    if not open_roster(s):
        s.check("RSK-open", False, "F2 did not open the roster")
        return
    got = 0
    for i in range(6):
        s.click(150, 70 + 80 * i, settle=3)
        s.check("RSK-tab", tab(s, "特技"), "no 特技 tab")
        rows = [t for t in texts(s) if t[0] >= 334 and 100 <= t[1] <= 310 and t[5].strip() and not t[5].strip().isdigit()]
        mp = [t for t in rows if "MP" in t[5] or t[5].strip().isdigit()]
        if rows:
            got += 1
            s.check("RSK-rows-inside", all(t[0] + t[2] <= 580 for t in rows), "spell row text leaves the list box: %s" % [(t[0], t[2], t[5]) for t in rows if t[0] + t[2] > 580],
                    "spell rows stay inside the list box")
            if got == 1:
                # page 121 (FS1 0x43a14d, FS2 0x441f60): no selection at the page's creation, text box 1039 empty; a click selects and shows
                # the MAGICCOM text
                im = s.image()
                blue = sum(1 for yy in range(107, 125) for xx in range(334, 579) if im.getpixel((xx, yy)) == (0, 0, 128))
                d0 = [t[5] for t in texts(s) if t[0] == 337 and t[1] >= 325 and t[5].strip()]
                s.check("RSK-no-sel", blue == 0 and not d0, "skill page at its creation: %d highlighted pixels in row 0, text box %s" % (blue, d0),
                        "the skill list has no selection and the text box is empty until a skill is clicked")
                s.click(450, 107 + 9, settle=3)
                d1 = [t[5] for t in texts(s) if t[0] == 337 and t[1] >= 325 and t[5].strip()]
                s.check("RSK-click-desc", bool(d1), "clicking the first skill showed no description", "a click on a skill shows its MAGICCOM description")
                s.click(150, 70 + 80 * i, settle=3)  # back to the page as it was for the next unit
    s.check("RSK-some-caster", got >= 1, "no unit of the roster had a skill row")
    s.key("Escape")
    s.textlog(False)


def flow_roster_worn_goto(s):
    """the popup of a worn slot (解開 / 用N販賣 / 交給X, FS1 0x439a75, FS2 0x4417f6) and 移動 / a double click on a unit row (port extra: selects the unit)"""
    items = item_table(s.game)
    begin(s)
    if not open_roster(s) or not tab(s, "裝備"):
        s.check("RWG-open", False, "F2 / 裝備 did not open")
        return

    def worn():  # the text of the 武器 slot
        wl = [x for x in texts(s) if x[5].strip() == "武器"]
        return [x[5].strip() for x in texts(s) if wl and x[0] > 380 and abs(x[1] - wl[0][1]) <= 6 and x[5].strip()][0]

    def menu():
        base = set(texts(s))
        s.click(470, 84, "R", settle=4)
        return menu_entries(s, base), base
    name, pack = worn(), pack_rows(s)
    price = items[name][0]
    ent, base = menu()
    labs = [e[1] for e in ent]
    s.check("RWG-entries", "用%d販賣" % (price // 2) in labs and (len(pack) == 4 or "解開" in labs), "worn %s: entries %s" % (name, labs),
            "a worn item offers 解開, 用N販賣 and 交給X")
    s.check("RWG-sell-last", labs[-1].startswith("用"), "entries %s" % labs, "用N販賣 is the last entry (port order)")
    give = [e for e in ent if e[1].startswith("交給")]
    s.check("RWG-give-listed", bool(give) or s.slot != 0, "no 交給X in %s" % labs, "units in reach are listed in the worn item's menu")
    if give:
        pick(s, give[0])
        s.check("RWG-given", worn() == "沒有" and pack_rows(s) == pack, "after %s: slot %s, pack %s" % (give[0][1], worn(), pack_rows(s)), "交給X takes the item off the unit")
        to = give[0][1][2:]
        row = [t for t in texts(s) if t[5].strip() == to and t[0] < 320]
        s.click(150, row[0][1] + 20, settle=3)
        s.check("RWG-received", name in [r[1] for r in pack_rows(s)], "%s's pack: %s" % (to, pack_rows(s)), "the item arrives in the other unit's pack")
    # sell the worn weapon of the first unit that has one
    for i in range(5):
        s.click(150, 70 + 80 * i, settle=3)
        if worn() != "沒有" and items.get(worn(), (0,))[0] > 1:
            break
    name, g0 = worn(), s.cur["gold"]
    sure, keep = ("確定要販賣嗎", "還是放棄好了") if s.game == 2 else ("真的要賣呢？", "還是不賣")
    for how in ("Return", "Escape", "right", "dclick") + (("s",) if s.game == 1 else ()):
        # none of these may sell: Enter has no highlighted row, Esc / the right button close the question, a double click on 用N販賣 hits the new popup's
        # corner, and FS1's two answers share the letter S (Windows then only moves the highlight)
        ent, base = menu()
        e = [e for e in ent if e[1].startswith("用")][0]
        if how == "dclick":
            s._send("dclick L %d %d" % (e[2] + 4, e[0] + 6))
            s._ok()
            s.run(4)
        else:
            pick(s, e)
        asked = sure in [q[1] for q in menu_entries(s, base)]
        if how == "right":
            s.click(250, 400, "R", settle=4)
        elif how != "dclick":
            s.key(how, settle=4)
        kept = s.cur["gold"] == g0 and worn() == name
        s.key("Escape", settle=4) if menu_entries(s, base) else None
        s.check("RWG-confirm-%s" % how, asked and kept and not menu_entries(s, base) and P(s.cur)["uis"] == UIK["ROSTER"],
                "asked %s, gold %d -> %d, slot %s" % (asked, g0, s.cur["gold"], worn()), "Enter / Esc / a right click / a double click / S on the sale question keeps the item")
    for answer, sold in ((keep, 0), (sure, 1)):
        ent, base = menu()
        sell = [e for e in ent if e[1].startswith("用")]
        pick(s, sell[0])
        conf = {e[1]: e for e in menu_entries(s, base)}
        pick(s, conf[answer])
        s.check("RWG-sell-%s" % ("yes" if sold else "no"), s.cur["gold"] == g0 + sold * (items[name][0] // 2) and (worn() == "沒有") == bool(sold),
                "%s %s: gold %d -> %d, slot %s" % (name, answer, g0, s.cur["gold"], worn()), "a worn item is sold only after the confirmation")
    if s.cur["mode"] == "ui" and s.game == 1:  # the battle map lies behind
        s.key("Escape")
        for how in ("button", "dclick"):
            open_roster(s)
            s.click(150, 150, settle=3)
            if how == "button":
                mv = [t for t in texts(s) if t[5].startswith("移動")]
                s.click(mv[0][0] + 8, mv[0][1] + 6, settle=6)
            else:
                s._send("dclick L 150 150")
                s._ok()
                s.run(6)
            s.check("RWG-goto-%s" % how, bs(s.cur) == BS["RANGE"] and P(s.cur)["uis"] < 0, "bs=%s uis=%s" % (bs(s.cur), P(s.cur)["uis"]),
                    "移動 / a double click closes the roster, centres the unit and shows its range")
            cancel_right(s)
            s.run(4)
            s.check("RWG-goto-cancel", bs(s.cur) == BS["PLAYER"], "bs=%s after a right click" % bs(s.cur), "a right click leaves the range again")
    s.textlog(False)


FLOWS = [
    ("roster_worn_goto", [(1, 0), (1, 8), (2, 1)], flow_roster_worn_goto),
    ("roster_equip", [(1, 8), (2, 1)], flow_roster_equip),
    ("roster_items", [(1, 8), (2, 1)], flow_roster_items),
    ("roster_skills", [(1, 8), (1, 3), (2, 1)], flow_roster_skills),
]
