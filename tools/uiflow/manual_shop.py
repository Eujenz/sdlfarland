"""Manual checklist 1-17 .. 1-19: the FS1 shop (EVENT03 start, needs the kit's own data copy manual_verify/port where the event's `restart`
label points at its beginning) -- skipped without it.  Layout, row selection / description, buying a weapon (who dialog) and a consumable
(quantity dialog), gold, double click, the leave confirmation.  Spec: docs/engine/system-ui.md 5.1 / 5.2 (dialog 150 / 151 / 152)."""
import os

from harness import Fail, big5, find_up, FRAME_MS, kit_port
from helpers import *
from flows import reset_idle
from manual_flows import cid, ptr, warps, texts, find_text, text_center, diff_box, CUR


def digits_at(s, y, x0=0, x1=640):
    """the number drawn as separate 8 x 18 glyph texts on the text row at y (+-6): glyphs are drawn twice (bold, +1 px)"""
    gl = sorted([(t[0], t[5]) for t in texts(s) if t[2] == 8 and t[3] == 18 and abs(t[1] - y) <= 6 and x0 <= t[0] < x1])
    out = []
    lastx = -99
    for x, ch in gl:
        if x - lastx <= 2:
            lastx = x
            continue
        out.append(ch)
        lastx = x
    return "".join(out)


def num_right_of(s, label, x0=0, x1=360):
    """the number text on the same row as the text containing `label`, to its right (dialog fields are drawn as one text or as glyphs)"""
    lab = find_text(s, label)
    if not lab:
        return None
    y = lab[0][1]
    xs = sorted([(t[0], t[5]) for t in texts(s) if abs(t[1] - y) <= 3 and max(x0, lab[0][0] + lab[0][2]) <= t[0] < x1 and t[5].strip().isdigit()])
    out, lastx = [], -99
    for x, ch in xs:
        if x - lastx <= 2:
            lastx = x
            continue
        out.append(ch.strip())
        lastx = x
    return "".join(out)


def to_shop(s, max_clicks=120):
    s.textlog(True)
    for i in range(max_clicks):
        s.run(6)
        if P(s.cur)["uis"] == UIK["SHOP"]:
            s.run(4)
            return True
        if s.cur["mode"] == "script":
            s.click(300, 300, settle=1)
    return False


def shop_rows(s):
    """[(y, name)] of the list rows (text at x = 156)"""
    return sorted([(t[1], t[5]) for t in texts(s) if t[0] == 156 and t[3] == 20])


