"""uiflow harness: drives `farland --turbo --ctl` (src/main.c) like a human: mouse clicks and keys in, state + screenshots out.

One Session = one farland process on a COPY of a kit save (the kit itself is never touched).  Time is virtual (one frame =
16 ms), so every flow is deterministic.  Every frame of every `run()` is recorded and fed to the always-on invariant
monitors (monitors.py); flows add their own explicit checks with Session.check().
"""
import json
import os
import shutil
import subprocess
import sys
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]  # the port repo (or worktree) root
FRAME_MS = 16


def find_up(rel, start=ROOT):
    for p in [start] + list(start.parents):
        if (p / rel).exists():
            return p / rel
    return None


def gamedata(game, base=None):
    env = os.environ.get("FARLAND_GAMEDATA")
    base = Path(base) if base else Path(env) if env else find_up("gamedata/FS/FS.EXE").parents[1]
    return base / ("FS2" if game == 2 else "FS")


def kit_port():
    """the kit's own `port` data copy (manual_verify/port: FS + FS2, EVENT03 re-pointed to its beginning so the FS1 shop is reachable); None without a kit"""
    k = find_up("manual_verify")
    return k / "port" if k and (k / "port" / "FS" / "FS.EXE").exists() else None


def kit_saves(game):
    env = os.environ.get("FARLAND_KIT")
    base = Path(env) if env else find_up("manual_verify")
    return base / "saves" / ("fs2" if game == 2 else "fs1")


def big5(s):
    """text from the trace JSON (raw Big5 bytes as latin-1 code points) -> str"""
    try:
        return s.encode("latin-1").decode("big5", errors="replace")
    except UnicodeEncodeError:
        return s


class Fail(Exception):
    pass


def ucrt_path(path):
    """PATH for farland.exe: the MSYS2 UCRT64 bin dir first (its SDL2 / runtime DLLs), found from UCRT64_BIN, the toolchain on PATH or the
    default MSYS2 location; unchanged when none exists (non-Windows, or a static build)."""
    if os.name != "nt":
        return path
    cands = [os.environ.get("UCRT64_BIN"), os.path.join(os.environ.get("MSYS2_ROOT", "C:\\msys64"), "ucrt64", "bin")]
    g = shutil.which("gcc", path=path)
    if g and "ucrt64" in g.lower():
        cands.append(os.path.dirname(g))
    for c in cands:
        if c and os.path.isdir(c):
            return c + os.pathsep + path
    return path


