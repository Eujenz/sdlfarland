#!/usr/bin/env python3
"""Farland Saga EVENT*.DAT parser / dumper (Python 3.12, stdlib only).

Usage:
    python parse_event.py FILE [--json | --text]      dump one file (default --text)
    python parse_event.py --selftest PATH [PATH ...]  parse every EVENT*.DAT under PATH(s), print a
                                                      summary + anomalies, exit 1 on any failure
    python parse_event.py --stats PATH [PATH ...]     same, plus opcode frequency table

Format summary (details: docs/formats/event.md):
    header : repeated  <label ASCII>\\0 <u32 absolute file offset>  until the first label's offset is reached
    body   : stream of commands  0xFF <opcode> <args...>;  opcode 0xFF = END (bytes 'ff ff')
    number : 1 byte (0x00..0x7F literal; 0x81..0xFF = signed byte, so 0xFF = -1) or 0x80 + int32 LE
    string : NUL-terminated bytes (Big5 with some Shift-JIS contamination)
"""
from __future__ import annotations

import json
import struct
import sys
from collections import Counter
from pathlib import Path

# opcode -> (mnemonic, argument shape).  Mnemonics are OUR names; confidence per opcode is in event.md.
# shape tokens: N number, S string, '?' optional (see parse_cmd), 'sub' = SYS sub-opcode
OPS: dict[int, tuple[str, str]] = {
    0x00: ("SYS", "sub"),
    0x01: ("WAIT", "N"),
    0x02: ("FADE_IN", "N"),
    0x03: ("FADE_OUT", "N"),
    0x04: ("FACE_TOP", "N S?"),
    0x05: ("FACE_BOTTOM", "N S?"),
    0x06: ("SAY", "S"),
    0x07: ("SET_VARIANT", "N S?"),
    0x08: ("ANIM", "N S N"),
    0x09: ("WAIT_FX", ""),
    0x0A: ("LOAD_MAP", "N"),
    0x0B: ("LOAD_UNITS", "N"),
    0x0C: ("SCROLL_TILE", "N N"),
    0x0D: ("SCROLL_UNIT", "N"),
    0x0E: ("BGM", "N"),
    0x0F: ("BGM_FADE", "N N"),
    0x10: ("WAVE", "S"),
    0x11: ("WAIT_UNIT", "N"),
    0x12: ("CAM_PAN", "N N N N N"),
    0x13: ("SPAWN_SPRITE", "S N N N"),
    0x14: ("PLACE_UNIT", "N N N"),
    0x15: ("REMOVE", "N"),
    0x16: ("OP16", "N N"),
    0x17: ("OP17", "N N"),
    0x18: ("HOURGLASS", "N"),
    0x19: ("PATH", "N S S"),
    0x1A: ("NOP", "N"),
    0x1B: ("BGM_STOP", ""),
    0x1C: ("TELEPORT", "N N N"),
    0x1D: ("PLAYER_PHASE", ""),
    0x1E: ("RESET", ""),
    0x1F: ("SET_SIDE", "N N"),
    0x20: ("GOTO", "S"),
    0x21: ("RELOAD_SPRITE", "N"),
    0x22: ("WAIT_PAN", ""),
    0x23: ("CLEAR_SCENE", ""),
    0x24: ("END_24", ""),
    0x25: ("COPY_POS", "N N"),
    0x26: ("SPR_OFFSET", "N N N"),
    0x27: ("IF_EQ_GOTO", "N S"),
    0x28: ("IF_LT_GOTO", "N S"),
    0x29: ("VAR_SET", "N N | S N"),
    0x2A: ("VAR_ADD", "N N | S N"),
    0x2C: ("VAR_CMP", "N N | S N"),
    0x2B: ("VAR_SUB", "N S | S N"),
    0x2D: ("VARS_CLEAR", ""),
    0x2E: ("CALL", "S"),
    0x2F: ("RETURN", ""),
    0x30: ("FIELD_UI", ""),
    0x31: ("PARTY_SELECT", "N*"),
    0x32: ("PICTURE", "S N"),
    0x33: ("PICTURE_END", ""),
    0x34: ("STAFF_ROLL", "N"),
    0x35: ("AUTOSAVE", ""),
    0x36: ("OP36", ""),
    0x37: ("FS2_37", "N N"),
    0x3A: ("FS2_3A", "N N"),
    0x3B: ("FS2_TITLE", "T N"),
    0x3C: ("FS2_3C", "N S"),
    0x3D: ("FS2_SPEAKER", "T"),
    0x3E: ("FS2_OBJECTIVE", "T"),
    0x3F: ("FS2_3F", "N"),
    0xFF: ("END", ""),
}
# ops whose string argument is display text (Big5/SJIS) instead of an ASCII identifier
TEXT_OPS = {0x06, 0x3B, 0x3D, 0x3E}
VALID_OPS = set(OPS)
# SYS (op 00) sub-opcodes whose argument list holds a string
SYS_STR = {0x08: "S", 0x33: "S", 0x1A: "NS"}