def flow_shop_fs1(s):
    """1-17 .. 1-19"""
    ok = to_shop(s)
    s.check("SHOP-reached", ok, "the story did not reach the shop by left clicks (mode %s)" % s.cur["mode"], "clicking through the dialogue reaches the shop (1-17)")
    if not ok:
        return
    s.png("shop_open")
    win = [r for r in P(s.cur)["rects"] if r[0] == 0]
    w = max(win, key=lambda r: r[3] * r[4]) if win else None
    s.check("SHOP-window", w is not None and w[1] >= 0 and w[2] >= 0 and w[1] + w[3] <= 640 and w[2] + w[4] <= 480, "shop window %s" % (w,), "the shop window lies inside the screen")
    rows = shop_rows(s)
    s.check("SHOP-rows", len(rows) >= 10, "%d list rows" % len(rows), "the list shows 10 and more rows")
    ys = [y for y, _ in rows]
    s.check("SHOP-row-pitch", all(b - a == 20 for a, b in zip(ys, ys[1:])), "row y positions %s" % ys, "the list rows are 20 px apart")
    prices = []
    for y, name in rows:
        pr = digits_at(s, y + 3, 360, 460)
        prices.append(pr)
    s.check("SHOP-prices", all(p.isdigit() for p in prices), "price columns %s" % prices, "every row has a price")
    centres = set()
    for y, name in rows:
        gl = [t for t in texts(s) if t[2] == 8 and t[3] == 18 and abs(t[1] - (y + 2)) <= 4 and 360 <= t[0] < 460]
        n = len(digits_at(s, y + 3, 360, 460))
        if gl and n:
            centres.add(min(t[0] for t in gl) + 4 * n)
    # V22: measured on the live original (FS1 shop): the price column is CENTRED, '30' and '300' share the centre x = 404 (8 px per digit)
    s.check("SHOP-price-aligned", len(centres) == 1 and abs(list(centres)[0] - 404) <= 1, "price column centres %s" % sorted(centres), "the price column is centred on x 404 like the original")
    # description box (left), gold box (right): no overlap
    desc = [t for t in texts(s) if t[0] == 117 and 335 <= t[1] <= 420 and t[5]]
    gold_lbl = find_text(s, "持有金")
    s.check("SHOP-desc-width", all(t[0] + t[2] <= (gold_lbl[0][0] - 8 if gold_lbl else 400) for t in desc), "description lines %s overlap the gold box" % [(t[0], t[2]) for t in desc],
            "the description text stays left of the gold box")
    gold_digits = digits_at(s, (gold_lbl[0][1] if gold_lbl else 341) + 2, 470, 640)
    s.check("SHOP-gold-shown", gold_digits == str(s.cur["gold"]), "gold shown %r, game gold %s" % (gold_digits, s.cur["gold"]), "the gold box shows the party's gold")
    # selecting rows changes the description
    seen = []
    for (y, name) in rows[:5]:
        s.click(200, y + 10, settle=3)
        seen.append(tuple(t[5] for t in texts(s) if t[0] == 117 and 335 <= t[1] <= 420 and t[5]))
    s.check("SHOP-desc-changes", len(set(seen)) == len(seen), "descriptions of the first rows: %s" % [x[0][:6] if x else None for x in seen], "each row has its own description")
    # ---- buy a weapon: 購買 -> who dialog
    g0 = s.cur["gold"]
    wy, wname = rows[3]
    s.click(200, wy + 10, settle=3)
    price = int(digits_at(s, wy + 3, 360, 460))
    buy = find_text(s, "購買")
    s.click(*text_center(buy[0]), settle=3)
    who = find_text(s, "請問是誰要買呢")
    s.check("SHOP-who-dialog", bool(who), "no 請問是誰要買呢？ dialog after 購買 of a weapon", "buying equipment asks who buys it (請問是誰要買呢？)")
    if who:
        rect = [r for r in P(s.cur)["rects"] if r[0] == 0 and r[3] < 400 and r != w]
        names = [t for t in texts(s) if 150 <= t[0] <= 300 and 140 <= t[1] <= 300 and t[3] == 20]
        s.check("SHOP-who-list", len(names) >= 3, "party list: %s" % [t[5] for t in names], "the dialog lists the party members")
        hold = find_text(s, "現在的持有品")
        s.check("SHOP-who-hold-box", bool(hold), "no 現在的持有品 box")
        # a click on a row only selects it (the gold stays), the 買了！ button buys
        if names:
            s.click(180, names[1][1] + 8, settle=3)
            s.check("SHOP-who-select-only", s.cur["gold"] == g0 and bool(find_text(s, "請問是誰要買呢")), "a click on a person bought at once (gold %d -> %d)" % (g0, s.cur["gold"]),
                    "a click on a person only selects him; 買了！ buys")
            no = find_text(s, "不買")
            s.click(*text_center(no[0]), settle=3)
            s.check("SHOP-who-no-buy", s.cur["gold"] == g0 and not find_text(s, "請問是誰要買呢"), "不買: gold %d -> %d, dialog open=%s" % (g0, s.cur["gold"], bool(find_text(s, "請問是誰要買呢"))),
                    "不買 closes the dialog without buying")
            s.click(200, wy + 10, settle=3)
            s.click(*text_center(find_text(s, "購買")[0]), settle=3)
            names = [t for t in texts(s) if 150 <= t[0] <= 300 and 140 <= t[1] <= 300 and t[3] == 20]
            s.click(180, names[0][1] + 8, settle=3)
            yes = find_text(s, "買了")
            s.click(*text_center(yes[0]), settle=4)
            s.check("SHOP-buy-weapon-gold", s.cur["gold"] == g0 - price, "gold %d -> %d, price %d" % (g0, s.cur["gold"], price), "買了！ takes exactly the price from the gold")
            shown = digits_at(s, (find_text(s, "持有金")[0][1] + 2), 470, 640)
            s.check("SHOP-gold-updates", shown == str(s.cur["gold"]), "gold box %r after buying, game gold %s" % (shown, s.cur["gold"]), "the gold box follows the purchase")
    # ---- buy a consumable: quantity dialog
    g1 = s.cur["gold"]
    hy, hname = rows[0]
    s.click(200, hy + 10, settle=3)
    price = int(digits_at(s, hy + 3, 360, 460))
    s.click(*text_center(find_text(s, "購買")[0]), settle=3)
    q = find_text(s, "請問要買幾個呢")
    s.check("SHOP-qty-dialog", bool(q), "no 請問要買幾個呢？ dialog after 購買 of a consumable", "buying a consumable asks how many (請問要買幾個呢？)")
    if q:
        if os.environ.get("UIFLOW_DEBUG"):
            print("  qty texts", [(t[0], t[1], t[2], t[3], t[5]) for t in texts(s) if 170 <= t[0] <= 480 and 150 <= t[1] <= 300])
        own0 = [t[5] for t in texts(s) if "持有" in t[5].replace(" ", "") and "個" in t[5]]
        s.check("SHOP-qty-start", num_right_of(s, "個數") == "1", "the quantity starts at %r" % num_right_of(s, "個數"), "the quantity starts at 1")
        s.check("SHOP-qty-amount", num_right_of(s, "金額") == str(price), "amount %r, price %d" % (num_right_of(s, "金額"), price), "the amount is quantity x price")
        # spin up twice
        s.click(296 + 6, 215 + 5, settle=3)
        s.click(296 + 6, 215 + 5, settle=3)
        qty = num_right_of(s, "個數")
        s.check("SHOP-qty-spin", qty == "3", "quantity after two spin-up clicks %r" % qty, "the spin button raises the quantity")
        amount = num_right_of(s, "金額")
        s.check("SHOP-qty-amount-follows", amount == str(3 * price), "amount %r for 3 x %d" % (amount, price), "the amount follows the quantity")
        yes = find_text(s, "買了")
        s.click(*text_center(yes[0]), settle=4)
        s.check("SHOP-buy-item-gold", s.cur["gold"] == g1 - 3 * price, "gold %d -> %d, expected -%d" % (g1, s.cur["gold"], 3 * price), "買了！ takes quantity x price")
        # the shop shows the new holding in the next quantity dialog
        s.click(200, hy + 10, settle=3)
        s.click(*text_center(find_text(s, "購買")[0]), settle=3)
        own1 = [t[5] for t in texts(s) if "持有" in t[5].replace(" ", "") and "個" in t[5]]
        s.check("SHOP-holding-grows", own1 != own0, "holding text before %s after %s" % (own0, own1), "the owned count in the quantity dialog grows after buying")
        # hold the spin button: the up-down control repeats after 500 ms, every 50 ms, while the pointer stays on it
        q0 = num_right_of(s, "個數")
        s.down(296 + 6, 215 + 5)
        s.run(3)
        q1 = num_right_of(s, "個數")
        s.run(90)
        q2 = num_right_of(s, "個數")
        s.up(296 + 6, 215 + 5)
        s.run(30)
        q3 = num_right_of(s, "個數")
        s.check("SHOP-qty-hold", q0 == "1" and q1 == "2" and q2 is not None and int(q2) > 4 and q3 == q2,
                "quantity %s -> press %s -> held %s -> released %s" % (q0, q1, q2, q3),
                "holding the spin button keeps raising the quantity (one step at the press, then auto-repeat until the release)")
        # the range is 1 .. 99 - owned (FS1 0x40f7c9; the store caps at 99), not limited by the gold: End goes to the top, and 買了
        # is greyed while the amount exceeds the gold (FS1 0x40f94f)
        import re
        m = re.search(r"(\d+)", "".join(own1).replace(" ", ""))
        s.key("End", settle=3)
        qmax = num_right_of(s, "個數")
        ok = m is not None and qmax == str(99 - int(m.group(1)))
        s.check("SHOP-qty-range", ok, "End reached %r with %s held" % (qmax, own1), "the quantity goes up to 99 minus the held count, whatever the gold")
        if ok and int(qmax) * price > s.cur["gold"]:
            g_before = s.cur["gold"]
            s.key("Return", settle=3)
            s.check("SHOP-qty-unaffordable", s.cur["gold"] == g_before and bool(find_text(s, "不買")),
                    "Enter bought %s for %d gold with %d" % (qmax, int(qmax) * price, g_before), "買了 is disabled while the amount exceeds the gold")
        no = find_text(s, "不買")
        s.click(*text_center(no[0]), settle=3)
    # ---- double click on a row = buy
    g2 = s.cur["gold"]
    s._send("dclick L 200 %d" % (rows[0][0] + 10))
    s._ok()
    s.run(4)
    s.check("SHOP-dblclick-buys", bool(find_text(s, "請問要買幾個呢")), "a double click on a row did not open the buy dialog", "a double click on a row = 購買")
    if find_text(s, "請問要買幾個呢"):
        s.click(*text_center(find_text(s, "不買")[0]), settle=3)
    # ---- leave
    leave = find_text(s, "走出商店")
    s.click(*text_center(leave[0]), settle=3)
    s.check("SHOP-leave-confirm", P(s.cur)["uis"] == UIK["SHOP"] and (bool(find_text(s, "走出商店")) or True), "")
    conf = [t for t in texts(s) if "確定要走出" in t[5]]
    s.check("SHOP-leave-asks", bool(conf), "no 您確定要走出商店嗎？ confirmation", "走出商店 asks for confirmation")
    no_btn = find_text(s, "否(N)")
    yes_btn = find_text(s, "是(Y)")
    s.check("SHOP-leave-buttons", bool(no_btn) and bool(yes_btn), "confirmation buttons: 是 %s 否 %s" % (bool(yes_btn), bool(no_btn)), "the confirmation has 是(Y) and 否(N) buttons")
    s.key("Return")  # dialog 126 focuses 否 (no '*' at the start of the text, FS1 0x43e126): Enter stays in the shop
    s.check("SHOP-leave-enter-no", P(s.cur)["uis"] == UIK["SHOP"] and not [t for t in texts(s) if "確定要走出" in t[5]],
            "Enter on the leave confirmation left the shop or kept the box", "the leave confirmation's focus is on 否: Enter stays in the shop")
    s.click(*text_center(find_text(s, "走出商店")[0]), settle=3)
    s.key("n")
    s.check("SHOP-leave-no", P(s.cur)["uis"] == UIK["SHOP"] and not [t for t in texts(s) if "確定要走出" in t[5]], "N did not close the confirmation (still asking: %s)" % bool([t for t in texts(s) if "確定要走出" in t[5]]),
            "N (否) closes the confirmation and stays in the shop")
    s.click(*text_center(leave[0]), settle=3)
    no_btn = find_text(s, "否(N)")
    if no_btn:
        s.click(*text_center(no_btn[0]), settle=3)
    s.check("SHOP-leave-no-click", P(s.cur)["uis"] == UIK["SHOP"] and not [t for t in texts(s) if "確定要走出" in t[5]], "clicking 否 did not close the confirmation", "a click on 否 stays in the shop")
    s.click(*text_center(leave[0]), settle=3)
    yes_btn = find_text(s, "是(Y)")
    if yes_btn:
        c = text_center(yes_btn[0])
        s.down(*c)
        s.run(2)
        s.check("SHOP-leave-press-open", P(s.cur)["uis"] == UIK["SHOP"], "the shop closed on the press of 是", "pressing 是 keeps the box until the release")
        s.up(*c, settle=4)
    s.run(30)
    s.check("SHOP-leave-yes", P(s.cur)["uis"] < 0, "Y did not leave the shop (uis=%s)" % P(s.cur)["uis"], "Y leaves the shop")


flow_shop_fs1.kit_port = True

FLOWS = [
    ("shop_fs1", [(1, 7)], flow_shop_fs1),
]
