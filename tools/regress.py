#!/usr/bin/env python3
"""One-command regression for the Farland Saga port.

    python tools/regress.py --smoke        first battle of every start event (minutes -> seconds)
    python tools/regress.py --full         the old soak: FS1 events 1-50 (30 min virtual each) + FS2 start events 0-17 (60 min)
    python tools/regress.py --verify-nodraw [--events 1,5,9]   prove --nodraw changes nothing (trace + log hashes)

Every run is one farland.exe process: `--turbo --nodraw --ro-data --autoplay --autobattle` on the pristine extracted/ data
(opened read-only; saves go to a per-run temp dir), all CPU cores in parallel.  Results (battle won/lost sequence with turn
counts, stalemates, end status, crash/timeout) go to out/regress/last.json; the previous last.json is kept as prev.json and
the table ends with a diff against it.  The data dir is fingerprinted (size+mtime of every file) before and after, and the
run FAILS if anything in it changed.

--legacy-copy reproduces the old way (full data copy per run, no --nodraw/--ro-data) for timing the baseline."""
import argparse
import concurrent.futures as cf
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
OUT = os.path.join(ROOT, "out", "regress")

FS1_EVENTS = list(range(1, 51))
FS2_EVENTS = list(range(0, 18))
# FS2 events with SYS 8 confirm boxes, run a second time with every box answered No the first time it opens (V36: the
# autoplay otherwise always answers yes, so the "no" branches would never run)
FS2_NO_EVENTS = [1, 2, 3, 13]


def find_data():
    env = os.environ.get("FARLAND_DATA")
    if env:
        return env
    sys.path.insert(0, HERE)
    import fsroot
    return os.path.join(fsroot.base(), "extracted", "TGL")


def find_exe(arg):
    if arg:
        return os.path.abspath(arg)
    for c in ("build/farland.exe", "build/farland"):
        p = os.path.join(ROOT, c)
        if os.path.exists(p):
            return p
    sys.exit("no build/farland.exe; build first")


def fingerprint(path):
    fp = {}
    for dp, _, fns in os.walk(path):
        for fn in fns:
            p = os.path.join(dp, fn)
            st = os.stat(p)
            fp[os.path.relpath(p, path)] = (st.st_size, st.st_mtime_ns)
    return fp


def build_cmd(exe, game, n, tier, a, datadir, trace=None, nodraw=True, ro=True):
    cmd = [exe, datadir]
    if game == "fs2":
        cmd.append("--fs2")
    cmd += ["--event", str(n), "--autoplay", "--autobattle", "--turbo"]
    if nodraw:
        cmd.append("--nodraw")
    if ro:
        cmd.append("--ro-data")
    if tier == "smoke":
        cmd += ["--max-battles", "1", "--max-ms", str(a.smoke_ms)]
    else:
        cmd += ["--max-ms", str(1800000 if game == "fs1" else 3600000)]
    if trace:
        cmd += ["--trace", trace]
    return cmd


BATTLE_RE = re.compile(r"^battle (won|lost) after (\d+) turns", re.M)


def parse(log):
    battles = [(m.group(1)[0].upper(), int(m.group(2))) for m in BATTLE_RE.finditer(log)]
    res = {
        "won": sum(1 for b in battles if b[0] == "W"),
        "lost": sum(1 for b in battles if b[0] == "L"),
        "stall": log.count("stalemate"),
        "seq": " ".join("%s%d" % b for b in battles),
    }
    m = re.findall(r"^event (\d+) finished: ([A-Za-z_ ]+)", log, re.M)
    end = "none"
    if m:
        end = "finished:" + m[-1][1].strip()
    elif "max-battles" in log:
        end = "max-battles"
    elif re.search(r"time limit at pc", log):
        end = "time-limit"
    res["end"] = end
    # digest of the full outcome stream: battle results and event completions (no timing noise)
    keep = [l for l in log.splitlines() if l.startswith(("battle won", "battle lost", "event ")) and "ms)" not in l]
    res["digest"] = hashlib.sha1("\n".join(keep).encode()).hexdigest()[:12]
    return res