class Reader:
    def __init__(self, d: bytes, p: int = 0):
        self.d = d
        self.p = p

    def num(self) -> int:
        d, p = self.d, self.p
        b = d[p]
        if b == 0x80:
            self.p = p + 5
            return struct.unpack_from("<i", d, p + 1)[0]
        self.p = p + 1
        return b if b < 0x80 else b - 256

    def cstr(self) -> bytes:
        e = self.d.index(0, self.p)
        s = self.d[self.p:e]
        self.p = e + 1
        return s

    def boundary(self, q: int | None = None) -> int:
        """Offset of the next 0xFF that starts a command (end of a variable-length argument run)."""
        d = self.d
        n = len(d)
        q = self.p if q is None else q
        while q < n:
            if d[q] == 0xFF:
                if q + 1 >= n:
                    return q
                nx = d[q + 1]
                if nx != 0xFF:
                    if nx in VALID_OPS:
                        return q
                else:  # 'ff ff': either (-1 argument)(next command) or the END command
                    if q + 2 < n and d[q + 2] != 0xFF and d[q + 2] in VALID_OPS:
                        q += 1
                        continue
                    if q + 3 < n and d[q + 2] == 0xFF and d[q + 3] in VALID_OPS:
                        return q  # END then next block
                    if q + 2 >= n or (q + 2 < n and d[q + 2] == 0xFF and q + 3 >= n):
                        return q
                    q += 1
                    continue
            q += 1
        return n


def decode_text(b: bytes) -> str:
    """Big5 (cp950) with per-character Shift-JIS fallback (the shipped data mixes both)."""
    out = []
    i, n = 0, len(b)
    while i < n:
        c = b[i]
        if c < 0x80:
            out.append(chr(c))
            i += 1
            continue
        if i + 1 < n:
            pair = b[i:i + 2]
            for enc in ("cp950", "cp932"):
                try:
                    out.append(pair.decode(enc))
                    i += 2
                    break
                except UnicodeDecodeError:
                    continue
            else:
                out.append("\\x%02x" % c)
                i += 1
        else:
            out.append("\\x%02x" % c)
            i += 1
    return "".join(out)


def parse_header(d: bytes) -> list[tuple[str, int]]:
    p = 0
    ent: list[tuple[str, int]] = []
    while True:
        e = d.index(b"\0", p)
        name = d[p:e].decode("ascii")
        (off,) = struct.unpack_from("<I", d, e + 1)
        ent.append((name, off))
        p = e + 5
        if p >= ent[0][1]:
            break
    if p != ent[0][1]:
        raise ValueError("header does not end exactly at the first label offset")
    return ent


def S(b: bytes, text: bool) -> dict:
    return {"s": decode_text(b) if text else b.decode("latin-1")}


def parse_cmd(r: Reader) -> dict:
    d = r.d
    start = r.p
    if d[start] != 0xFF:  # stray bytes (data defect): resync on next 'ff <valid op>'
        q = start
        while q < len(d) - 1 and not (d[q] == 0xFF and d[q + 1] in VALID_OPS):
            q += 1
        if q >= len(d) - 1:
            q = len(d)
        r.p = q
        return {"off": start, "op": None, "name": "GARBAGE", "raw": d[start:q].hex()}
    op = d[start + 1]
    r.p = start + 2
    if op not in OPS:
        q = r.boundary()
        raw = d[r.p:q]
        r.p = q
        return {"off": start, "op": op, "name": "UNKNOWN", "raw": raw.hex()}
    name, shape = OPS[op]
    args: list = []

    if op == 0x00:
        sub = r.num()
        args.append(sub)
        q = r.boundary()
        kind = SYS_STR.get(sub)
        try:
            if kind and r.p < q:
                if kind == "NS":
                    args.append(r.num())
                z = d.find(0, r.p, q + 1)
                end = z if z != -1 else q
                args.append(S(d[r.p:end], True))
                r.p = min(end + 1, q) if z != -1 else q
            while r.p < q:
                args.append(r.num())
        except (IndexError, struct.error):
            args.append({"raw": d[r.p:q].hex()})
        r.p = q
    elif op == 0x31:
        q = r.boundary()
        while r.p < q:
            args.append(r.num())
        r.p = q
    elif op in (0x29, 0x2A, 0x2B, 0x2C):
        if 0x41 <= d[r.p] < 0x7F and d[r.p + 1] == 0:  # string form: 'a' NUL N
            args.append(S(r.cstr(), False))
            args.append(r.num())
        else:
            args.append(r.num())
            args.append(r.num())
    else:
        for tok in shape.split():
            opt = tok.endswith("?")
            t = tok.rstrip("?")
            if t == "N":
                args.append(r.num())
            elif t in ("S", "T"):
                if opt and args and args[0] == 0:
                    continue
                args.append(S(r.cstr(), op in TEXT_OPS))
    while args and args[-1] is None:
        args.pop()
    return {"off": start, "op": op, "name": name, "args": args}


