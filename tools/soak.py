#!/usr/bin/env python3
"""Event soak runner for the Farland Saga SDL2 port (Python 3.12, stdlib only).

For each FS1 event (1..50 and 99) run the engine headless-ish in autoplay until
it finishes, hits the battle start, or hits the time limit; classify the run and
write docs/archive/soak-report.md.  Then run each event for 20 s with screenshots.

Usage:
    python tools/soak.py                 full run (trace runs + shot runs + report)
    python tools/soak.py --report-only   rebuild docs/archive/soak-report.md from existing logs
    python tools/soak.py --events 1,5,99 restrict the event list

Paths are relative to the port root (the parent of tools/).
"""
from __future__ import annotations

import argparse
import collections
import concurrent.futures as cf
import os
import re
import shutil
import subprocess
import sys
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
EXE = Path(os.environ["FARLAND_EXE"]) if os.environ.get("FARLAND_EXE") else ROOT / "build_soak" / "farland.exe"
GAME_DIR = "out/soak_fs"
LOG_DIR = ROOT / "out" / "soak"
REPORT = ROOT / "docs" / "archive" / "soak-report.md"
DATA_DIR = ROOT.parent / "gamedata" / "FS" / "DATA"

EVENTS = list(range(1, 51)) + [99]
PAR = 4
TRACE_TIMEOUT = 400          # process wall-clock limit (s), matches `timeout 400`
TRACE_MAX_MS = 360000
SHOT_MAX_MS = 20000
SHOT_EVERY_MS = 5000
TAIL_LINES = 5

WAIT_NAMES = {0: "none", 1: "time", 2: "fx", 3: "unit", 4: "click", 5: "pan", 6: "frame"}

RE_TRACE = re.compile(r"^\[\s*(\d+)\]\s+([0-9a-fA-F]{4}) op ([0-9a-fA-F]{2}) sub (-?\d+) args (.*)$")
RE_TIMELIMIT = re.compile(r"event (\d+): time limit at pc=(-?\d+) wait=(-?\d+)")
RE_FINISHED = re.compile(r"event (\d+) finished: (.*?) \((\d+) ms\)")
DECODE_MARKS = ("decode error", "missing label", "cannot load")

# --campaign mode: play each FS1 chapter from begin through battle to complete.
CAMP_SRC = Path(os.environ["CAMP_SRC"]) if os.environ.get("CAMP_SRC") else ROOT.parent / "extracted" / "TGL" / "FS"   # pristine game dir, copied per event
CAMP_EVENTS = list(range(1, 51))
CAMP_PAR = int(os.environ.get("CAMP_PAR", "3"))
CAMP_TIMEOUT = int(os.environ.get("CAMP_TIMEOUT", "1500"))          # per-process wall-clock limit (s); runner kills the engine
CAMP_MAX_MS = int(os.environ.get("CAMP_MAX_MS", "1400000"))
CAMP_TAIL = 15
CAMP_TAG = os.environ.get("CAMP_TAG", "")   # private runs: separate game dirs/logs/report
CAMP_LOG_DIR = ROOT / "out" / ("campaign" + CAMP_TAG)
CAMP_REPORT = ROOT / ("docs/archive" if not CAMP_TAG else "out") / f"campaign-report{CAMP_TAG}.md"
CAMP_NO_TRANSITION_OK = {25, 26, 50}   # these end the story arcs and may END without RESET

RE_TRANSITION = re.compile(r"^event (\d+) complete -> event (\d+) begin\s*$")
RE_BATTLE_END = re.compile(r"^battle (won|lost) after (\d+) turns")
RE_STALEMATE = re.compile(r"^autobattle: stalemate after (\d+) turns")


def ev_tag(n: int) -> str:
    return f"{n:02d}"


def run_one(ev: int, args_extra: list[str], log_path: Path, timeout: int, env_trace: bool) -> dict:
    """Run one engine process; stderr goes to log_path.  Returns a result dict."""
    cmd = [str(EXE), GAME_DIR, "--event", str(ev), "--autoplay"] + args_extra
    env = os.environ.copy()
    if env_trace:
        env["FARLAND_TRACE"] = "1"
    else:
        env.pop("FARLAND_TRACE", None)
    t0 = time.monotonic()
    killed = False
    with open(log_path, "w", encoding="utf-8", errors="replace", newline="\n") as f:
        proc = subprocess.Popen(cmd, cwd=str(ROOT), stdout=subprocess.DEVNULL, stderr=f, env=env)
        try:
            rc = proc.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            killed = True
            proc.kill()
            try:
                proc.wait(timeout=10)
            except subprocess.TimeoutExpired:
                pass
            rc = proc.returncode if proc.returncode is not None else -9
    wall = time.monotonic() - t0
    return {"ev": ev, "rc": rc, "killed": killed, "wall": wall, "log": log_path}


