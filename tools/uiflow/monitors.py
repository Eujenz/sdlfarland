"""Always-on invariant monitors: every frame the harness records is fed to each of them (Session.run -> feed).

Check ids (INV-*) are reported by run_all.py; a monitor only reports a check once it has actually been exercised, so
"n/a" in the table means the flows never reached the situation (not that it passed)."""
from harness import big5, FRAME_MS

BS_PLAYER, BS_RANGE, BS_MENU, BS_TARGET, BS_SUBLIST, BS_FACING, BS_ACTING, BS_ENEMY, BS_DONE = range(1, 10)

DESC = {
    "INV-visible": "every alive unit with a sprite is drawn (visible, has an animation) while the battle is idle",
    "INV-hp": "the target's HP drops by exactly the damage number shown (or rises by the healing shown)",
    "INV-dead-target": "dead units are never chosen as weapon / enemy-AI targets",
    "INV-dead-pose": "a dead unit (HP 0) is in state 'dead' and lies in the DOWN_DAMAGE pose",
    "INV-overlay-idle": "red / blue tile overlays only while the unit is idle (not walking / acting)",
    "INV-dlg-button": "a Win95 dialog's default button is raised (pressed only while the mouse button is held)",
    "INV-walk-smooth": "walk animation moves every frame in small even steps (no stutter / jumps)",
    "INV-walk-step-ms": "a walk step (one tile) takes exactly the APD step time (160 / 300 ms run anims; original: docs/engine/script-semantics.md)",
    "INV-text-box": "every UI text lies inside the window / control that holds it",
    "INV-turn-banner": "a turn banner / message is shown at the start of a phase",
    "INV-hint-text": "the hint box text fits its frame",
}


def alive(u):
    return u["hp"] > 0 and u["st"] not in (9, 10)


class Visible:
    """alive units that have a sprite must be drawn once the battle has settled (idle player phase)"""

    def feed(self, s, d):
        if d["mode"] != "battle" or d["p"].get("bs") != BS_PLAYER or d["p"].get("uis", -1) >= 0:
            return
        if d["_i"] < 30:
            return
        for u in d["units"]:
            if not alive(u) or u["md"] == 7 or "anim" not in u:
                continue
            bad = u["vis"] != 1 or u["anim"] < 0 or u["pat"] < 0 or u.get("stale") or u.get("hid")
            s.check("INV-visible", not bad, "unit id %d (slot %d) not drawn: vis=%s anim=%s pat=%s stale=%s hid=%s una=%s" %
                    (u["id"], u["slot"], u["vis"], u["anim"], u["pat"], u.get("stale"), u.get("hid"), u.get("una")),
                    DESC["INV-visible"])

    def finish(self, s):
        pass


def bs_acting_now(d):
    return d["p"].get("bs") == BS_ACTING


class Damage:
    """damage / healing numbers vs the HP change; units that are dead are never targeted; the dead pose"""

    def __init__(self):
        self.prev_hp = {}
        self.mhp = {}
        self.seen = set()
        self.key = None
        self.base = {}
        self.vals = {}
        self.last_pop = 0
        self.pstage = -1
        self.was_acting = False

    def verify(self, s):
        for slot, vals in self.vals.items():
            base = self.base.get(slot)
            now_hp = self.prev_hp.get(slot)
            if base is None or now_hp is None:
                continue
            mhp = self.mhp.get(slot, 999)
            exp = base
            for v, hl in vals:
                exp = min(mhp, exp + v) if hl else max(0, exp - v)
            ok = now_hp == exp
            s.check("INV-hp", ok, "unit slot %d: HP %d before the action, number(s) %s shown (damage -, heal +), HP after %d, expected %d" %
                    (slot, base, ["%s%d" % ("+" if h else "-", v) for v, h in vals], now_hp, exp), DESC["INV-hp"])
        self.vals = {}

    def feed(self, s, d):
        if d["mode"] != "battle":
            return
        p = d["p"]
        hp = {u["slot"]: u["hp"] for u in d["units"]}
        self.mhp = {u["slot"]: u["mhp"] for u in d["units"]}
        pa = d.get("pact")
        key = (pa["us"], pa["a"], tuple(pa["tgs"])) if pa else None
        stage = pa["stage"] if pa else -1
        # a new action: other actor / action / targets, or the stage counter went back (pact keeps the last action after it ended)
        newact = key != self.key or (stage < self.pstage and not bs_acting_now(d)) or (bs_acting_now(d) and not self.was_acting)
        self.pstage = stage
        self.was_acting = bs_acting_now(d)
        if newact:
            self.verify(s)
            self.key = key
            self.base = dict(self.prev_hp)  # the HP of the frame before the action was first seen
            # weapon attacks (a == 0) must not name a unit that was already down before the action began
            if pa and pa["a"] == 0:
                for t in pa["tgs"]:
                    if t in self.prev_hp:
                        s.check("INV-dead-target", self.prev_hp[t] > 0,
                                "unit slot %d attacked slot %d which was already dead (hp %d)" % (pa["us"], t, self.prev_hp[t]),
                                DESC["INV-dead-target"])
        pops = [q for q in p.get("pops", []) if (q.get("val") or q["txt"]).isdigit()]
        for q in pops:
            k = (q["s"], q["t0"], q.get("val") or q["txt"])
            if k in self.seen:
                continue
            self.seen.add(k)
            self.vals.setdefault(q["s"], []).append((int(q.get("val") or q["txt"]), bool(q.get("heal"))))
            self.last_pop = d["_i"]
        if self.vals and not pops and d["_i"] - self.last_pop > 6:
            self.prev_hp = hp
            self.verify(s)
        self.prev_hp = hp
        # a unit with 0 HP lies in state 'dead' (1) and, at rest, in the DOWN_DAMAGE pose
        for u in d["units"]:
            if u["hp"] <= 0 and u["md"] != 7 and u["st"] not in (9, 10) and "aname" in u and u["vis"] and d["_i"] > 40:
                if u["st"] != 1:
                    s.check("INV-dead-pose", False, "unit id %d (slot %d) has 0 HP but state %d, shown as %s: a corpse that stands up / can still be targeted (frame %d)" %
                            (u["id"], u["slot"], u["st"], u.get("aname"), d["_i"]), DESC["INV-dead-pose"])
                elif p.get("bs") == BS_PLAYER:
                    s.check("INV-dead-pose", "DOWN_DAMAGE" in u.get("aname", ""), "unit id %d (slot %d) dead but shown as %s, expected DOWN_DAMAGE" %
                            (u["id"], u["slot"], u.get("aname")), DESC["INV-dead-pose"])
                else:
                    s.check("INV-dead-pose", True, "", DESC["INV-dead-pose"])

    def finish(self, s):
        self.verify(s)