def parse(d: bytes) -> dict:
    ent = parse_header(d)
    r = Reader(d, ent[0][1])
    cmds = []
    while r.p < len(d):
        cmds.append(parse_cmd(r))
    offs = {c["off"]: i for i, c in enumerate(cmds)}
    labels = [{"name": n, "offset": o, "cmd_index": offs.get(o), "on_boundary": o in offs} for n, o in ent]
    return {"size": len(d), "body_start": ent[0][1], "labels": labels, "commands": cmds}


def fmt_arg(a) -> str:
    if isinstance(a, dict):
        return json.dumps(a["s"], ensure_ascii=False) if "s" in a else str(a)
    return str(a)


def to_text(res: dict) -> str:
    byoff: dict[int, list[str]] = {}
    for lb in res["labels"]:
        byoff.setdefault(lb["offset"], []).append(lb["name"])
    out = []
    for lb in res["labels"]:
        if not lb["on_boundary"]:
            out.append(f"; WARNING label {lb['name']} -> {lb['offset']} is not on a command boundary")
    for c in res["commands"]:
        for n in byoff.get(c["off"], []):
            out.append(f"{n}:")
        if c["name"] in ("GARBAGE", "UNKNOWN"):
            out.append(f"  {c['off']:5d}  {c['name']} op={c['op']} raw={c['raw']}")
        else:
            out.append(f"  {c['off']:5d}  {c['op']:02X} {c['name']:<11} " + " ".join(fmt_arg(a) for a in c["args"]))
    return "\n".join(out)


def find_event_files(paths):
    for s in paths:
        p = Path(s)
        if p.is_file():
            yield p
        else:
            for f in sorted(p.rglob("*")):
                if f.is_file() and f.name.upper().startswith("EVENT") and f.suffix.upper() == ".DAT":
                    yield f


def selftest(paths, show_stats: bool) -> int:
    ok = skipped = 0
    fails, anomalies = [], []
    cnt: Counter = Counter()
    subs: Counter = Counter()
    for f in find_event_files(paths):
        d = f.read_bytes()
        try:
            res = parse(d)
        except Exception as e:  # noqa: BLE001
            fails.append((str(f), repr(e)))
            continue
        ok += 1
        if not d.startswith(b"begin"):
            print(f"note: {f.name} first label is {res['labels'][0]['name']!r}, not 'begin'")
        for c in res["commands"]:
            cnt[c["name"]] += 1
            if c["name"] == "SYS":
                subs[c["args"][0]] += 1
            if c["name"] in ("GARBAGE", "UNKNOWN"):
                anomalies.append((f.name, c["off"], c["name"], c["raw"][:40]))
        for lb in res["labels"]:
            if not lb["on_boundary"]:
                anomalies.append((f.name, lb["offset"], "LABEL_OFF_BOUNDARY", lb["name"]))
    if show_stats:
        print("opcode frequency:")
        for k, v in cnt.most_common():
            print(f"  {k:<12}{v}")
        print("SYS sub-opcode frequency:")
        for k, v in sorted(subs.items()):
            print(f"  {k:02X}  {v}")
    print(f"parsed OK: {ok}   skipped (non-script): {skipped}   failed: {len(fails)}")
    for a in anomalies:
        print("anomaly:", a)
    for fl in fails:
        print("FAIL:", fl)
    return 1 if fails else 0


def main(argv) -> int:
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    if len(argv) < 2:
        print(__doc__)
        return 2
    if argv[1] == "--selftest":
        return selftest(argv[2:], False)
    if argv[1] == "--stats":
        return selftest(argv[2:], True)
    res = parse(Path(argv[1]).read_bytes())
    print(json.dumps(res, ensure_ascii=False, indent=1) if "--json" in argv else to_text(res))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