def read_log(path: Path) -> str:
    try:
        return path.read_text(encoding="utf-8", errors="replace")
    except FileNotFoundError:
        return ""


def last_trace(text: str) -> dict | None:
    last = None
    for line in text.splitlines():
        m = RE_TRACE.match(line)
        if m:
            last = {
                "ms": int(m.group(1)),
                "offset": int(m.group(2), 16),
                "op": int(m.group(3), 16),
                "sub": int(m.group(4)),
                "args": m.group(5).strip(),
            }
    return last


def classify(res: dict) -> dict:
    text = read_log(res["log"])
    tail = text.splitlines()[-40:]
    lt = last_trace(text)
    out = {
        "ev": res["ev"],
        "rc": res["rc"],
        "killed": res["killed"],
        "wall": res["wall"],
        "last": lt,
        "tail": tail,
        "game_ms": None,
        "timelimit": None,
        "decode_marks": [m for m in DECODE_MARKS if m in text],
        "trace_lines": sum(1 for line in text.splitlines() if RE_TRACE.match(line)),
    }
    fin = RE_FINISHED.search(text)
    if fin:
        out["game_ms"] = int(fin.group(3))
    tl = RE_TIMELIMIT.search(text)
    if tl:
        pc, wait = int(tl.group(2)), int(tl.group(3))
        out["timelimit"] = (pc, wait)

    if "PLAYER_PHASE" in text:
        out["result"] = "ok-battle"
    elif fin and fin.group(2).strip() == "END":
        out["result"] = "ok-end"
    elif out["decode_marks"]:
        out["result"] = "DECODE"
    elif tl or res["killed"]:
        out["result"] = "TIMEOUT"
    elif res["rc"] != 0:
        out["result"] = "CRASH"
    else:
        out["result"] = "OTHER"   # exit 0 but neither pass marker nor time limit
    return out


def context_for(ev: int, offset: int | None, pc: int | None, radius: int = 5) -> str:
    dat = DATA_DIR / f"EVENT{ev_tag(ev)}.DAT"
    if not dat.exists() or offset is None:
        return "(no context: data file or offset unavailable)"
    import subprocess as sp
    tool = ROOT / "tools" / "parse_event.py"
    p = sp.run([sys.executable, str(tool), str(dat), "--text"], capture_output=True, text=True,
               encoding="utf-8", errors="replace", timeout=60)
    lines = p.stdout.splitlines()
    idx = None
    for i, line in enumerate(lines):
        parts = line.split(None, 1)
        if parts and parts[0].isdigit() and int(parts[0]) == offset:
            idx = i
            break
    if idx is None:
        return f"(offset {offset} not found as a command start in parse_event output)"
    lo, hi = max(0, idx - radius), min(len(lines), idx + radius + 1)
    body = "\n".join(("-> " if j == idx else "   ") + lines[j] for j in range(lo, hi))
    return body


def run_trace_phase(events: list[int]) -> list[dict]:
    LOG_DIR.mkdir(parents=True, exist_ok=True)
    results = []
    with cf.ThreadPoolExecutor(max_workers=PAR) as ex:
        futs = {
            ex.submit(run_one, ev, ["--max-ms", str(TRACE_MAX_MS)],
                      LOG_DIR / f"ev{ev_tag(ev)}.log", TRACE_TIMEOUT, True): ev
            for ev in events
        }
        for fut in cf.as_completed(futs):
            r = fut.result()
            c = classify(r)
            results.append(c)
            print(f"ev{ev_tag(r['ev'])}: {c['result']} rc={r['rc']} wall={r['wall']:.0f}s", flush=True)
    return sorted(results, key=lambda d: d["ev"])


def run_shot_phase(events: list[int]) -> None:
    LOG_DIR.mkdir(parents=True, exist_ok=True)
    jobs = []
    for ev in events:
        shot_dir = LOG_DIR / f"shot{ev_tag(ev)}"
        shot_dir.mkdir(parents=True, exist_ok=True)
        jobs.append(ev)
    with cf.ThreadPoolExecutor(max_workers=PAR) as ex:
        futs = [
            ex.submit(run_one, ev, ["--max-ms", str(SHOT_MAX_MS), "--shots",
                                    f"out/soak/shot{ev_tag(ev)}", str(SHOT_EVERY_MS)],
                      LOG_DIR / f"ev{ev_tag(ev)}_shot.log", 120, False)
            for ev in jobs
        ]
        for fut in cf.as_completed(futs):
            r = fut.result()
            print(f"shot ev{ev_tag(r['ev'])}: rc={r['rc']} killed={r['killed']} wall={r['wall']:.0f}s", flush=True)


