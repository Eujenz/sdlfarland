"""Flows that run whole phases: the enemy phase (walks, hits, targets), dead units, save / load through the menu."""
from pathlib import Path

from harness import Fail, big5, FRAME_MS
from helpers import *
from flows import reset_idle, dialog_btn
from monitors import DESC


def end_turn_f10(s):
    from flows import reset_idle
    reset_idle(s)
    if P(s.cur).get("bn"):
        s.key("Escape", settle=1)  # the turn banner is a modal wait (FS.EXE 0x43e614): its first key press is eaten by it
    s.key("F10")
    s.key("y", settle=1)


def wait_player_phase(s, max_frames=6000):
    """run until the next player phase is idle"""
    seen_enemy = bs(s.cur) == BS["ENEMY"]
    for _ in range(0, max_frames, 10):
        s.run(10)
        b = bs(s.cur)
        if b == BS["ENEMY"] or P(s.cur).get("dlg"):
            seen_enemy = True
        if b == BS["DONE"] or s.cur["mode"] != "battle":
            return "battle over"
        if seen_enemy and b == BS["PLAYER"] and not P(s.cur).get("pop"):
            return "ok"
    raise Fail("enemy phase did not end in %d frames" % max_frames)


def attack_if_possible(s):
    ready_all(s)
    """a human turn: the first ready unit attacks the nearest enemy (moving next to it when needed)"""
    for u in s.party():
        if u["hp"] <= 0 or u["st"] in (1, 9, 10) or u["moved"] or u["acted"]:
            continue
        e = nearest_enemy(s, u)
        if not e:
            return False
        if not select(s, u):
            reset_idle(s)
            continue
        reds = hl_tiles(s.cur, 2)
        if not reds:
            move_toward(s, u, e)
            reds = hl_tiles(s.cur, 2)
        if reds and bs(s.cur) == BS["RANGE"]:
            s.click(reds[0][3], reds[0][4], settle=2)
            s.run(30)
            s.wait_idle(max_frames=1500, what="attack end")
            return True
        reset_idle(s)
    return False


def flow_enemy_phase(s):
    """3 rounds: a human attack, end turn (F10 + Y), the whole enemy phase.  Monitors: banners, walks, overlays, HP vs numbers, targets"""
    start_idle(s)
    ready_all(s)
    for rnd in range(3):
        attack_if_possible(s)
        reset_idle(s)
        end_turn_f10(s)
        s.check("ENEMY-starts", bs(s.cur) == BS["ENEMY"], "end turn (F10, Y) did not start the enemy phase (bs=%s)" % bs(s.cur), "F10 + Y starts the enemy phase")
        r = wait_player_phase(s)
        if r != "ok":
            break
        s.check("ENEMY-ends", True, "", "the enemy phase ends and the next player phase starts")
        s.wait_idle(max_frames=400)


