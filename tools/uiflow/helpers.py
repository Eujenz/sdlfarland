"""Human-style building blocks for the flows: select / move / attack / face / popup / dialogs, all through mouse and keys."""
import hashlib
from harness import Fail, big5

BS = dict(PLAYER=1, RANGE=2, MENU=3, TARGET=4, SUBLIST=5, FACING=6, ACTING=7, ENEMY=8, DONE=9)
UIK = dict(SHOP=0, ROSTER=1, SAVE=2, LOAD=3, TITLE=4, BGM=5, EPISODE=6, UNIT=7)
CMD = dict(ACT=0x66, ENDTURN=40009, ROSTER=40010, FULL=40003, QUIT=40004, OPT=40012, LOAD=40028, SAVE=40029, MAP=40030, OBJ=40032,
           CAST=40024, NOCAST=40025, NOTARGET=40027)


def P(d):
    return d["p"]


def bs(d):
    return d["p"].get("bs")


def center(r):
    return (r[0] + r[2] // 2, r[1] + r[3] // 2)


def start_idle(s, frames=90):
    """let the load settle and the first phase banner pass; returns when the player phase is idle"""
    s.run(frames)
    return s.wait_idle()


def tile_dist(a, b):
    return abs(a["x"] - b["x"]) + abs(a["y"] - b["y"])


def pick_party(s, need_unmoved=True):
    for u in s.party():
        if u["hp"] > 0 and u["st"] not in (1, 9, 10) and (not need_unmoved or (not u["moved"] and not u["acted"])):
            return u
    return None


def nearest_enemy(s, u):
    es = s.enemies()
    return min(es, key=lambda e: tile_dist(u, e)) if es else None


def select(s, u):
    """left-click the unit (idle state): must enter the move / attack mode"""
    s.click(u["sx"], u["sy"])
    d = s.cur
    return bs(d) == BS["RANGE"] and d["sel"] == u["id"]


def cancel_right(s):
    s.click(5, 5, "R")  # right click anywhere = cancel one level


def hl_tiles(d, kind=None):
    return [h for h in P(d).get("hl", []) if kind is None or h[2] == kind]


def move_toward(s, u, target):
    """choose the blue tile nearest to `target` (unit dict) and click it; returns the tile or None"""
    blue = hl_tiles(s.cur, 1)
    if not blue:
        return None
    best = min(blue, key=lambda h: abs(h[0] - target["x"]) + abs(h[1] - target["y"]))
    s.click(best[3], best[4])
    return best


def face_click(s, u, facing):
    """in the facing state: click on the side of the unit that means `facing` (0 south, 1 east, 2 west, 3 north)"""
    sx, sy = u["sx"], u["sy"] - 0x30
    off = {0: (-40, 40), 1: (40, 40), 2: (-40, -40), 3: (40, -40)}[facing]
    s.click(sx + off[0], sy + off[1])


def flatten_popup(pop):
    """-> list of (list index, item dict)"""
    out = []
    for li, l in enumerate(pop["lists"]):
        for it in l["items"]:
            out.append((li, it))
    return out


def open_popup(s, x, y):
    s.click(x, y, "R")
    if not P(s.cur).get("pop") and bs(s.cur) == BS["PLAYER"]:
        s.run(6)  # the first click after a modal screen closed is sometimes not seen (see docs/testing/ui-flows.md, known harness quirk)
        s.click(x, y, "R")
    return P(s.cur).get("pop")


def sub_list_of(pop, sub):
    return pop["lists"][sub]["items"]


def click_popup_item(s, item_path):
    """item_path = (main item, [sub item]); clicks the main row then (if given) the sub row. Returns the state."""
    pop = P(s.cur)["pop"]
    main = item_path[0]
    s.click(*center(main["r"]), settle=2)
    if len(item_path) > 1:
        pop = P(s.cur).get("pop")
        sub = item_path[1]
        # the sub list may have re-laid out: find the item again by id
        lst = pop["lists"][main["sub"]]["items"]
        match = [i for i in lst if i["id"] == sub["id"] and i["t"] == sub["t"]]
        s.click(*center(match[0]["r"]), settle=3)
    return s.cur


def img_hash(im, box=None):
    if box:
        im = im.crop(box)
    return hashlib.md5(im.tobytes()).hexdigest()


def pix_diff_frac(a, b, box, tol=24):
    """fraction of pixels in box that differ by more than tol (a, b = PIL RGB images)"""
    import numpy as np
    A = np.asarray(a.crop(box).convert("RGB")).astype(int)
    B = np.asarray(b.crop(box).convert("RGB")).astype(int)
    return float((np.abs(A - B).max(axis=2) > tol).mean())


def walk_pixels(s, u, frames=36):
    """after a walk was committed: screenshot every frame near the walker and count the frames whose picture changed.
    A unit that slides moves (changes pixels) nearly every frame; one that hops a tile every step changes rarely."""
    import numpy as np
    from PIL import Image
    prev = None
    changed = total = 0
    x0, y0 = max(0, u["sx"] - 110), max(0, u["sy"] - 110)
    box = (x0, y0, min(640, x0 + 220), min(480, y0 + 220))
    for _ in range(frames):
        s.run(1)
        if s.cur["p"]["bs"] != BS["ACTING"]:
            break
        im = np.asarray(s.image("_w").crop(box)).astype(int)
        if prev is not None:
            total += 1
            changed += int((np.abs(im - prev).max(axis=2) > 24).sum() > 12)
        prev = im
    return changed, total


def ready_all(s):
    """test hook: give every party unit its turn back (the kit's battle saves load with the units already moved + acted: see
    docs/testing/ui-flows.md "kit saves").  Returns how many units had to be reset."""
    n = 0
    for u in s.party():
        if u["moved"] or u["acted"]:
            n += 1
            s.setu(u["slot"], "moved", 0)
            s.setu(u["slot"], "acted", 0)
    s.run(4)
    return n


def bring_next_to(s, mover, anchor):
    """test hook: put unit `mover` (dict) on a free tile next to `anchor` (dict); returns True when it was placed"""
    for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1), (1, 1), (-1, -1), (2, 0), (0, 2), (-2, 0), (0, -2)):
        tx, ty = anchor["x"] + dx, anchor["y"] + dy
        sx, sy = s.tile_xy(tx, ty)
        if sy != -9999 and not s.unit_at_tile(tx, ty):
            s.setu(mover["slot"], "x", tx)
            s.setu(mover["slot"], "y", ty)
            s.run(3)
            return True
    return False
