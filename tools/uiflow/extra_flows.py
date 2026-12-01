"""Flows that run whole phases: the enemy phase (walks, hits, targets), dead units, save / load through the menu."""
from pathlib import Path

from harness import Fail, big5, FRAME_MS
from helpers import *
from flows import reset_idle, dialog_btn
from monitors import DESC


def end_turn_f10(s):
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
    """a dead enemy: no red tile on it, lies in the DOWN_DAMAGE pose; a dead party unit next to an enemy is never attacked"""
    start_idle(s)
    es = s.enemies()
    pu = [u for u in s.party() if u["hp"] > 0]
    if not es or len(pu) < 2:
        s.check("DEAD-setup", False, "needs >= 2 party units and an enemy")
        return
    # 1. dead enemy next to a live party unit
    u = pu[0]
    e = nearest_enemy(s, u)
    s.setu(e["slot"], "hp", 0)
    s.setu(e["slot"], "st", 1)
    s.run(30)
    ee = [x for x in s.units() if x["slot"] == e["slot"]][0]
    s.check("INV-dead-pose", ee["st"] == 1 and "DOWN_DAMAGE" in ee.get("aname", ""),
            "dead enemy (slot %d) shows anim %s state %d, expected DOWN_DAMAGE" % (e["slot"], ee.get("aname"), ee["st"]), DESC["INV-dead-pose"])
    if select(s, u):
        reds = {(h[0], h[1]) for h in hl_tiles(s.cur, 2)}
        s.check("DEAD-no-red", (ee["x"], ee["y"]) not in reds, "the dead enemy's tile is marked attackable (red)", "a dead enemy is not offered as an attack target")
    reset_idle(s)
    # 2. dead party unit placed next to the nearest living enemy; the enemy phase must not attack it
    live = [x for x in s.enemies()]
    if not live:
        return
    target = live[0]
    d = pu[1]
    placed = False
    for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1), (1, 1), (-1, -1)):
        tx, ty = target["x"] + dx, target["y"] + dy
        sx, sy = s.tile_xy(tx, ty)
        if sy != -9999 and not s.unit_at_tile(tx, ty):
            s.setu(d["slot"], "x", tx)
            s.setu(d["slot"], "y", ty)
            s.setu(d["slot"], "hp", 0)
            s.setu(d["slot"], "st", 1)
            placed = True
            break
    s.run(30)
    if placed:
        dd = [x for x in s.units() if x["slot"] == d["slot"]][0]
        s.check("INV-dead-pose", dd["st"] == 1 and "DOWN_DAMAGE" in dd.get("aname", ""),
                "dead party unit shows anim %s state %d, expected DOWN_DAMAGE" % (dd.get("aname"), dd["st"]), DESC["INV-dead-pose"])
    # the party unit that stays alive stays out of reach; end turn and watch the targets (monitor INV-dead-target)
    end_turn_f10(s)
    wait_player_phase(s, 5000)
    s.run(60)
    if placed:
        dd = [x for x in s.units() if x["slot"] == d["slot"]][0]
        s.check("DEAD-untouched", dd["hp"] == 0 and dd["st"] == 1, "dead party unit changed during the enemy phase: hp %d state %d" % (dd["hp"], dd["st"]),
                "enemies leave a dead unit alone")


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
    btns = [t for t in texts if t[4].replace(" ", "")[:2] in ("存檔", "儲存", "確定", "存取")]
    names = [t[4] for t in texts]
    # a row (slot 5) then the confirm button
    if rows:
        r = rows[min(4, len(rows) - 1)]
        s.click(r[0] + 20, r[1] + 6, settle=3)
    ok_btn = [t for t in texts if t[4].replace(" ", "") in ("存檔", "確定", "儲存", "存檔(S)", "確定(O)")]
    s.check("SAVE-button", bool(ok_btn), "no confirm button text found among %s" % names[-12:], "the save screen has a confirm button")
    if ok_btn:
        b = ok_btn[0]
        s.click(b[0] + b[2] // 2, b[1] + b[3] // 2, settle=8)
    s.textlog(False)
    reset_idle(s)
    saved = sorted(Path(s.out, "saves").glob("SAVE*.DAT"), key=lambda f: -f.stat().st_mtime_ns)
    s.check("SAVE-writes-file", bool(saved) and saved[0].name != "SAVE31.DAT" or len(saved) > 1, "no save file was written by the save screen")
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
    if rows:
        r = rows[min(4, len(rows) - 1)]
        s.click(r[0] + 20, r[1] + 6, settle=3)
    btn = [t for t in texts if t[4].replace(" ", "") in ("讀取", "確定", "讀取(L)", "確定(O)")]
    if btn:
        s.click(btn[0][0] + btn[0][2] // 2, btn[0][1] + btn[0][3] // 2, settle=60)
    s.textlog(False)
    s.run(120)
    s.check("LOAD-returns", s.cur["mode"] == "battle", "after loading the slot the game is in mode %s" % s.cur["mode"], "loading a slot returns to the battle")
    if s.cur["mode"] == "battle":
        reset_idle(s)
        s.wait_idle(max_frames=900)
        u1 = {x["id"]: (x["x"], x["y"], x["hp"]) for x in s.units() if x["slot"] < 10}
        s.check("LOAD-roundtrip", u1 == u0, "loaded state differs from the saved one: %s vs %s" % (u1, u0), "save then load restores the party")


FLOWS = [
    ("enemy_phase", [(1, 6), (1, 0), (2, 2), (2, 3)], flow_enemy_phase),
    ("dead_units", [(1, 6), (2, 2)], flow_dead_units),
    ("save_load", [(1, 6), (2, 2)], flow_save_load),
]
