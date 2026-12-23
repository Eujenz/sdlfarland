"""Run every scripted human flow (flows.py) headless and print a pass / fail table.

    python tools/uiflow/run_all.py [--flow NAME ...] [--game 1|2] [--build] [--keep] [--out DIR]

Needs build3/farland.exe (--build runs cmake + ninja first).  Failure screenshots: <out>/fail/*.png; per-session logs in
<out>/<session>/ ; machine-readable result: <out>/results.json.  See docs/testing/ui-flows.md."""
import argparse
import json
import os
import shutil
import subprocess
import sys
import time
import traceback
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))


def _have_pil(exe):
    try:
        return subprocess.call([exe, "-I", "-c", "import PIL"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60) == 0
    except Exception:
        return False


def ensure_pil():
    """The flows need Pillow.  With the MSYS2 python first in PATH (no PIL) every flow fails with a cryptic import error:
    look for another interpreter that has it and re-exec under that one, else stop with a clear message."""
    try:
        import PIL  # noqa: F401
        return
    except ImportError:
        pass
    if os.environ.get("UIFLOW_REEXEC"):
        sys.exit("uiflow: Pillow (PIL) is missing in %s; install it with `%s -m pip install pillow`" % (sys.executable, sys.executable))
    cands = []
    for d in os.environ.get("PATH", "").split(os.pathsep):
        for n in ("python.exe", "python3.exe", "python", "python3"):
            f = os.path.join(d, n)
            if d and os.path.isfile(f):
                cands.append(f)
    if shutil.which("py"):
        try:
            o = subprocess.check_output(["py", "-0p"], text=True, timeout=30)
            cands += [l.split()[-1] for l in o.splitlines() if l.strip() and os.path.isfile(l.split()[-1])]
        except Exception:
            pass
    seen = {os.path.normcase(os.path.realpath(sys.executable))}
    for c in cands:
        k = os.path.normcase(os.path.realpath(c))
        if k in seen:
            continue
        seen.add(k)
        if _have_pil(c):
            print("uiflow: no Pillow in %s, re-running under %s" % (sys.executable, c), flush=True)
            env = dict(os.environ, UIFLOW_REEXEC="1")
            sys.exit(subprocess.call([c] + sys.argv, env=env))
    sys.exit("uiflow: Pillow (PIL) not found in %s or any other python on PATH.\n"
             "  Put a Python with Pillow first in PATH or run `python -m pip install pillow`." % sys.executable)


ensure_pil()

from harness import ROOT, Session, Fail, kit_port  # noqa: E402
from monitors import default_monitors, DESC  # noqa: E402
import flows  # noqa: E402
import extra_flows  # noqa: E402
import manual_flows  # noqa: E402
import manual_battle  # noqa: E402
import manual_map  # noqa: E402
import manual_cast  # noqa: E402
import manual_shop  # noqa: E402
import manual_roster  # noqa: E402
import manual_town  # noqa: E402
import manual_boss  # noqa: E402


def build():
    env = dict(os.environ)
    if os.name == "nt":
        env["PATH"] = r"C:\msys64\ucrt64\bin;" + env["PATH"]
    subprocess.check_call(["cmake", "-S", str(ROOT), "-B", str(ROOT / "build3"), "-G", "Ninja"], env=env, cwd=ROOT)
    subprocess.check_call(["ninja", "-C", str(ROOT / "build3")], env=env, cwd=ROOT)


def main():
    try:
        sys.stdout.reconfigure(errors="replace")  # check messages may carry raw Big5 bytes
    except Exception:
        pass
    ap = argparse.ArgumentParser()
    ap.add_argument("--flow", action="append", help="only this flow (repeatable)")
    ap.add_argument("--game", type=int, help="only FS1 (1) or FS2 (2)")
    ap.add_argument("--build", action="store_true")
    ap.add_argument("--keep", action="store_true", help="keep the per-session folders (saves copies, stderr)")
    ap.add_argument("--out", default=str(ROOT / "out" / "uiflow"))
    ap.add_argument("--list", action="store_true")
    a = ap.parse_args()
    all_flows = flows.FLOWS + extra_flows.FLOWS + manual_flows.FLOWS + manual_battle.FLOWS + manual_map.FLOWS + manual_cast.FLOWS + manual_shop.FLOWS + manual_roster.FLOWS + manual_town.FLOWS + manual_boss.FLOWS
    if a.list:
        for n, runs, f in all_flows:
            print(n, runs, "-", (f.__doc__ or "").strip().split("\n")[0])
        return 0
    if a.build:
        build()
    out = Path(a.out)
    if out.exists():
        shutil.rmtree(out, ignore_errors=True)
    (out / "fail").mkdir(parents=True)
    rows = {}  # check id -> {game: [ok, n, msg, shot, where]}
    errors = []
    t0 = time.time()
    for name, runs, fn in all_flows:
        if a.flow and name not in a.flow:
            continue
        for game, slot in runs:
            if a.game and game != a.game:
                continue
            sid = "%s_fs%d_%d" % (name, game, slot)
            sys.stdout.write("  running %-34s " % sid)
            sys.stdout.flush()
            t1 = time.time()
            db = None
            if getattr(fn, "kit_port", False):  # needs the kit's own data copy (FS1 shop: EVENT03 re-pointed to its beginning)
                db = kit_port()
                if db is None:
                    print("skipped %s (no manual_verify/port data copy)" % sid)
                    continue
            try:
                s = Session(game, slot, sid, out, monitors=default_monitors(), data_base=db, env_extra=getattr(fn, "env", None))
            except Exception as e:
                print("START FAILED: %s" % e)
                errors.append((sid, "start: %s" % e))
                continue
            err = None
            try:
                fn(s)
            except Fail as e:
                err = "flow aborted: %s" % e
            except Exception:
                err = "flow crashed: " + traceback.format_exc().strip().split("\n")[-1]
            try:
                s.close()
            except Exception:
                pass
            if err:
                errors.append((sid, err))
                s.results.setdefault("FLOW-ERROR", {"ok": False, "n": 1, "msg": err, "shot": None, "desc": "the flow ran to its end"})
            nf = sum(1 for r in s.results.values() if not r["ok"])
            print("%5.1fs  %3d checks, %d failed%s" % (time.time() - t1, len(s.results), nf, "  [%s]" % err if err else ""))
            for cid, r in s.results.items():
                row = rows.setdefault(cid, {"desc": r["desc"] or DESC.get(cid, ""), "by": {}})
                if r["desc"] and not row["desc"]:
                    row["desc"] = r["desc"]
                g = row["by"].setdefault(game, [True, 0, "", None, "", []])
                g[5] = (g[5] + [m for m in r.get("more", []) if m not in g[5]])[:4]
                g[1] += r["n"]
                if not r["ok"] and g[0]:
                    g[0] = False
                    g[2] = r["msg"]
                    shot = None
                    if r["shot"] and Path(r["shot"]).exists():
                        shot = out / "fail" / ("%s__%s%s" % (cid, sid, Path(r["shot"]).suffix))
                        shutil.copy(r["shot"], shot)
                    g[3] = str(shot) if shot else None
                    g[4] = sid
            if not a.keep:
                shutil.rmtree(out / sid, ignore_errors=True)
    # ---- table
    print()
    w = max([len(c) for c in rows] + [10])
    print("%-*s  %-6s %-6s  %s" % (w, "check", "FS1", "FS2", "what"))
    print("-" * (w + 80))
    nfail = npass = 0
    for cid in sorted(rows):
        r = rows[cid]
        cells = []
        for g in (1, 2):
            v = r["by"].get(g)
            cells.append("n/a" if not v else ("PASS" if v[0] else "FAIL"))
            if v:
                nfail += not v[0]
                npass += v[0]
        print("%-*s  %-6s %-6s  %s" % (w, cid, cells[0], cells[1], r["desc"]))
    print()
    fails = [(cid, g, v) for cid in sorted(rows) for g, v in rows[cid]["by"].items() if not v[0]]
    for cid, g, v in fails:
        print("FAIL %s (FS%d, %s): %s" % (cid, g, v[4], v[2]))
        for m in v[5][1:]:
            print("       also: %s" % m)
        if v[3]:
            print("     screenshot: %s" % v[3])
    print("\n%d check cells passed, %d failed, %d flow errors, %.0fs" % (npass, nfail, len(errors), time.time() - t0))
    json.dump({"rows": {c: {"desc": r["desc"], "by": {str(g): v for g, v in r["by"].items()}} for c, r in rows.items()}, "errors": errors},
              open(out / "results.json", "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    return 1 if (nfail or errors) else 0


if __name__ == "__main__":
    sys.exit(main())