def shot_count(ev: int) -> int:
    d = LOG_DIR / f"shot{ev_tag(ev)}"
    if not d.exists():
        return 0
    return sum(1 for p in d.glob("*.bmp"))


def write_report(results: list[dict]) -> None:
    REPORT.parent.mkdir(parents=True, exist_ok=True)
    counts: dict[str, int] = {}
    for r in results:
        counts[r["result"]] = counts.get(r["result"], 0) + 1
    warn = [r["ev"] for r in results if r["decode_marks"] and r["result"] in ("ok-battle", "ok-end")]

    L: list[str] = []
    L.append("# Event soak report")
    L.append("")
    L.append(f"Binary: `build_soak/farland.exe`, game dir `out/soak_fs`, command per event: "
             f"`farland.exe out/soak_fs --event N --autoplay --max-ms {TRACE_MAX_MS}` "
             f"with `FARLAND_TRACE=1`, process timeout {TRACE_TIMEOUT} s, {PAR} in parallel.")
    L.append("")
    L.append("Counts: " + ", ".join(f"{k}={v}" for k, v in sorted(counts.items())) + f" (total {len(results)})")
    L.append("")
    if warn:
        L.append("Passing runs that also logged a decode/label/load message: " + ", ".join(f"{e:02d}" for e in warn))
        L.append("")
    L.append("| event | result | wall (s) | game ms | last op (offset, op, sub, args) |")
    L.append("|---|---|---|---|---|")
    for r in results:
        lt = r["last"]
        if lt:
            last = f"`{lt['offset']:04x}` op {lt['op']:02x} sub {lt['sub']} args {lt['args']}"
        else:
            last = "(no trace lines)"
        gm = str(r["game_ms"]) if r["game_ms"] is not None else "-"
        L.append(f"| {ev_tag(r['ev'])} | {r['result']} | {r['wall']:.0f} | {gm} | {last} |")
    L.append("")

    fails = [r for r in results if r["result"] not in ("ok-battle", "ok-end")]
    L.append("## Failing events")
    L.append("")
    if not fails:
        L.append("None.")
    for r in fails:
        L.append(f"### event {ev_tag(r['ev'])}: {r['result']}")
        L.append("")
        L.append(f"- exit code: {r['rc']}, killed by runner: {r['killed']}, wall: {r['wall']:.0f} s")
        if r["timelimit"]:
            pc, wait = r["timelimit"]
            L.append(f"- time limit at pc={pc} wait={wait} ({WAIT_NAMES.get(wait, '?')})")
        if r["decode_marks"]:
            L.append(f"- decode markers in log: {', '.join(r['decode_marks'])}")
        lt = r["last"]
        if lt:
            wn = ""
            L.append(f"- last traced op: offset {lt['offset']:04x} (dec {lt['offset']}), op {lt['op']:02x}, "
                     f"sub {lt['sub']}, args `{lt['args']}`, at {lt['ms']} ms")
            L.append("")
            L.append("Script context around the stuck offset (`parse_event.py --text`, `->` marks the op):")
            L.append("")
            L.append("```")
            L.append(context_for(r["ev"], lt["offset"], r["timelimit"][0] if r["timelimit"] else None))
            L.append("```")
        else:
            L.append("- no trace lines at all; see log tail")
        L.append("")
        L.append("Log tail (last 5 trace lines plus status):")
        L.append("")
        trace_lines = [line for line in r["tail"] if RE_TRACE.match(line)][-TAIL_LINES:]
        other = [line for line in r["tail"] if not RE_TRACE.match(line)][-4:]
        L.append("```")
        for line in trace_lines + other:
            L.append(line)
        L.append("```")
        L.append("")

    L.append("## Screenshots (20 s autoplay, `--shots out/soak/shotNN 5000`)")
    L.append("")
    L.append("| event | shots | dir |")
    L.append("|---|---|---|")
    for r in sorted(results, key=lambda d: d["ev"]):
        L.append(f"| {ev_tag(r['ev'])} | {shot_count(r['ev'])} | `out/soak/shot{ev_tag(r['ev'])}` |")
    L.append("")
    REPORT.write_text("\n".join(L) + "\n", encoding="utf-8")


