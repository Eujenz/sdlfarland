"""Manual checklist 2-9 / 2-10 (FS2 SAVE07, chapter 16 boss, unit id 25 = CHAR_72A): the boss is drawn (visible, animated), big, and the 身份
window opens for it with its text inside."""
from harness import Fail, big5, find_up, FRAME_MS
from helpers import *
from flows import reset_idle
from manual_flows import cid, ptr, warps, texts, find_text, text_center, diff_box, CUR


def flow_boss(s):
    start_idle(s)
    boss = s.unit(25)
    s.check("BOSS-present", boss is not None, "unit id 25 is not in the save")
    if not boss:
        return
    s.check("BOSS-state", boss["hp"] > 0 and boss["vis"] == 1 and boss["anim"] >= 0 and boss["pat"] >= 0 and "aname" in boss,
            "boss unit: hp %d vis %s anim %s pat %s aname %s" % (boss["hp"], boss["vis"], boss["anim"], boss["pat"], boss.get("aname")), "the boss unit is alive, visible and has an animation (CHAR_72A loads)")
    # bring it into view
    if not (60 <= boss["sx"] <= 580 and 120 <= boss["sy"] <= 400):
        s.setcam(max(0, boss["sx"] + s.cur["cam"][0] - 320), max(0, boss["sy"] + s.cur["cam"][1] - 240))
        boss = s.unit(25)
    s.run(10)
    with_boss = s.image("boss_with")
    sx, sy = boss["sx"], boss["sy"]
    # take the boss away (another tile far from here) and look at what changed: the sprite's extent
    s.setu(boss["slot"], "x", 0)
    s.setu(boss["slot"], "y", 0)
    s.run(6)
    without = s.image("boss_without")
    import numpy as np
    A = np.asarray(with_boss.convert("RGB")).astype(int)
    B = np.asarray(without.convert("RGB")).astype(int)
    diff = (np.abs(A - B).max(axis=2) > 30)
    ys, xs = np.where(diff[:400, :])
    near = (np.abs(xs - sx) < 140) & (np.abs(ys - (sy - 40)) < 160)
    if near.sum() > 0:
        w = xs[near].max() - xs[near].min() + 1
        h = ys[near].max() - ys[near].min() + 1
    else:
        w = h = 0
    s.check("BOSS-drawn", near.sum() > 1500, "the boss sprite changed only %d pixels around %s,%s" % (int(near.sum()), sx, sy), "the boss is drawn on the map")
    s.check("BOSS-big", w >= 60 and h >= 80, "boss sprite extent %dx%d px (a large winged figure should be at least 60x80)" % (w, h), "the boss is a large figure (not a normal unit-sized sprite)")
    # identity window
    s.setu(boss["slot"], "x", boss["x"])
    s.setu(boss["slot"], "y", boss["y"])
    s.run(6)
    boss = s.unit(25)
    s.textlog(True)
    s.click(boss["sx"], boss["sy"], settle=4)
    s.run(4)
    s.check("BOSS-identity", P(s.cur)["uis"] == UIK["UNIT"], "a click on the boss opened no 身份 window (uis %s bs %s)" % (P(s.cur)["uis"], bs(s.cur)), "a click on the boss opens its 身份 window")
    if P(s.cur)["uis"] == UIK["UNIT"]:
        tx = texts(s)
        s.check("BOSS-identity-text", len([t for t in tx if t[4]]) >= 8, "identity window text lines: %d" % len([t for t in tx if t[4]]), "the 身份 window shows the boss's data")
        s.png("boss_identity")
        s.key("Escape")
    s.textlog(False)
    reset_idle(s)


FLOWS = [
    ("boss_view", [(2, 7)], flow_boss),
]