def flow_dead_units(s):
    """kill an enemy by a human attack and let an enemy kill a party unit; then: corpses lie in the DOWN_DAMAGE pose, are not
    offered as targets (no red tile), are never attacked by the enemy phase (monitors INV-dead-pose / INV-dead-target)"""
    start_idle(s)
    ready_all(s)
    pu = [u for u in s.party() if u["hp"] > 0]
    if not s.enemies() or len(pu) < 2:
        s.check("DEAD-setup", False, "needs >= 2 party units and an enemy")
        return
    u = pu[0]
    e = nearest_enemy(s, u)
    # 1. the enemy has 1 HP and stands next to the unit, the human attacks it: afterwards it is gone or a corpse, and not a target
    bring_next_to(s, e, u)
    s.setu(e["slot"], "hp", 1)
    s.run(2)
    e = [x for x in s.units() if x["slot"] == e["slot"]][0]
    u = [x for x in s.units() if x["slot"] == u["slot"]][0]
    if select(s, u):
        reds = hl_tiles(s.cur, 2)
        if not reds:
            move_toward(s, u, e)
            reds = hl_tiles(s.cur, 2)
        if reds and bs(s.cur) == BS["RANGE"]:
            tgt = [r for r in reds if (r[0], r[1]) == (e["x"], e["y"])] or reds
            s.click(tgt[0][3], tgt[0][4], settle=2)
            s.run(30)
            s.wait_idle(max_frames=2000, what="end of the kill")
        else:
            reset_idle(s)
    ee = [x for x in s.units() if x["slot"] == e["slot"]]
    killed = (not ee) or ee[0]["hp"] <= 0
    s.check("DEAD-kill-works", killed, "the 1 HP enemy survived the human attack (hp %s): attack missed or was not delivered" % (ee[0]["hp"] if ee else None),
            "a 1 HP enemy dies from a human attack")
    if killed and ee and not ee[0]["hid"] and ee[0]["hp"] <= 0 and ee[0].get("md") != 7:  # a looted kill is a chest (mode 7) that stays until a unit stands on it (V26)
        s.check("INV-dead-pose", ee[0]["st"] == 1 and "DOWN_DAMAGE" in ee[0].get("aname", ""),
                "killed enemy (slot %d) shows anim %s state %d, expected DOWN_DAMAGE" % (e["slot"], ee[0].get("aname"), ee[0]["st"]), DESC["INV-dead-pose"])
        others = [x for x in s.party() if x["hp"] > 0 and not x["acted"]]
        if others and select(s, others[0]):
            reds = {(h[0], h[1]) for h in hl_tiles(s.cur, 2)}
            s.check("DEAD-no-red", (ee[0]["x"], ee[0]["y"]) not in reds, "the killed enemy's tile is marked attackable (red)",
                    "a dead unit is not offered as an attack target")
        reset_idle(s)
    # 2. a dead party unit lies next to an enemy; the enemy phases must leave the corpse alone and it must lie in the DOWN_DAMAGE pose
    live = s.enemies()
    victim = pu[1]
    placed = False
    if live:
        target = live[0]
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1), (1, 1), (-1, -1)):
            tx, ty = target["x"] + dx, target["y"] + dy
            sx, sy = s.tile_xy(tx, ty)
            if sy != -9999 and not s.unit_at_tile(tx, ty):
                s.setu(victim["slot"], "x", tx)
                s.setu(victim["slot"], "y", ty)
                s.setu(victim["slot"], "hp", 0)
                s.setu(victim["slot"], "st", 1)
                placed = True
                break
    for rnd in range(3):
        end_turn_f10(s)
        wait_player_phase(s, 6000)
        s.run(40)
        vv = [x for x in s.units() if x["slot"] == victim["slot"]]
        if placed and vv and vv[0]["hp"] <= 0:
            s.check("INV-dead-pose", vv[0]["st"] == 1 and "DOWN_DAMAGE" in vv[0].get("aname", ""),
                    "killed party unit shows anim %s state %d, expected DOWN_DAMAGE" % (vv[0].get("aname"), vv[0]["st"]), DESC["INV-dead-pose"])
        if vv and vv[0]["hp"] <= 0:
            s.check("DEAD-untouched", vv[0]["st"] == 1, "dead party unit state changed to %d" % vv[0]["st"], "enemies leave a dead unit alone")


def flow_phase_banner(s):
    """(the banner itself is judged by the INV-turn-banner monitor on every phase start; this flow just runs both phases)"""
    start_idle(s)
    end_turn_f10(s)
    wait_player_phase(s, 5000)