def load_from_logs(events: list[int]) -> list[dict]:
    """Rebuild results for --report-only from existing trace logs (no wall time info)."""
    out = []
    for ev in events:
        log = LOG_DIR / f"ev{ev_tag(ev)}.log"
        if not log.exists():
            continue
        text = read_log(log)
        m = RE_FINISHED.search(text)
        res = {"ev": ev, "rc": 0 if m else 1, "killed": False, "wall": 0.0, "log": log}
        out.append(classify(res))
    return out


def run_campaign_one(ev: int) -> dict:
    """Play event ev (begin -> battle -> complete) and stop at the chapter transition.

    Each event gets its own copy of the game dir (saves are written into it).  stderr is
    read line by line; the engine is killed as soon as `event N complete -> event N+1 begin`
    appears (PASS).  A runner-side deadline kills it after CAMP_TIMEOUT seconds.
    """
    game_rel = f"out/camp{CAMP_TAG}_fs_{ev}"
    game = ROOT / game_rel
    if game.exists():
        shutil.rmtree(game)
    shutil.copytree(CAMP_SRC, game)
    CAMP_LOG_DIR.mkdir(parents=True, exist_ok=True)
    log_path = CAMP_LOG_DIR / f"ev{ev_tag(ev)}.log"
    cmd = [str(EXE), game_rel, "--event", str(ev), "--autoplay", "--autobattle",
           "--max-ms", str(CAMP_MAX_MS)]
    if os.environ.get("CAMP_TURBO"):
        cmd.insert(2, "--turbo")
    env = os.environ.copy()
    env["FARLAND_DEBUG"] = "1"

    state = {"kill": None}
    info = {"transition": None, "battle": None, "stalemate": None, "dump": [],
            "timelimit": False, "finished": None}
    tail: collections.deque[str] = collections.deque(maxlen=CAMP_TAIL)

    t0 = time.monotonic()
    proc = subprocess.Popen(cmd, cwd=str(ROOT), stdout=subprocess.DEVNULL,
                            stderr=subprocess.PIPE, env=env)

    def on_deadline() -> None:
        if proc.poll() is None:
            state["kill"] = "deadline"
            proc.kill()

    timer = threading.Timer(CAMP_TIMEOUT, on_deadline)
    timer.daemon = True
    timer.start()
    try:
        with open(log_path, "w", encoding="utf-8", errors="replace", newline="\n") as f:
            for raw in proc.stderr:
                line = raw.decode("utf-8", errors="replace").rstrip("\r\n")
                f.write(line + "\n")
                tail.append(line)
                m = RE_TRANSITION.match(line)
                if m and int(m.group(1)) == ev:
                    info["transition"] = line
                    state["kill"] = "transition"
                    proc.kill()
                    break
                m = RE_BATTLE_END.match(line)
                if m:
                    info["battle"] = (m.group(1), int(m.group(2)))
                m = RE_STALEMATE.match(line)
                if m:
                    info["stalemate"] = int(m.group(1))
                elif info["stalemate"] is not None and line.startswith("  "):
                    info["dump"].append(line)
                if RE_TIMELIMIT.search(line):
                    info["timelimit"] = True
                m = RE_FINISHED.search(line)
                if m:
                    info["finished"] = m.group(2).strip()
    finally:
        timer.cancel()
        try:
            proc.wait(timeout=30)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
        proc.stderr.close()
    wall = time.monotonic() - t0
    rc = proc.returncode

    if info["transition"]:
        result = "PASS"
    elif info["stalemate"] is not None:
        result = "STALEMATE"
    elif info["battle"] and info["battle"][0] == "lost":
        result = "LOST"
    elif state["kill"] == "deadline" or info["timelimit"]:
        result = "TIMEOUT"
    elif rc != 0:
        result = "CRASH"
    elif info["finished"] is not None:
        result = "END" if ev in CAMP_NO_TRANSITION_OK else "NO-TRANSITION"
    else:
        result = "OTHER"

    if info["stalemate"] is not None:
        turns = info["stalemate"]
    elif info["battle"]:
        turns = info["battle"][1]
    else:
        turns = None

    shutil.rmtree(game, ignore_errors=True)   # ~195 MB per copy; the log is what we keep
    print(f"ev{ev_tag(ev)}: {result} turns={turns} wall={wall:.0f}s rc={rc}", flush=True)
    return {"ev": ev, "result": result, "turns": turns, "wall": wall, "rc": rc,
            "kill": state["kill"], "battle": info["battle"], "finished": info["finished"],
            "dump": info["dump"], "tail": list(tail), "log": log_path}