def run_one(job, a, exe, data):
    game, n = job["game"], job["n"]
    tag = job.get("name") or "%s_%02d" % (game, n)
    tmp = os.path.join(OUT, "tmp" + a.tag, tag)
    logp = os.path.join(OUT, "logs" + a.tag, tag + ".log")
    env = dict(os.environ, SDL_VIDEODRIVER="offscreen", FARLAND_DEBUG="1")
    env.update(job.get("env", {}))
    src = os.path.join(data, "FS" if game == "fs1" else "FS2")
    shutil.rmtree(tmp, ignore_errors=True)
    os.makedirs(tmp, exist_ok=True)
    legacy = a.legacy_copy
    if legacy:
        datadir = os.path.join(tmp, "data")
        shutil.copytree(src, datadir)
        cmd = build_cmd(exe, game, n, job["tier"], a, datadir, nodraw=False, ro=False)
    else:
        datadir = src
        env["FARLAND_SAVE_DIR"] = tmp
        cmd = build_cmd(exe, game, n, job["tier"], a, datadir, trace=job.get("trace"), nodraw=not a.draw)
    if job.get("trace") and legacy:
        cmd += ["--trace", job["trace"]]
    if job.get("force_draw"):
        cmd = [c for c in cmd if c != "--nodraw"]
    to = a.timeout or (a.smoke_timeout if job["tier"] == "smoke" else (900 if game == "fs1" else 1500))
    t0 = time.time()
    rc, tmo = None, False
    with open(logp, "wb") as lf:
        try:
            p = subprocess.run(cmd, stdout=lf, stderr=subprocess.STDOUT, env=env, timeout=to, stdin=subprocess.DEVNULL)
            rc = p.returncode
        except subprocess.TimeoutExpired:
            tmo = True
    wall = time.time() - t0
    log = open(logp, "rb").read().decode("utf-8", "replace")
    r = parse(log)
    r["rc"] = rc
    r["wall"] = round(wall, 2)
    if tmo:
        r["status"] = "TIMEOUT"
    elif rc != 0:
        r["status"] = "CRASH(rc=%s)" % rc
    else:
        r["status"] = "ok"
    shutil.rmtree(tmp, ignore_errors=True)
    return tag, r


def verdict(r):
    if r["status"] != "ok":
        return r["status"]
    if r["stall"]:
        return "STALL"
    if r["lost"]:
        return "LOST"
    return "ok"


def main():
    ap = argparse.ArgumentParser()
    g = ap.add_mutually_exclusive_group()
    g.add_argument("--smoke", action="store_true")
    g.add_argument("--full", action="store_true")
    g.add_argument("--verify-nodraw", action="store_true")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    ap.add_argument("--exe")
    ap.add_argument("--events", help="comma list, e.g. fs1:3,fs2:5 (default: all)")
    ap.add_argument("--timeout", type=int, default=0, help="per-run wall-clock timeout (s)")
    ap.add_argument("--smoke-ms", type=int, default=900000, help="virtual-time cap per smoke run")
    ap.add_argument("--smoke-timeout", type=int, default=300)
    ap.add_argument("--legacy-copy", action="store_true", help="old way: full data copy per run, no nodraw (baseline timing)")
    ap.add_argument("--vfull", action="store_true", help="with --verify-nodraw: compare full-length runs (slow: the rendering side takes minutes)")
    ap.add_argument("--draw", action="store_true", help="keep rendering on (debug)")
    ap.add_argument("--no-save", action="store_true", help="do not touch last.json/prev.json")
    ap.add_argument("--tag", default="", help="suffix for the result tier name (e.g. when timing variants)")
    a = ap.parse_args()
    tier = "smoke" if a.smoke else "full"
    if not (a.smoke or a.full or a.verify_nodraw):
        tier = "smoke"
        print("(no tier given: --smoke)")
    exe = find_exe(a.exe)
    data = find_data()
    os.makedirs(os.path.join(OUT, "logs" + a.tag), exist_ok=True)
    os.makedirs(os.path.join(OUT, "tmp" + a.tag), exist_ok=True)

    only = set(a.events.split(",")) if a.events else None
    jobs = []
    for game, n in [("fs1", n) for n in FS1_EVENTS] + [("fs2", n) for n in FS2_EVENTS]:
        if only and ("%s:%d" % (game, n)) not in only and str(n) not in only:
            continue
        jobs.append({"game": game, "n": n, "tier": tier})
    for n in FS2_NO_EVENTS:
        if only and ("fs2no:%d" % n) not in only:
            continue
        jobs.append({"game": "fs2", "n": n, "tier": tier, "name": "fs2no_%02d" % n, "env": {"FS2_TEST_ANSWER_NO": "first"}})

    if a.verify_nodraw:
        return verify_nodraw(a, exe, data, jobs)

    fp0 = fingerprint(data) if not a.legacy_copy else None
    t0 = time.time()
    results = {}
    with cf.ThreadPoolExecutor(max_workers=a.jobs) as ex:
        futs = [ex.submit(run_one, j, a, exe, data) for j in jobs]
        for f in cf.as_completed(futs):
            tag, r = f.result()
            results[tag] = r
            print("  %-7s %-14s won=%d lost=%d %s  %.1fs" % (tag, r["status"], r["won"], r["lost"], r["end"], r["wall"]), flush=True)
    wall = time.time() - t0
    data_ok = True
    if fp0 is not None:
        data_ok = fingerprint(data) == fp0
    shutil.rmtree(os.path.join(OUT, "tmp" + a.tag), ignore_errors=True)

    print("\n%-7s %-14s %3s %4s %5s  %-22s %s" % ("run", "status", "won", "lost", "stall", "end", "battles (W/L+turns)"))
    for tag in sorted(results):
        r = results[tag]
        print("%-7s %-14s %3d %4d %5d  %-22s %s" % (tag, verdict(r), r["won"], r["lost"], r["stall"], r["end"], r["seq"]))
    bad = [t for t, r in results.items() if verdict(r) != "ok"]
    cpu = sum(r["wall"] for r in results.values())
    print("\n%s tier: %d runs, wall %.1fs (sum of run times %.0fs, %d jobs)%s; not-ok: %d (%s)" % (
        tier, len(results), wall, cpu, a.jobs, " [legacy-copy]" if a.legacy_copy else "", len(bad), " ".join(sorted(bad))))
    if not data_ok:
        print("FAIL: the data directory was modified during the run!")

    key = tier + a.tag
    rec = {"tier": key, "wall": round(wall, 1), "jobs": a.jobs, "when": time.strftime("%Y-%m-%d %H:%M:%S"), "runs": results}
    lastp = os.path.join(OUT, "last.json")
    prevp = os.path.join(OUT, "prev.json")
    allres = {}
    if os.path.exists(lastp):
        try:
            allres = json.load(open(lastp))
        except Exception:
            allres = {}
    old = allres.get(key)
    if old:
        diff(old, rec)
    else:
        print("(no previous %s result to diff against)" % key)
    if not a.no_save:
        if os.path.exists(lastp):
            shutil.copyfile(lastp, prevp)
        allres[key] = rec
        json.dump(allres, open(lastp, "w"), indent=1, sort_keys=True)
    return 1 if (bad or not data_ok) else 0