class Overlay:
    def finish(self, s):
        pass

    def feed(self, s, d):
        if d["mode"] != "battle":
            return
        p = d["p"]
        n = p.get("hl1", 0) + p.get("hl2", 0)
        if not n:
            return
        walking = [u for u in d["units"] if u.get("mv")]
        acting = p["bs"] == BS_ACTING
        s.check("INV-overlay-idle", not (walking or acting),
                "%d overlay tiles (blue %d / red %d) shown while %s" % (
                    n, p.get("hl1", 0), p.get("hl2", 0),
                    ("unit %d is walking" % walking[0]["id"]) if walking else "an action runs (bs=ACTING)"), DESC["INV-overlay-idle"])


class DlgButton:
    def finish(self, s):
        pass

    def feed(self, s, d):
        if d["mode"] != "battle":
            return
        p = d["p"]
        if p.get("dlg") != 1 or p["dpress"] < 0:
            if p.get("dlg") == 1:
                s.check("INV-dlg-button", True, "", DESC["INV-dlg-button"])
            return
        held = d["_md"].get("L")
        s.check("INV-dlg-button", bool(held), "end-turn dialog open with button %d drawn pressed (dpress=%d) and no mouse button held" %
                (p["dpress"], p["dpress"]), DESC["INV-dlg-button"])


class Walk:
    """collect walks of units (frames with mv=1) and judge them when they end"""

    def __init__(self):
        self.tr = {}  # unit id -> list of (now, x, y, sx, sy)

    def feed(self, s, d):
        if d["mode"] != "battle":
            return
        now = d["p"]["now"]
        live = set()
        for u in d["units"]:
            if u.get("mv"):
                live.add(u["id"])
                cam = d.get("cam") or (0, 0)  # world position: the enemy-phase camera follows the walking unit, which keeps its screen position still
                self.tr.setdefault(u["id"], []).append((now, u["x"], u["y"], u["sx"] + cam[0], u["sy"] + cam[1], u.get("aname", ""), u.get("ams", 0)))
        for uid in list(self.tr):
            if uid not in live:
                self.judge(s, uid, self.tr.pop(uid))

    def finish(self, s):
        for uid in list(self.tr):
            self.judge(s, uid, self.tr.pop(uid))

    def judge(self, s, uid, tr):
        if len(tr) < 30:
            return
        # tile steps: boundaries where (x, y) changes
        bounds = [i for i in range(1, len(tr)) if (tr[i][1], tr[i][2]) != (tr[i - 1][1], tr[i - 1][2])]
        # smoothness inside a step: screen displacement per frame
        zero = big = 0
        n = 0
        worst = 0
        # V18: a step over a height difference > 2 is JUMP1 / JUMP2 (DOWN2) / DOWN1 on a 70 ms arc (FS1 0x42821a, docs/archive/verify/v18-fs1-anim-equip.md):
        # neither smooth nor one APD step long, so its frames and its step are not judged with the plain-run rules
        def isj(t):
            return any(k in t[5] for k in ("JUMP", "DOWN1", "DOWN2"))
        for i in range(1, len(tr)):
            if i in bounds or isj(tr[i]) or isj(tr[i - 1]):
                continue
            dx, dy = tr[i][3] - tr[i - 1][3], tr[i][4] - tr[i - 1][4]
            n += 1
            m = max(abs(dx), abs(dy))
            worst = max(worst, m)
            zero += m == 0
            big += m > 8
        smooth = n and zero <= 0.15 * n and big == 0
        s.check("INV-walk-smooth", bool(smooth),
                "unit %d walk: %d of %d frames did not move, %d frames jumped > 8 px (worst %d px) - the position updates in ticks, not smoothly" %
                (uid, zero, n, big, worst), DESC["INV-walk-smooth"])
        plain = [i for i in range(len(bounds) - 1) if not any(isj(t) for t in tr[bounds[i]:bounds[i + 1]])]
        if len(plain) >= 2:
            durs = [tr[bounds[i + 1]][0] - tr[bounds[i]][0] for i in plain]
            avg = sum(durs) / len(durs)
            frames = [t for i in plain for t in tr[bounds[i]:bounds[i + 1]]]
            want = max(set(t[6] for t in frames), key=[t[6] for t in frames].count)
            s.check("INV-walk-step-ms", want > 0 and abs(avg - want) <= 2 * FRAME_MS and max(durs) - min(durs) <= 2 * FRAME_MS + 1,
                    "unit %d walk: tile steps took %s ms, the %s anim lasts %d ms (the exe waits for the anim end, +- 1 frame)" %
                    (uid, durs, frames[0][5], want), DESC["INV-walk-step-ms"])


