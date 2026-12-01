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
    "INV-walk-step-ms": "a walk step (one tile) takes exactly the APD step time (160 / 300 ms run anims; original: docs/script-semantics.md)",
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


class Damage:
    """damage / healing numbers vs the HP change; dead units never targeted; dead pose"""

    def __init__(self):
        self.snap = {}
        self.seen = set()
        self.chain = {}  # unit id -> (base hp, expected deltas list, first frame)
        self.prev_pops = False

    def feed(self, s, d):
        if d["mode"] != "battle":
            return
        p = d["p"]
        pops = [q for q in p.get("pops", []) if q["nd"] > 0 or q["txt"].lstrip("-").isdigit()]
        hp = {u["id"]: u["hp"] for u in d["units"]}
        mhp = {u["id"]: u["mhp"] for u in d["units"]}
        # dead target: the targets of a weapon attack at the moment the action starts
        act = d.get("act")
        if act and act["a"] == 0 and (act["u"], tuple(act["tg"]), "tg") not in self.seen:
            self.seen.add((act["u"], tuple(act["tg"]), "tg"))
            for t in act["tg"]:
                if t in self.snap:
                    s.check("INV-dead-target", self.snap[t] > 0, "unit %d attacked unit %d which was already dead (hp %d)" %
                            (act["u"], t, self.snap[t]), DESC["INV-dead-target"])
        if not pops and not act:
            self.snap = hp
        # new pops
        for q in pops:
            key = (q["u"], q["t0"], q["txt"])
            if key in self.seen:
                continue
            self.seen.add(key)
            if not q["txt"].isdigit():
                continue
            v = int(q["txt"])
            base = self.snap.get(q["u"])
            if base is None:
                continue
            ch = self.chain.setdefault(q["u"], [base, [], d["_i"]])
            ch[1].append(v)
        if not pops and self.chain:
            for uid, (base, vals, f0) in self.chain.items():
                now_hp = hp.get(uid)
                if now_hp is None:
                    continue
                dmg, heal = base, base
                for v in vals:
                    dmg = max(0, dmg - v)
                    heal = min(mhp.get(uid, 999), heal + v)
                ok = now_hp in (dmg, heal) and (now_hp != base or sum(vals) == 0)
                s.check("INV-hp", ok, "unit %d: HP %d before, number(s) %s shown, HP after %d (expected %d, or %d if healing)" %
                        (uid, base, vals, now_hp, dmg, heal), DESC["INV-hp"])
            self.chain = {}
        # dead pose at rest
        if p.get("bs") == BS_PLAYER and d["_i"] > 40 and not act:
            for u in d["units"]:
                if u["hp"] <= 0 and u["md"] != 7 and u["st"] not in (9, 10) and "aname" in u:
                    ok = u["st"] == 1 and "DOWN_DAMAGE" in u.get("aname", "")
                    s.check("INV-dead-pose", ok, "unit %d hp 0: state %d anim %s (expected state 1 / DOWN_DAMAGE)" %
                            (u["id"], u["st"], u.get("aname")), DESC["INV-dead-pose"])

    def finish(self, s):
        pass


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
                self.tr.setdefault(u["id"], []).append((now, u["x"], u["y"], u["sx"], u["sy"], u.get("aname", ""), u.get("ams", 0)))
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
        for i in range(1, len(tr)):
            if i in bounds:
                continue
            dx, dy = tr[i][3] - tr[i - 1][3], tr[i][4] - tr[i - 1][4]
            n += 1
            m = max(abs(dx), abs(dy))
            worst = max(worst, m)
            zero += m == 0
            big += m > 4
        smooth = n and zero <= 0.15 * n and big == 0
        s.check("INV-walk-smooth", bool(smooth),
                "unit %d walk: %d of %d frames did not move, %d frames jumped > 4 px (worst %d px) - the position updates in ticks, not smoothly" %
                (uid, zero, n, big, worst), DESC["INV-walk-smooth"])
        if len(bounds) >= 2:
            durs = [tr[bounds[i + 1]][0] - tr[bounds[i]][0] for i in range(len(bounds) - 1)]
            avg = sum(durs) / len(durs)
            want = max(set(t[6] for t in tr[bounds[0]:bounds[-1]]), key=[t[6] for t in tr[bounds[0]:bounds[-1]]].count)
            s.check("INV-walk-step-ms", want > 0 and abs(avg - want) <= 2 * FRAME_MS and max(durs) - min(durs) <= 2 * FRAME_MS + 1,
                    "unit %d walk: tile steps took %s ms, the %s anim lasts %d ms (the exe waits for the anim end, +- 1 frame)" %
                    (uid, durs, tr[bounds[0]][5], want), DESC["INV-walk-step-ms"])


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
        for t in p["texts"]:
            x, y, w, h, ui, txt = t
            if not ui or w <= 0:
                continue
            cands = [r for r in rects if r[0] <= x < r[0] + r[2] and r[1] <= y < r[1] + r[3]]
            if not cands:
                continue
            r = min(cands, key=lambda r: r[2] * r[3])
            if r[2] * r[3] > 640 * 400:
                continue
            # a text the box is meant to clip (a window client) is not a bevel; test only against the smallest box
            ok = x + w <= r[0] + r[2] and y + h <= r[1] + r[3]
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
            if b == BS_ENEMY and self.prev in (BS_PLAYER, BS_RANGE, BS_MENU, BS_TARGET, BS_FACING, None):
                self.pending.append((d["_i"] + 2, "enemy phase"))
            elif b == BS_PLAYER and self.prev in (None, BS_ENEMY, BS_ACTING):
                if self.prev != BS_ACTING or d["p"].get("msgleft", 0) > 0 or True:
                    if self.prev in (None, BS_ENEMY):
                        self.pending.append((d["_i"] + 2, "player phase" + (" (after a load)" if self.prev is None else "")))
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