def diff(old, new):
    print("\ndiff vs previous run (%s, wall %.1fs):" % (old["when"], old["wall"]))
    n = 0
    for tag in sorted(set(old["runs"]) | set(new["runs"])):
        o, c = old["runs"].get(tag), new["runs"].get(tag)
        if o is None or c is None:
            print("  %s: %s" % (tag, "new run" if o is None else "not run now"))
            n += 1
            continue
        ch = []
        for k in ("status", "won", "lost", "stall", "end", "seq", "digest"):
            if o.get(k) != c.get(k):
                ch.append("%s %s -> %s" % (k, o.get(k), c.get(k)))
        if ch:
            n += 1
            print("  %s: %s" % (tag, "; ".join(ch)))
    print("  %s" % ("no differences" if n == 0 else "%d run(s) differ" % n))


def verify_nodraw(a, exe, data, jobs):
    """Run each job twice with --trace: normal rendering vs --nodraw.  The state trace (every frame) and the
    outcome log must be byte-identical."""
    print("verify-nodraw: %d events, rendering vs --nodraw, trace + log compared" % len(jobs))
    bad = 0

    def one(j):
        outs = {}
        for mode in ("draw", "nodraw"):
            tr = os.path.join(OUT, "logs" + a.tag, "vfy_%s_%02d_%s.trace" % (j["game"], j["n"], mode))
            jj = dict(j, trace=tr, force_draw=(mode == "draw"), tag=mode)
            jj["tier"] = "full" if a.vfull else "smoke"
            tag, r = run_one(jj, a, exe, data)
            h = hashlib.sha1(open(tr, "rb").read()).hexdigest()[:12]
            os.remove(tr)
            outs[mode] = (r, h)
        return j, outs

    with cf.ThreadPoolExecutor(max_workers=a.jobs) as ex:
        for j, outs in ex.map(one, jobs):
            (rd, hd), (rn, hn) = outs["draw"], outs["nodraw"]
            same = hd == hn and rd["digest"] == rn["digest"] and rd["seq"] == rn["seq"]
            bad += not same
            print("  %s_%02d trace %s/%s outcomes %s/%s  draw %.1fs nodraw %.1fs  %s" % (
                j["game"], j["n"], hd, hn, rd["seq"] or "-", rn["seq"] or "-", rd["wall"], rn["wall"], "IDENTICAL" if same else "DIFFERENT"))
    print("verify-nodraw: %s" % ("all identical" if not bad else "%d DIFFER" % bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
