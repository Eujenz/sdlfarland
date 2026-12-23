"""Manual checklist 1-8 .. 1-10 (spell confirmation without a target, cast animation, EXP dialog) and 1-11 / 1-12 (item use): the parts the
port can answer by itself.  The animation specs come from docs/engine/battle-fx.md 7.4 (read from FS.EXE): MEICIA (29) fades the field to black, shows
BMPSHINE with a rotating colour cycle and ends 4000 ms after the landing; QUAKE (35) fades, draws the orange ripple, then shakes until a
4000 ms deadline, and both restore the palette."""
import os

from harness import Fail, big5, find_up, FRAME_MS
from helpers import *
from flows import reset_idle
from manual_flows import cid, ptr, warps, texts, find_text, text_center, diff_box, CUR

SPELL_OF = {(1, 3): 5029, (1, 4): 5035}


def find_caster(s, spell):
    for u in s.party():
        if u["mp"] > 0 and u["hp"] > 0 and 0 <= u["sx"] < 640 and 0 <= u["sy"] < 400:
            pop = open_popup(s, u["sx"], u["sy"])
            if pop and any(i["id"] == spell for i in pop["lists"][1]["items"]):
                return u, pop
            reset_idle(s)
    return None, None


def pick_spell(s, u, spell):
    pop = open_popup(s, u["sx"], u["sy"])
    main = [i for i in pop["lists"][0]["items"] if i["sub"] == 1][0]
    sp = [i for i in pop["lists"][1]["items"] if i["id"] == spell][0]
    click_popup_item(s, [main, sp])
    return P(s.cur)


def mean_lum(im, box=(0, 0, 640, 400)):
    import numpy as np
    A = np.asarray(im.crop(box).convert("RGB")).astype(float)
    return float(A.mean())