class Session:
    def __init__(self, game, slot, name, outroot, monitors=None, exe=None, timeout=240, extra_args=(), data_base=None, env_extra=None):
        self.game, self.slot, self.name = game, slot, name
        self.out = Path(outroot) / name
        shutil.rmtree(self.out, ignore_errors=True)
        (self.out / "saves").mkdir(parents=True)
        for f in kit_saves(game).glob("*"):
            if f.is_file():
                shutil.copy(f, self.out / "saves" / f.name)
        exe = exe or os.environ.get("FARLAND_EXE") or (ROOT / "build3" / ("farland.exe" if os.name == "nt" else "farland"))
        env = dict(os.environ, SDL_VIDEODRIVER="offscreen", SDL_AUDIODRIVER="dummy", FARLAND_SAVE_DIR=str((self.out / "saves").resolve()))
        env.pop("FARLAND_UNITS", None)
        env.update(env_extra or {})
        env["PATH"] = ucrt_path(env.get("PATH", ""))
        args = [str(exe), str(gamedata(game, data_base))]
        if game == 2:
            args.append("--fs2")
        args += ["--load", str(slot), "--turbo", "--ctl"] + list(extra_args)
        self.err = open(self.out / "stderr.txt", "w")
        self.p = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self.err, env=env, text=True, bufsize=1,
                                  encoding="utf-8", errors="replace")
        self._dog = threading.Timer(timeout, self.kill)
        self._dog.daemon = True
        self._dog.start()
        self._log = open(self.out / "ctl.log", "w", encoding="utf-8") if os.environ.get("UIFLOW_LOG") else None
        self.monitors = monitors or []
        self.in_run = False
        self.deferred = []  # failed checks of the monitors: their screenshot is taken when the running frame batch is over
        self.frames = []  # every state record seen, in order
        self.cur = None
        self.results = {}  # check id -> dict(ok, msg, shot)
        self.mouse_down = {}
        self.t_frames = 0
        self.mark_idx = 0
        self.shots = []

    # -- process ------------------------------------------------------------------------------------------------
    def kill(self):
        try:
            self.p.kill()
        except Exception:
            pass

    def close(self):
        try:
            self._dog.cancel()
            if self.p.poll() is None:
                self.p.stdin.write("quit\n")
                self.p.stdin.flush()
                self.p.wait(10)
        except Exception:
            self.kill()
        for m in self.monitors:
            m.finish(self)
        self.err.close()

    def _send(self, line):
        if self._log:
            self._log.write(">> " + line + chr(10))
            self._log.flush()
        try:
            self.p.stdin.write(line + "\n")
            self.p.stdin.flush()
        except OSError:
            raise Fail("farland exited (see stderr.txt)")

    def _reply(self):
        while True:
            l = self.p.stdout.readline()
            if not l:
                raise Fail("farland exited (see stderr.txt)")
            if self._log:
                self._log.write(l[:100] + chr(10))
                self._log.flush()
            if l.startswith("@ "):
                return l[2:].strip()

    # -- driving ------------------------------------------------------------------------------------------------
    def run(self, n, quiet=False):
        """advance n frames; records and monitors every frame"""
        self._send("run %d emit" % n)
        self.in_run = True
        while True:
            r = self._reply()
            if r == "done":
                self.in_run = False
                for cid, rr in self.deferred:
                    try:
                        rr["shot"] = str(self.png("FAIL_" + cid.replace("/", "_")))
                    except Exception:
                        pass
                self.deferred = []
                return self.cur
            if r.startswith("{"):
                d = json.loads(r)
                self.cur = d
                self.frames.append(d)
                self.t_frames += 1
                d["_i"] = len(self.frames) - 1
                d["_md"] = dict(self.mouse_down)
                for m in self.monitors:
                    m.feed(self, d)

    def ms(self, ms):
        return self.run(max(1, (ms + FRAME_MS - 1) // FRAME_MS))

    def state(self):
        self._send("state")
        d = json.loads(self._reply())
        return d

    def _ok(self):
        r = self._reply()
        assert r == "ok", r

    def click(self, x, y, btn="L", settle=3):
        self._send("click %s %d %d" % (btn, x, y))
        self._ok()
        return self.run(settle)

    def down(self, x, y, btn="L"):
        self.mouse_down[btn] = True
        self._send("down %s %d %d" % (btn, x, y))
        self._ok()

    def up(self, x, y, btn="L", settle=3):
        self._send("up %s %d %d" % (btn, x, y))
        self._ok()
        self.run(settle)  # the button is still reported down for the frames in which the event is consumed
        self.mouse_down.pop(btn, None)

    def move(self, x, y, settle=2):
        self._send("move %d %d" % (x, y))
        self._ok()
        return self.run(settle)

    def key(self, name, settle=3):
        self._send("key %s" % name)
        self._ok()
        return self.run(settle)

    def textlog(self, on):
        self._send("textlog %d" % (1 if on else 0))
        self._ok()

    def tile_xy(self, tx, ty):
        self._send("tile %d %d" % (tx, ty))
        r = self._reply().split()
        return (int(r[1]), int(r[2]))

    def setu(self, slot, field, value):
        """test hook: set a unit field (hp mp st x y f moved acted loot lootg charged) by slot"""
        self._send("set %d %s %d" % (slot, field, value))
        r = self._reply()
        assert r == "ok", r

    def setcam(self, x, y):
        """test hook: put the view at scroll x, y (clamped by the engine)"""
        self._send("cam %d %d" % (x, y))
        r = self._reply()
        assert r == "ok", r
        self.run(2)

    def shot(self, name):
        p = self.out / (name + ".bmp")
        self._send("shot %s" % str(p).replace("\\", "/"))
        self._ok()
        return p

    def png(self, name):
        """screenshot as PNG (for failure reports) and return the path"""
        p = self.shot(name)
        try:
            from PIL import Image
            q = p.with_suffix(".png")
            Image.open(p).convert("RGB").save(q)
            p.unlink()
            return q
        except Exception:
            return p

    def image(self, name="_tmp"):
        from PIL import Image
        p = self.shot(name)
        im = Image.open(p).convert("RGB")
        im.load()
        return im

    # -- state helpers ------------------------------------------------------------------------------------------
    def units(self, d=None):
        return (d or self.cur).get("units", [])

    def unit(self, uid, d=None):
        for u in self.units(d):
            if u["id"] == uid:
                return u
        return None

    def unit_at_tile(self, x, y, d=None):
        for u in self.units(d):
            if u["x"] == x and u["y"] == y and u["hp"] > 0:
                return u
        return None

    def party(self):
        return [u for u in self.units() if u["md"] == 0 and u["slot"] < 10]

    def enemies(self):
        return [u for u in self.units() if u["md"] not in (0, 7) and u["slot"] >= 10 and u["hp"] > 0]

    def click_unit(self, u, btn="L", settle=3):
        """click on the unit's tile centre (its feet position on screen)"""
        return self.click(u["sx"], u["sy"], btn, settle)

    def wait_until(self, pred, max_frames=900, step=4, what="condition"):
        for _ in range(0, max_frames, step):
            if self.cur and pred(self.cur):
                return self.cur
            self.run(step)
        if self.cur and pred(self.cur):
            return self.cur
        raise Fail("timeout waiting for " + what)

    def wait_idle(self, max_frames=1500, quiet_frames=12, what="idle player phase"):
        """until the player phase is idle (state BS_PLAYER and nothing moving) for a few frames"""
        n = 0
        step = 6
        for _ in range(0, max_frames, step):
            self.run(step)
            d = self.cur
            if d["mode"] == "battle" and d["p"]["bs"] == 1 and d["p"]["dlg"] == 0 and not any(u.get("mv") for u in d["units"])                and "pop" not in d["p"] and d["p"]["uis"] < 0:
                n += step
                if n >= quiet_frames:
                    return d
            else:
                n = 0
        raise Fail("timeout waiting for " + what)

    # -- checks -------------------------------------------------------------------------------------------------
    def check(self, cid, ok, msg="", desc=None):
        """record a check; the first failure of an id keeps a screenshot and the message"""
        r = self.results.setdefault(cid, {"ok": True, "n": 0, "msg": "", "shot": None, "desc": desc or ""})
        r["n"] += 1
        if desc and not r["desc"]:
            r["desc"] = desc
        if not ok and len(r.setdefault("more", [])) < 4 and msg not in r["more"]:
            r["more"].append(msg)
        if not ok and r["ok"]:
            r["ok"] = False
            r["msg"] = msg
            if self.in_run:
                self.deferred.append((cid, r))
            else:
                try:
                    r["shot"] = str(self.png("FAIL_" + cid.replace("/", "_")))
                except Exception:
                    r["shot"] = None
        return ok

    def note_pass(self, cid, desc=None):
        self.check(cid, True, desc=desc)