def run_campaign(events: list[int]) -> list[dict]:
    results = []
    with cf.ThreadPoolExecutor(max_workers=CAMP_PAR) as ex:
        futs = [ex.submit(run_campaign_one, ev) for ev in events]
        for fut in cf.as_completed(futs):
            results.append(fut.result())
    return sorted(results, key=lambda d: d["ev"])


def write_campaign_report(results: list[dict]) -> None:
    CAMP_REPORT.parent.mkdir(parents=True, exist_ok=True)
    counts: dict[str, int] = {}
    for r in results:
        counts[r["result"]] = counts.get(r["result"], 0) + 1

    def note(r: dict) -> str:
        parts = []
        if r["battle"]:
            parts.append(f"battle {r['battle'][0]}")
        if r["result"] == "END":
            parts.append("ended without RESET (expected for story-arc end)")
        if r["result"] == "NO-TRANSITION":
            parts.append(f"finished `{r['finished']}` without transition")
        if r["kill"] == "deadline":
            parts.append(f"killed by runner after {CAMP_TIMEOUT} s")
        return "; ".join(parts)

    L: list[str] = []
    L.append("# Campaign report (FS1 events 1-50, `--campaign`)")
    L.append("")
    L.append(f"Binary `build_soak/farland.exe`; per event: `farland.exe out/camp_fs_N --event N --autoplay "
             f"--autobattle --max-ms {CAMP_MAX_MS}` with `FARLAND_DEBUG=1`; runner timeout {CAMP_TIMEOUT} s; "
             f"{CAMP_PAR} in parallel. PASS = `event N complete -> event N+1 begin` seen (engine killed there).")
    L.append("")
    L.append("Counts: " + ", ".join(f"{k}={v}" for k, v in sorted(counts.items())) + f" (total {len(results)})")
    L.append("")
    L.append("| N | result | battle turns | duration (s) | notes |")
    L.append("|---|---|---|---|---|")
    for r in results:
        turns = str(r["turns"]) if r["turns"] is not None else "-"
        L.append(f"| {ev_tag(r['ev'])} | {r['result']} | {turns} | {r['wall']:.0f} | {note(r)} |")
    L.append("")
    fails = [r for r in results if r["result"] != "PASS"]
    L.append("## Non-PASS events")
    L.append("")
    if not fails:
        L.append("None.")
        L.append("")
    for r in fails:
        L.append(f"### event {ev_tag(r['ev'])}: {r['result']}")
        L.append("")
        L.append(f"- exit code: {r['rc']}, runner kill: {r['kill'] or 'no'}, duration: {r['wall']:.0f} s")
        L.append(f"- full log: `out/campaign/ev{ev_tag(r['ev'])}.log`")
        if r["dump"]:
            L.append("- remaining units at stalemate:")
            L.append("")
            L.append("```")
            L.extend(r["dump"][:30])
            L.append("```")
        L.append("")
        L.append(f"Log tail (last {CAMP_TAIL} lines):")
        L.append("")
        L.append("```")
        L.extend(r["tail"])
        L.append("```")
        L.append("")
    CAMP_REPORT.write_text("\n".join(L) + "\n", encoding="utf-8")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--report-only", action="store_true")
    ap.add_argument("--campaign", action="store_true",
                    help="play FS1 events 1-50 through battle to the chapter transition")
    ap.add_argument("--events", default="")
    args = ap.parse_args()

    if args.campaign:
        if not EXE.exists():
            print(f"missing {EXE}; build it first", file=sys.stderr)
            return 2
        evs = [int(x) for x in args.events.split(",") if x.strip()] or CAMP_EVENTS
        t0 = time.monotonic()
        results = run_campaign(evs)
        print(f"campaign done in {time.monotonic() - t0:.0f}s", flush=True)
        write_campaign_report(results)
        print(f"wrote {CAMP_REPORT}")
        return 0

    events = [int(x) for x in args.events.split(",") if x.strip()] or EVENTS
    if not EXE.exists():
        print(f"missing {EXE}; build it first", file=sys.stderr)
        return 2

    if args.report_only:
        results = load_from_logs(events)
    else:
        t0 = time.monotonic()
        results = run_trace_phase(events)
        print(f"trace phase done in {time.monotonic() - t0:.0f}s", flush=True)
        t1 = time.monotonic()
        run_shot_phase(events)
        print(f"shot phase done in {time.monotonic() - t1:.0f}s", flush=True)

    write_report(results)
    print(f"wrote {REPORT}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