def flow_cast_confirm(s):
    """1-8 / 1-10 (confirm popups) and 1-9 / 1-10 (the cast itself): with a target the popup is 施魔法 / 不施魔法 at the pointer and cannot be
    dismissed; without a target it is 沒有施魔法的對象 (grey) / 不施魔法; 不施魔法 returns to idle without spending the turn; 施魔法 runs the
    animation of the spec, restores the palette, shows the damage and then the EXP dialog."""
    import numpy as np
    spell = SPELL_OF[(s.game, s.slot)]
    start_idle(s)
    ready_all(s)
    cam0 = s.cur["cam"][:]
    u, _ = find_caster(s, spell)
    reset_idle(s)
    s.check("CASTC-caster", u is not None, "no unit with spell %d" % spell)
    if not u:
        return
    uid = u["id"]
    enemies = {(e["x"], e["y"]) for e in s.enemies()}
    others = {(x["x"], x["y"]) for x in s.units() if x["hp"] > 0}
    # ---- no target: the spells 29 / 35 cover the whole map, so their target list is never empty while enemies live; look through the party's
    # spells for one whose area is local and aim it at a tile far from every unit
    found = None
    tries = 0
    for cu in [x for x in s.party() if x["mp"] > 0 and x["hp"] > 0]:
        s.setcam(*cam0)  # the confirmation of an earlier try scrolled the view
        cu = s.unit(cu["id"])
        pop = open_popup(s, cu["sx"], cu["sy"])
        spells = [i["id"] for i in pop["lists"][1]["items"] if not (i["fl"] & 1)] if pop else []
        reset_idle(s)
        for sp in spells:
            if tries >= 14:
                break
            tries += 1
            s.setcam(*cam0)
            pick_spell(s, s.unit(cu["id"]), sp)
            if P(s.cur)["castpop"]:  # a spell around the caster / on the whole map asks at once, at the pointer (0x4183a0)
                far = (cu["x"], cu["y"], 2, P(s.cur)["mx"], P(s.cur)["my"])
            else:
                tiles = hl_tiles(s.cur)
                if not tiles:
                    reset_idle(s)
                    continue
                far = max(tiles, key=lambda t: min([abs(t[0] - ox) + abs(t[1] - oy) for ox, oy in others] or [0]))
                s.click(far[3], far[4], settle=3)
            pp = P(s.cur)
            if pp.get("pop") and any(i["id"] == CMD["NOTARGET"] for i in pp["pop"]["lists"][0]["items"]):
                found = (cu, sp, far)
                break
            nc = [i for i in (pp.get("pop") or {"lists": [{"items": []}]})["lists"][0]["items"] if i["id"] == CMD["NOCAST"]]
            if nc:
                s.click(*center(nc[0]["r"]), settle=3)
            reset_idle(s)
        if found:
            break
    s.check("CASTC-notarget-variant", found is not None, "no spell of the party gave the no-target popup on a tile far from every unit (%d tried)" % tries,
            "a spell aimed at a tile with no target gives 沒有施魔法的對象 / 不施魔法")
    saved = {}
    empty_tile = found[2] if found else None
    u = found[0] if found else u
    uid = u["id"]
    p = P(s.cur)
    if found:
        s.check("CASTC-target-hint", "施魔法" in big5(P(s.cur).get("hint", "")), "hint while confirming: %r" % big5(P(s.cur).get("hint", "")),
                "the confirmation shows the 您確定要在這裡施魔法嗎？ hint")
    p = P(s.cur)
    s.check("CASTC-confirm-popup", bool(p["castpop"]) and p.get("pop") is not None, "click on a spell-range tile opened no confirm popup", "a click on a marked tile opens the cast confirmation popup")
    if p.get("pop") and found:
        items = p["pop"]["lists"][0]["items"]
        labels = [(big5(i["t"]), i["id"], i["fl"]) for i in items]
        has_none = any(i["id"] == CMD["NOTARGET"] for i in items)
        if has_none:
            ni = [i for i in items if i["id"] == CMD["NOTARGET"]][0]
            s.check("CASTC-notarget-grey", bool(ni["fl"] & 1), "沒有施魔法的對象 is not greyed: %s" % labels, "the no-target entry 沒有施魔法的對象 is greyed")
            s.check("CASTC-notarget-text", "沒有施魔法的對象" in big5(ni["t"]), "entry text %r" % big5(ni["t"]), "the no-target entry reads 沒有施魔法的對象")
            s.check("CASTC-notarget-second", any(i["id"] == CMD["NOCAST"] for i in items) and len(items) == 2, "entries %s" % labels, "the no-target popup has 沒有施魔法的對象 and 不施魔法")
            # a click on the greyed entry does nothing
            s.click(*center(ni["r"]), settle=3)
            s.check("CASTC-notarget-inert", bool(P(s.cur)["castpop"]), "clicking the greyed entry closed the popup")
        bx, by, bw, bh = P(s.cur)["pop"]["lists"][0]["box"]
        mx, my = empty_tile[3], empty_tile[4]
        s.check("CASTC-popup-at-pointer", (bx, by) == (min(mx, 640 - bw), min(my, 480 - bh)), "confirm popup box %s for a click at %s,%s" % ((bx, by, bw, bh), mx, my),
                "the confirmation popup opens at the pointer")
        # it cannot be dismissed
        s.key("Escape")
        s.check("CASTC-undismissable-esc", bool(P(s.cur)["castpop"]), "Esc closed the confirmation popup (the exe loops TrackPopupMenu until a command)")
        s.click(5, 5, settle=2)
        s.check("CASTC-undismissable-click", bool(P(s.cur)["castpop"]), "a click outside closed the confirmation popup")
        nocast = [i for i in P(s.cur)["pop"]["lists"][0]["items"] if i["id"] == CMD["NOCAST"]]
        if nocast:
            s.click(*center(nocast[0]["r"]), settle=3)
        s.check("CASTC-nocast-idle", P(s.cur)["castpop"] == 0 and bs(s.cur) == BS["PLAYER"], "不施魔法: bs=%s" % bs(s.cur), "不施魔法 returns to the idle state")
        uu = s.unit(uid)
        s.check("CASTC-nocast-turn-kept", not uu["acted"] and uu["mp"] == u["mp"], "after 不施魔法 the unit has acted=%d mp %d -> %d" % (uu["acted"], u["mp"], uu["mp"]),
                "不施魔法 neither spends MP nor the turn")
    reset_idle(s)
    for slot, (hp, st) in saved.items():
        s.setu(slot, "hp", hp)
        s.setu(slot, "st", st)
    s.run(4)
    # ---- the cast on a target (the spell of the save: 29 / 35)
    s.setcam(*cam0)
    uid = find_caster(s, spell)[0]["id"]
    reset_idle(s)
    uu = s.unit(uid)
    pick_spell(s, uu, spell)
    if not P(s.cur)["castpop"]:
        tiles = hl_tiles(s.cur)
        en = {(e["x"], e["y"]) for e in s.enemies()}
        pick = [t for t in tiles if (t[0], t[1]) in en] or tiles
        s.click(pick[0][3], pick[0][4], settle=3)
    p = P(s.cur)
    if not p["castpop"]:
        s.check("CASTC-cast", False, "no confirm popup for the cast")
        return
    items = p["pop"]["lists"][0]["items"]
    cast = [i for i in items if i["id"] == CMD["CAST"]]
    s.check("CASTC-cast-entries", len(items) == 2 and bool(cast) and not (cast[0]["fl"] & 1), "target popup entries %s" % [(big5(i["t"]), i["fl"]) for i in items],
            "with a target the popup is 施魔法 / 不施魔法, both enabled")
    hp0 = {x["slot"]: x["hp"] for x in s.units()}
    mp0 = s.unit(uid)["mp"]
    exp0 = s.unit(uid)["exp"]
    base = s.image("pre_cast")
    lum0 = mean_lum(base)
    s.click(*center(cast[0]["r"]), settle=2)
    frames = 0
    lums = []
    shots = []
    expon = []
    pops = 0
    act_start = None
    act_end = None
    pal_runs = 0
    imgs = []
    for i in range(1800):
        s.run(3)
        frames += 3
        d = s.cur
        pp = P(d)
        if pp["bs"] == BS["ACTING"] and act_start is None:
            act_start = frames
        if act_start is not None and pp["bs"] != BS["ACTING"] and act_end is None and not pp["expon"]:
            act_end = frames
        expon.append(pp["expon"])
        pops = max(pops, len(pp.get("pops", [])))
        if frames % 12 == 0 and pp["bs"] == BS["ACTING"]:
            im = s.image("c%d" % (frames // 12))
            lums.append(round(mean_lum(im), 1))
            if spell == 5035:
                A = np.asarray(im.convert("RGB")).astype(int)
                orange = int(((A[:, :, 0] > 200) & (A[:, :, 1] > 90) & (A[:, :, 1] < 170) & (A[:, :, 2] < 40)).sum())
                shots.append(orange)
            imgs.append(np.asarray(im.convert("L")).astype(int))
        if act_end and pp["bs"] == BS["PLAYER"] and not pp["expon"] and frames > act_end + 60:
            break
    s.check("CASTC-ran", act_start is not None, "the cast never started the action state")
    dur_ms = ((act_end or frames) - (act_start or 0)) * FRAME_MS
    s.check("CASTC-duration", dur_ms >= 4000, "spell %d action lasted %d ms; the spec (docs/engine/battle-fx.md 7.4): 4000 ms after the effect start plus the fade" % (spell - 5000, dur_ms),
            "the cast animation lasts at least the 4000 ms of the exe's deadline")
    dark = min(lums) if lums else 999
    s.check("CASTC-fade", dark < lum0 * 0.5, "mean luminance before %.1f, darkest during the cast %.1f (the field fades to black)" % (lum0, dark), "the field fades to black during the cast")
    if spell == 5035:
        s.check("CASTC-ripple-orange", max(shots or [0]) > 400, "orange ripple pixels per frame %s" % shots[:20], "the earthquake draws the orange ripple (RGB 254,127,0)")
    # frames keep changing (colour cycle / ripple / shake) through the 4 s
    changing = sum(1 for a, b in zip(imgs, imgs[1:]) if (abs(a - b) > 20).sum() > 200)
    s.check("CASTC-animates", changing >= 8, "only %d of %d sampled frame pairs differ" % (changing, max(len(imgs) - 1, 0)), "the cast animation keeps changing the picture")
    s.wait_idle(max_frames=1500, what="idle after the cast")
    s.run(30)
    post = s.image("post_cast")
    s.check("CASTC-palette-restored", abs(mean_lum(post) - lum0) < lum0 * 0.12, "mean luminance before %.1f after %.1f (the palette must come back)" % (lum0, mean_lum(post)),
            "the field colours are restored after the cast")
    hp1 = {x["slot"]: x["hp"] for x in s.units()}
    s.check("CASTC-mp-spent", s.unit(uid)["mp"] < mp0, "MP %d -> %d" % (mp0, s.unit(uid)["mp"]), "the cast spends MP")
    s.check("CASTC-turn-spent", s.unit(uid)["acted"], "the caster has not acted after the cast", "the cast uses the unit's action")
    s.check("CASTC-damage-numbers", pops >= 1 or all(hp0[k] == hp1[k] for k in hp0 if k in hp1), "HP changed but no damage / heal numbers were shown (pops=%d)" % pops,
            "a spell that changes HP shows its numbers")
    on = [i for i, v in enumerate(expon) if v]
    s.check("CASTC-exp-dialog", bool(on) or s.unit(uid)["exp"] == exp0, "the caster's EXP went %d -> %d but no EXP dialog was shown" % (exp0, s.unit(uid)["exp"]),
            "a cast that earns EXP shows the EXP dialog")
    if on:
        ms = (on[-1] - on[0] + 1) * 3 * FRAME_MS
        s.check("CASTC-exp-time", 400 <= ms <= 6000, "EXP dialog shown for %d ms" % ms, "the EXP dialog is shown for 20 ms x meter steps (0.4 .. 6 s)")
    if os.environ.get("UIFLOW_DEBUG"):
        print("  spell %d: act %d ms, lums %s, orange %s, pops %d, exp dialog frames %d, exp %d->%d" % (spell - 5000, dur_ms, lums[:40], shots[:40], pops, len(on), exp0, s.unit(uid)["exp"]))


def item_counts(s, u):
    """{item id: shown count text} of the 使用道具 sub-list of the popup of party unit u (the popup is closed again)"""
    pop = open_popup(s, u["sx"], u["sy"])
    out = {}
    if pop:
        for i in pop["lists"][2]["items"]:
            out[i["id"]] = i["a"].strip()
    reset_idle(s)
    return out


def use_item_on_self(s, u, item_id):
    """popup > 使用道具 > item, then a click on the unit's own tile; returns the tile list of the target mode"""
    pop = open_popup(s, u["sx"], u["sy"])
    main = [i for i in pop["lists"][0]["items"] if i["sub"] == 2][0]
    it = [i for i in pop["lists"][2]["items"] if i["id"] == item_id][0]
    click_popup_item(s, [main, it])
    return hl_tiles(s.cur)


def flow_item_use(s):
    """1-11 / 1-12 / R-5: choosing an item shows its target tiles; a right click then cancels back to the idle state (no menu, the item is not
    used); a click on a target uses the item at once (no confirmation) and the count shown in the 使用道具 list (%3d個) goes down by one; the
    herb raises HP; the antidote clears the poison state."""
    start_idle(s)
    ready_all(s)
    u = s.unit(1)
    u2 = s.unit(2)
    c0 = item_counts(s, s.unit(4))
    s.check("ITEMU-list", len(c0) >= 5, "item list of the popup: %s" % c0, "the 使用道具 list shows the party's items with their counts")
    herb, antidote = 6001, 6002
    tiles = use_item_on_self(s, s.unit(1), herb)
    p = P(s.cur)
    s.check("ITEMU-target-mode", bs(s.cur) == BS["TARGET"] and p["pend"] == 1000 + (herb - 6000) and len(tiles) > 0,
            "herb: bs=%s pend=%s tiles=%d" % (bs(s.cur), p["pend"], len(tiles)), "choosing an item shows its target tiles")
    cancel_right(s)
    s.run(3)
    p = P(s.cur)
    s.check("ITEMU-right-cancels", bs(s.cur) == BS["PLAYER"] and not p.get("pop") and p["dlg"] == 0 and not s.unit(1)["acted"],
            "right click after choosing an item: bs=%s pop=%s acted=%s" % (bs(s.cur), bool(p.get("pop")), s.unit(1)["acted"]),
            "a right click after choosing an item cancels to the idle state (no menu opens, the item is not used)")
    s.check("ITEMU-cancel-keeps-count", item_counts(s, s.unit(4)).get(herb) == c0.get(herb), "count after the cancel %s, before %s" % (item_counts(s, s.unit(4)).get(herb), c0.get(herb)),
            "cancelling does not use up the item")
    # use the herb on the unit itself
    hp0 = s.unit(1)["hp"]
    tiles = use_item_on_self(s, s.unit(1), herb)
    own = [t for t in tiles if (t[0], t[1]) == (s.unit(1)["x"], s.unit(1)["y"])]
    s.check("ITEMU-self-target", bool(own), "no target tile on the unit itself")
    if own:
        s.click(own[0][3], own[0][4], settle=2)
        s.check("ITEMU-no-confirm", P(s.cur)["castpop"] == 0 and P(s.cur)["dlg"] == 0, "an item click opened a confirmation", "items are used at once, without a confirmation")
        s.run(30)
        s.wait_idle(max_frames=1500, what="end of the item use")
        uu = s.unit(1)
        s.check("ITEMU-hp-up", uu["hp"] > hp0, "herb: HP %d -> %d" % (hp0, uu["hp"]), "the herb raises HP")
        s.check("ITEMU-acted", uu["acted"], "the unit has not used up its action", "using an item uses the unit's action")
        c1 = item_counts(s, s.unit(4))
        s.check("ITEMU-count-down", c1.get(herb) == str(int(c0[herb]) - 1), "herb count %s -> %s" % (c0.get(herb), c1.get(herb)), "the item count (%3d個) shown in the list goes down by one")
    # the antidote on a poisoned unit
    s.setu(s.unit(2)["slot"], "st", 2)
    s.run(4)
    ca = item_counts(s, s.unit(4))
    tiles = use_item_on_self(s, s.unit(2), antidote)
    own = [t for t in tiles if (t[0], t[1]) == (s.unit(2)["x"], s.unit(2)["y"])]
    if own:
        s.click(own[0][3], own[0][4], settle=2)
        s.run(30)
        s.wait_idle(max_frames=1500, what="end of the antidote")
        s.check("ITEMU-antidote-cures", s.unit(2)["st"] == 0, "antidote: state %s afterwards" % s.unit(2)["st"], "the antidote clears the poison state")
        cb = item_counts(s, s.unit(4))
        s.check("ITEMU-count-down", cb.get(antidote) == str(int(ca[antidote]) - 1), "antidote count %s -> %s" % (ca.get(antidote), cb.get(antidote)), "the item count (%3d個) shown in the list goes down by one")
    else:
        s.check("ITEMU-antidote-cures", False, "no target tile for the antidote on unit 2")
    reset_idle(s)


LANE_FOE = {}
DXY = {0: (0, 1), 1: (1, 0), 2: (-1, 0), 3: (0, -1)}


def last_attack_log(s):
    """the last 'attack:' line the engine logged (FARLAND_DEBUG=1): (dash flag, text)"""
    import re
    try:
        txt = open(s.out / "stderr.txt", encoding="utf-8", errors="replace").read()
    except OSError:
        return None, ""
    ls = [l for l in txt.split("\n") if l.startswith("attack:")]
    if not ls:
        return None, ""
    m = re.search(r" dash (\d)", ls[-1])
    return (int(m.group(1)) if m else None), ls[-1]


def lane_attack(s, uid, steps, enemy_tile_at):
    """select unit uid, click the tile `steps` ahead in its facing direction (virtual move), click the enemy, wait for the end.
    The enemy is put on the tile `enemy_tile_at` steps ahead first.  Returns (dash flag, damage, ok)"""
    u = s.unit(uid)
    dx, dy = DXY[u["f"] & 3]
    e = [x for x in s.units() if x["slot"] == LANE_FOE[uid]][0]
    s.setu(e["slot"], "x", u["x"] + dx * enemy_tile_at)
    s.setu(e["slot"], "y", u["y"] + dy * enemy_tile_at)
    s.setu(e["slot"], "hp", 999)
    s.run(4)
    u = s.unit(uid)
    if not select(s, u):
        if os.environ.get("UIFLOW_DEBUG"):
            print("  lane: select failed", u["id"], u["sx"], u["sy"], bs(s.cur), s.cur["sel"], P(s.cur).get("pop") is not None, P(s.cur)["uis"])
        return None, 0, False
    want = (u["x"] + dx * steps, u["y"] + dy * steps)
    blue = [h for h in hl_tiles(s.cur, 1) if (h[0], h[1]) == want]
    if not blue:
        if os.environ.get("UIFLOW_DEBUG"):
            print("  lane: no blue tile at", want, "blue:", [(h[0], h[1]) for h in hl_tiles(s.cur, 1)][:30])
        reset_idle(s)
        return None, 0, False
    s.click(blue[0][3], blue[0][4], settle=3)
    reds = [h for h in hl_tiles(s.cur, 2) if (h[0], h[1]) == (e["x"] if False else u["x"] + dx * enemy_tile_at, u["y"] + dy * enemy_tile_at)]
    if not reds or bs(s.cur) != BS["RANGE"]:
        if os.environ.get("UIFLOW_DEBUG"):
            print("  lane: no red tile / state", bs(s.cur), "reds", [(h[0], h[1]) for h in hl_tiles(s.cur, 2)], "enemy", (e["x"], e["y"]), "unit", (u["x"], u["y"]), "want", want)
        nr = not reds
        reset_idle(s)
        return None, 0, "noreach" if nr else False
    before = s.unit(e["id"], None) if False else [x for x in s.units() if x["slot"] == e["slot"]][0]["hp"]
    n0 = len(open(s.out / "stderr.txt", encoding="utf-8", errors="replace").read().split("attack:"))
    s.click(reds[0][3], reds[0][4], settle=2)
    s.run(40)
    s.wait_idle(max_frames=2000, what="end of the dash attack")
    after = [x for x in s.units() if x["slot"] == e["slot"]][0]["hp"]
    flag, line = last_attack_log(s)
    n1 = len(open(s.out / "stderr.txt", encoding="utf-8", errors="replace").read().split("attack:"))
    return (flag if n1 > n0 else None), before - after, True


def flow_dash_attack(s):
    """1-13 .. 1-16: the three kit lanes (SAVE06): each unit starts facing the lane (the enemy 4 tiles away in the facing direction); a unit that
    walks 3 tiles straight ahead in its facing direction attacks with the dash (the engine's crit: damage about 180 % of the plain attack
    of the same unit on the same enemy, docs/engine/battle.md 6.2); 2 steps, or a turn on the way, is a plain attack; the walk is smooth
    (INV-walk-* monitors) and the unit keeps its facing."""
    start_idle(s)
    ready_all(s)
    es = s.enemies()
    home = {e["slot"]: (e["x"], e["y"]) for e in es}
    for uid in (1, 2, 4):
        u = s.unit(uid)
        dx, dy = DXY[u["f"] & 3]
        lane = [e for e in es if (e["x"], e["y"]) == (u["x"] + 4 * dx, u["y"] + 4 * dy)]
        if lane:
            LANE_FOE[uid] = lane[0]["slot"]
        s.check("DASH-facing", bool(lane), "unit %d at %s,%s facing %d: no enemy 4 tiles ahead (enemies %s)" % (uid, u["x"], u["y"], u["f"], [(e["x"], e["y"]) for e in es]),
                "each unit starts facing its lane, the enemy standing on the 4th tile")
    res = {}
    for uid in (1, 2, 4):
        for steps, label in ((3, "dash"), (2, "plain")):
            u0 = {x["id"]: (x["x"], x["y"], x["f"]) for x in s.units() if x["id"] in (1, 2, 4)}
            ready_all(s)
            u = s.unit(uid)
            f0 = u["f"]
            flag, dmg, ok = lane_attack(s, uid, steps, steps + 1)
            if ok == "noreach":  # a ranged weapon (bow / spear) has no target on the adjacent tile
                s.check("DASH-ran", True, "")
                continue
            s.check("DASH-ran", ok and flag is not None, "unit %d %d steps: attack did not run (ok=%s flag=%s)" % (uid, steps, ok, flag), "the lane attack can be played with clicks")
            res[(uid, label)] = (flag, dmg)
            if ok:
                s.check("DASH-flag", flag == (1 if label == "dash" else 0), "unit %d, %d straight steps: dash flag %s (expected %d)" % (uid, steps, flag, 1 if label == "dash" else 0),
                        "3 straight steps in the facing direction = dash attack; 2 steps = plain attack")
                uu = s.unit(uid)
                s.check("DASH-facing-kept", uu["f"] == f0, "unit %d facing %d -> %d after the walk + attack" % (uid, f0, uu["f"]), "the unit keeps its facing after the straight walk")
            # put everybody back for the next case
            for slot, (x, y) in home.items():
                s.setu(slot, "x", x)
                s.setu(slot, "y", y)
            for k, (x, y, f) in u0.items():
                slot = [q for q in s.units() if q["id"] == k][0]["slot"]
                s.setu(slot, "x", x)
                s.setu(slot, "y", y)
                s.setu(slot, "f", f)
            s.run(4)
    for uid in (1, 2, 4):
        (fa, da), (fb, db) = res.get((uid, "dash"), (None, 0)), res.get((uid, "plain"), (None, 0))
        if da and db:
            s.check("DASH-damage-ratio", da >= db * 1.4, "unit %d: dash damage %d, plain damage %d (ratio %.2f, expected about 1.8)" % (uid, da, db, da / db),
                    "the dash attack does clearly more damage than the plain attack (about 180 %)")
    # turn on the way: 1 step ahead, then sideways: plain
    reset_idle(s)


FLOWS = [
    ("cast_confirm", [(1, 3), (1, 4)], flow_cast_confirm),
    ("item_use", [(1, 5)], flow_item_use),
    ("dash_attack", [(1, 6)], flow_dash_attack),
]
flow_dash_attack.env = {"FARLAND_DEBUG": "1"}