def rect_in(a, b, tol=0):
    return a[0] >= b[0] - tol and a[1] >= b[1] - tol and a[0] + a[2] <= b[0] + b[2] + tol and a[1] + a[3] <= b[1] + b[3] + tol


class TextBox:
    """texts (text.c) vs the controls (bui.c w95_window / w95_bevel) drawn in the same frame; needs textlog on.
    A text belongs to the smallest control rectangle that contains its top-left corner; it must fit inside it."""

    def feed(self, s, d):
        p = d["p"]
        if "texts" not in p:
            return
        rects = [r[1:] for r in p["rects"]]
        if not rects:
            return
        for ti, t in enumerate(p["texts"]):
            x, y, w, h, ui, txt = t
            if not ui or w <= 0:
                continue
            cy = y + min(h, 14) // 2  # the text line's middle decides which control holds it
            # (a control drawn after the text - r[4] = number of texts before it - covers the text, it does not hold it)
            cands = [r for r in rects if r[0] <= x < r[0] + r[2] and r[1] <= cy < r[1] + r[3] and (len(r) < 5 or ti >= r[4])]
            if not cands:
                continue
            r = min(cands, key=lambda r: r[2] * r[3])
            if r[2] * r[3] > 640 * 400:
                continue
            # a text the box is meant to clip (a window client) is not a bevel; test only against the smallest box
            h = min(h, 14)  # glyph height of the 12 px UI face (text_line_height is the line pitch)
            # 2 px slack to the right: the 2-digit level "L21" of the roster header starts at the fixed x of the original (558) and ends 2 px
            # past the etched box, as a Windows static control would draw it
            ok = x + w <= r[0] + r[2] + 2 and y + h <= r[1] + r[3]
            if not ok:
                s.check("INV-text-box", False, "text %r at (%d,%d) %dx%d sticks out of its control (%d,%d) %dx%d by %d px right / %d px down" %
                        (big5(txt), x, y, w, h, r[0], r[1], r[2], r[3], max(0, x + w - r[0] - r[2]), max(0, y + h - r[1] - r[3])),
                        DESC["INV-text-box"])
            else:
                s.check("INV-text-box", True, "", DESC["INV-text-box"])

    def finish(self, s):
        pass


class Banner:
    """a message / banner must be up when a phase starts: the player phase (also the first one after a load) and the enemy phase.
    Judged two frames after the phase change, from the engine's message text (battle.c msg / msgleft)."""

    def __init__(self):
        self.prev = None
        self.pending = []

    def feed(self, s, d):
        if d["mode"] != "battle":
            return
        b = d["p"]["bs"]
        if b != self.prev:
            # FS.EXE (docs/archive/verify/v12-owner-slot2.md item 2): the "第 N 回合" modal wait 0x43e614 exists only at the start of a player
            # phase that follows an enemy phase (0x41b5c4); an enemy phase start and a loaded battle show nothing
            if b == BS_PLAYER and self.prev == BS_ENEMY:
                self.pending.append((d["_i"] + 2, "player phase"))
            self.prev = b
        for item in list(self.pending):
            if d["_i"] >= item[0]:
                self.pending.remove(item)
                shown = bool(d["p"].get("msg")) and d["p"].get("msgleft", 0) > 0
                s.check("INV-turn-banner", shown, "no turn banner at the start of the %s (battle message empty, msg=%r msgleft=%s)" %
                        (item[1], d["p"].get("msg"), d["p"].get("msgleft")), DESC["INV-turn-banner"])

    def finish(self, s):
        pass


def default_monitors():
    return [Visible(), Damage(), Overlay(), DlgButton(), Walk(), TextBox(), Banner()]