def flow_save_load(s):
    """F5 save screen: pick a slot, confirm; F1 load screen: pick it back; the battle state round-trips"""
    start_idle(s)
    u0 = {x["id"]: (x["x"], x["y"], x["hp"]) for x in s.units() if x["slot"] < 10}
    s.textlog(True)
    s.key("F5")
    s.run(3)
    p = P(s.cur)
    s.check("SAVE-open", p["uis"] == UIK["SAVE"], "F5 did not open the save screen (uis=%s)" % p["uis"], "F5 opens the save screen")
    if p["uis"] != UIK["SAVE"]:
        return
    texts = [(t[0], t[1], t[2], t[3], big5(t[5])) for t in P(s.cur)["texts"]]
    s.png("save_screen")
    rows = [t for t in texts if t[4].strip().split(":")[0].strip().isdigit()]
    s.check("SAVE-rows", len(rows) >= 8, "the save list shows %d rows" % len(rows), "the save screen lists the slots")
    btns = [t for t in texts if t[4].replace(" ", "")[:2] in ("存檔", "儲存", "確定", "決定", "存取")]
    names = [t[4] for t in texts]
    # a row (slot 5) then the confirm button
    if rows:
        r = rows[min(4, len(rows) - 1)]
        s.click(r[0] + 20, r[1] + 6, settle=3)
    ok_btn = [t for t in texts if t[4].replace(" ", "") in ("存檔", "確定", "儲存", "存檔(S)", "確定(O)", "確定(D)", "決定(D)", "決定")]
    s.check("SAVE-button", bool(ok_btn), "no confirm button text found among %s" % names[-12:], "the save screen has a confirm button")
    if ok_btn:
        b = ok_btn[0]
        s.click(b[0] + b[2] // 2, b[1] + b[3] // 2, settle=8)
    s.textlog(False)
    reset_idle(s)
    saved = sorted(Path(s.out, "saves").glob("SAVE*.DAT"), key=lambda f: -f.stat().st_mtime_ns)
    s.check("SAVE-writes-file", bool(saved) and saved[0].name != "SAVE31.DAT" or len(saved) > 1, "no save file was written by the save screen")
    # the same slot again: the 確認 box asks before it overwrites (FS1 0x43c252), 否 focused; 否 keeps the list, 是 saves
    if rows and ok_btn:
        s.textlog(True)
        s.key("F5")
        s.run(3)
        r = rows[min(4, len(rows) - 1)]
        s.click(r[0] + 20, r[1] + 6, settle=3)
        b = ok_btn[0]
        s.click(b[0] + b[2] // 2, b[1] + b[3] // 2, settle=3)
        asked = any("要取代現有的嗎" in big5(t[5]) for t in P(s.cur)["texts"])
        s.check("SAVE-overwrite-ask", asked, "saving over a used slot did not ask", "saving over a used slot asks 「要取代現有的嗎？」 first")
        s.key("Return", settle=3)  # 否 has the focus
        still = P(s.cur)["uis"] == UIK["SAVE"] and not any("要取代現有的嗎" in big5(t[5]) for t in P(s.cur)["texts"])
        s.check("SAVE-overwrite-no", still, "Enter on the overwrite question (否 focused) did not keep the save list", "否 keeps the save list open")
        # the same with real mouse clicks (down + up): 否 keeps the list, 是 writes the save (the 確認 box answers on the release)
        def ask_up():
            return any("要取代現有的嗎" in big5(t[5]) for t in P(s.cur)["texts"])
        s.click(b[0] + b[2] // 2, b[1] + b[3] // 2, settle=3)
        s.check("SAVE-overwrite-ask2", ask_up(), "saving over a used slot did not ask the second time")
        s.click(388, 253, settle=3)  # 否 (x 356..421, y 242..265)
        s.check("SAVE-overwrite-click-no", P(s.cur)["uis"] == UIK["SAVE"] and not ask_up(),
                "clicking 否 on the overwrite question did not close the question and keep the list", "clicking 否 keeps the save list open")
        s.click(b[0] + b[2] // 2, b[1] + b[3] // 2, settle=3)
        saves = Path(s.out, "saves")
        mt0 = {f.name: f.stat().st_mtime_ns for f in saves.glob("SAVE*.DAT")}
        s.click(310, 253, settle=8)  # 是 (x 278..343, y 242..265)
        mt1 = {f.name: f.stat().st_mtime_ns for f in saves.glob("SAVE*.DAT")}
        s.check("SAVE-overwrite-click-yes", any(mt1[k] != v for k, v in mt0.items() if k in mt1) and not ask_up(),
                "clicking 是 on the overwrite question did not write the save", "clicking 是 overwrites the slot")
        s.textlog(False)
        reset_idle(s)
        s.check("SAVE-overwrite-yes", P(s.cur)["uis"] != UIK["SAVE"], "是 on the overwrite question did not save and close", "是 overwrites the slot and closes the list")
    # change the world, load back
    u = pick_party(s)
    if u and select(s, u):
        blue = hl_tiles(s.cur, 1)
        far = max(blue, key=lambda h: abs(h[0] - u["x"]) + abs(h[1] - u["y"]))
        s.click(far[3], far[4])
        reset_idle(s)
    s.key("F1")
    s.textlog(True)
    s.run(3)
    texts = [(t[0], t[1], t[2], t[3], big5(t[5])) for t in P(s.cur)["texts"]]
    rows = [t for t in texts if t[4].strip().split(":")[0].strip().isdigit()]
    s.check("LOAD-open", P(s.cur)["uis"] == UIK["LOAD"], "F1 did not open the load screen", "F1 opens the load screen")
    # no row click: the list opens with the newest save selected (two saves of one minute: the later slot, as in the original), and
    # a fixed row can be an empty slot once the list is scrolled to it; 確定 loads that default selection
    btn =[t for t in texts if t[4].replace(" ", "") in ("讀取", "確定", "讀取(L)", "確定(O)", "確定(D)", "決定(D)", "決定")]
    if btn:
        s.click(btn[0][0] + btn[0][2] // 2, btn[0][1] + btn[0][3] // 2, settle=60)
    s.textlog(False)
    s.run(120)
    s.check("LOAD-returns", s.cur["mode"] == "battle", "after loading the default slot the game is in mode %s (button found: %s)" % (s.cur["mode"], bool(btn)), "loading a slot returns to the battle")
    if s.cur["mode"] == "battle":
        reset_idle(s)
        s.wait_idle(max_frames=900)
        u1 = {x["id"]: (x["x"], x["y"], x["hp"]) for x in s.units() if x["slot"] < 10}
        s.check("LOAD-roundtrip", u1 == u0, "loaded state differs from the saved one: %s vs %s" % (u1, u0), "save then load restores the party")


def flow_shadow(s):
    """Every character has a ground shadow: a 50 % checkerboard of dark pixels (48 x 32 ellipse under the feet, docs/archive/verify/v14).
    Pixel check: on some row under a party unit's feet a run of alternating dark / light pixels (the checkerboard)."""
    start_idle(s)
    im = s.image("shadow")
    best = 0
    for u in s.party():
        if u["hp"] <= 0 or not (30 <= u["sx"] < 610 and 20 <= u["sy"] < 350):
            continue
        for y in range(u["sy"] - 8, u["sy"] + 14):
            dark = [max(im.getpixel((x, y))) <= 24 for x in range(u["sx"] - 24, u["sx"] + 25)]
            run = 0
            for a, b in zip(dark, dark[1:]):  # longest stretch that alternates
                run = run + 1 if a != b else 0
                best = max(best, run)
    s.check("SHADOW-checker", best >= 8, "no unit has an alternating dark / light run under it (longest %d)" % best,
            "a unit's ground shadow is a 50 % checkerboard")


def flow_shadow_cam(s):
    """V16 (docs/archive/verify/v16-levitate-shadow.md): the ground-shadow checkerboard moves rigidly with its unit, whatever the camera.  In the original (the
    scroll words poked with the sprites' screen positions shifted along, shadow captured at camera offsets 0 / 1 / 2 / 3 px) every dark pixel of the
    shadow satisfies (screen x + screen y + camera x + camera y) even, i.e. a camera step of one pixel moves the pattern with the sprite; a
    pattern fixed to the screen would flip at an odd camera sum.  Pixel check: the dark mask around a unit's feet at camera + (1, 0) / (0, 1) /
    (1, 1) equals the mask at the first camera, shifted by the unit's own screen displacement."""
    start_idle(s)
    base = None
    for u in s.party():
        if u["hp"] <= 0 or not (60 <= u["sx"] < 580 and 40 <= u["sy"] < 400):
            continue
        im0 = s.image("shadowcam0")
        win = [(x, y) for y in range(u["sy"] + 4, u["sy"] + 15) for x in range(u["sx"] - 22, u["sx"] + 23)]
        dark0 = {(x - u["sx"], y - u["sy"]) for x, y in win if max(im0.getpixel((x, y))) <= 24}
        if len(dark0) >= 40:
            base = (u, dark0)
            break
    if base is None:
        s.check("SHADOWCAM-unit", False, "no party unit with a visible shadow in the middle of the screen", "a unit to look at")
        return
    u0, dark0 = base
    cam0 = s.cur["cam"][:]
    results = []
    for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1), (1, 1), (-1, -1), (3, 2), (-3, -2)):
        s.setcam(cam0[0] + dx, cam0[1] + dy)
        cam = s.cur["cam"][:]
        u = [x for x in s.party() if x["slot"] == u0["slot"]][0]
        if cam == cam0:
            continue
        im = s.image("shadowcam1")
        dark = {(x - u["sx"], y - u["sy"]) for y in range(u["sy"] + 4, u["sy"] + 15) for x in range(u["sx"] - 22, u["sx"] + 23)
                if 0 <= x < 640 and 0 <= y < 480 and max(im.getpixel((x, y))) <= 24}
        results.append(((cam[0] - cam0[0]) + (cam[1] - cam0[1]), len(dark ^ dark0), len(dark0)))
        s.setcam(cam0[0], cam0[1])
    s.check("SHADOWCAM-odd", any(r[0] % 2 for r in results), "the camera could not be moved by an odd amount (%s)" % results, "the camera can be put on an odd sum")
    s.check("SHADOWCAM-rigid", bool(results) and all(r[1] <= r[2] // 10 for r in results),
            "dark-mask differences (camera step, differing pixels, shadow pixels) %s: the shadow pattern does not move with the sprite" % results,
            "the shadow checkerboard keeps its place relative to the unit at odd and even camera steps")



def flow_loot_pickup(s):
    """a killed enemy that carries gold becomes a gold bag (mode 7); a party unit can walk onto its tile (FS1 0x416c96: the unit on a
    clicked blue tile is attacked only when 0x4373f6 calls it hostile, never for a mode 7 object, else the unit moves there) and takes it"""
    start_idle(s)
    ready_all(s)
    pu = [u for u in s.party() if u["hp"] > 0 and u["st"] not in (1, 9, 10)]
    if not s.enemies() or len(pu) < 2:
        s.check("LOOT-setup", False, "needs >= 2 party units and an enemy")
        return
    u = pu[0]
    e = nearest_enemy(s, u)
    bring_next_to(s, e, u)
    s.setu(e["slot"], "hp", 1)
    s.setu(e["slot"], "loot", 0)  # an item would be taken instead of the gold (FS1 0x418d84)
    s.setu(e["slot"], "lootg", 77)
    s.run(2)
    e = [x for x in s.units() if x["slot"] == e["slot"]][0]
    u = [x for x in s.units() if x["slot"] == u["slot"]][0]
    if select(s, u):
        reds = [r for r in hl_tiles(s.cur, 2) if (r[0], r[1]) == (e["x"], e["y"])]
        if reds and bs(s.cur) == BS["RANGE"]:
            s.click(reds[0][3], reds[0][4], settle=2)
            s.run(30)
            s.wait_idle(max_frames=2000, what="end of the kill")
        else:
            reset_idle(s)
    bag = [x for x in s.units() if x["slot"] == e["slot"]]
    s.check("LOOT-bag", bool(bag) and bag[0]["md"] == 7, "the killed enemy with gold is %s" % (bag[0] if bag else "gone"),
            "a killed enemy that carries gold becomes a gold bag (mode 7)")
    if not bag or bag[0]["md"] != 7:
        return
    bag = bag[0]
    w = [x for x in s.party() if x["hp"] > 0 and x["st"] not in (1, 9, 10) and x["slot"] != u["slot"]][0]
    s.setu(w["slot"], "moved", 0)
    s.setu(w["slot"], "acted", 0)
    bring_next_to(s, w, bag)
    w = [x for x in s.units() if x["slot"] == w["slot"]][0]
    gold0 = s.cur.get("gold", 0)
    ok = select(s, w)
    blue = [h for h in hl_tiles(s.cur, 1) if (h[0], h[1]) == (bag["x"], bag["y"])]
    s.check("LOOT-tile-blue", ok and bool(blue), "the gold bag's tile (%d,%d) is not marked as a move tile" % (bag["x"], bag["y"]),
            "the tile of a dropped item / gold bag is a move tile")
    if not blue:
        reset_idle(s)
        return
    s.click(blue[0][3], blue[0][4], settle=4)
    w2 = [x for x in s.units() if x["slot"] == w["slot"]][0]
    s.check("LOOT-walk-on", (w2["x"], w2["y"]) == (bag["x"], bag["y"]),
            "clicking the gold bag's tile left the unit at (%d,%d) (state bs=%s)" % (w2["x"], w2["y"], bs(s.cur)),
            "a click on the gold bag's tile moves the unit there")
    if bs(s.cur) == BS["FACING"]:
        face_click(s, w2, 0)
    s.run(20)
    s.wait_idle(max_frames=3000, what="end of the walk and the pickup")
    gone = not [x for x in s.units() if x["slot"] == bag["slot"] and x["md"] == 7]
    s.check("LOOT-taken", gone and s.cur.get("gold", 0) == gold0 + 77,
            "after the walk the bag is %s and gold %d -> %d" % ("gone" if gone else "still there", gold0, s.cur.get("gold", 0)),
            "standing on the gold bag takes it: gold + value, the bag is removed")

def flow_hud_mp_bar(s):
    """the unit panel draws the MP track (max MP) under the current MP (FS1 0x436d31 / FS2 0x43ea2e): a unit with 0 MP still shows a track"""
    start_idle(s)
    u = next((x for x in s.units() if x["slot"] < 10 and x["hp"] > 0 and x.get("mp", 0) > 0), None)  # a caster: max MP > 0
    if not u:
        s.check("HUD-MP-unit", False, "no party unit with MP")
        return
    s.setu(u["slot"], "mp", 0)
    right = u["sx"] <= 320
    s.move(u["sx"], u["sy"], settle=6)
    im = s.image("hud_mp0")
    px = 348 if right else 0
    n = 0
    for x in range(px + 112, px + 262):
        n += any(im.getpixel((x, y)) in ((159, 227, 255), (28, 102, 255)) for y in range(442, 458))  # the track strip: FS1 light edge row, FS2 blue body
    s.check("HUD-MP-track", n >= 4, "a unit with 0 MP shows a %d px wide MP track in the battle panel (the max-MP strip is missing)" % n,
            "the battle unit panel draws the max-MP track under the current MP")


FLOWS = [
    ("hud_mp_bar", [(1, 6), (2, 2)], flow_hud_mp_bar),
    ("enemy_phase", [(1, 6), (1, 0), (2, 2), (2, 3)], flow_enemy_phase),
    ("dead_units", [(1, 6), (2, 2)], flow_dead_units),
    ("save_load", [(1, 6), (2, 2)], flow_save_load),
    ("shadow", [(1, 6), (2, 2)], flow_shadow),
    ("shadow_cam", [(1, 6), (2, 2)], flow_shadow_cam),
    ("loot_pickup", [(1, 6), (2, 2)], flow_loot_pickup),
]
