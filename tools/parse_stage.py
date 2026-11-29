#!/usr/bin/env python3
"""Farland Saga STAGEnnn.DAT parser / dumper (Python 3.12, stdlib only).

Usage:
    python parse_stage.py FILE [--json | --text]       dump one file (default --text)
    python parse_stage.py --selftest PATH [PATH ...]   parse every STAGE*.DAT under PATH(s), print summary

File layout (details: docs/formats/stage.md): NO header; the file is an array of fixed 28-byte
little-endian records, count = filesize / 28.  Record = 14 x u16:

    word  field     meaning
    0     unit_id   script unit id (1-9 party slots, 10 anonymous enemy, 11+ named; ids are what event scripts use)
    1     race      index into RACE.DAT (race 69 = treasure chest in FS1)
    2     level     unit level
    3     side      team 0..3 (party = 2 or 1 depending on stage; engine: +6 side/team, 4 = special)
    4-5   x         i32 tile x
    6-7   y         i32 tile y
    8     state     runtime +0x10 (0 normal; observed 0,1,9,10)
    9     mode      runtime +0x12 (exe: 0 = copy stats from race, 7 = skip; data also shows 2,3,4,6 on enemies)
    10    equip0    ITEM index (weapon)
    11    equip1    ITEM index (armour)
    12    equip2    ITEM index (accessory; chest = contents)
    13    equip3    accessory 2 per exe; but data holds values up to 3280 (looks like gold) - unresolved
"""
from __future__ import annotations

import json
import struct
import sys
from pathlib import Path

REC = 28
FIELDS = ("unit_id", "race", "level", "side", "x", "y", "state", "mode", "equip0", "equip1", "equip2", "equip3")


def parse(d: bytes) -> dict:
    if len(d) % REC:
        raise ValueError(f"size {len(d)} is not a multiple of {REC}")
    recs = []
    for i in range(0, len(d), REC):
        w = struct.unpack_from("<14H", d, i)
        # x and y are 32-bit (high words are always 0 in the shipped data)
        x = w[4] | (w[5] << 16)
        y = w[6] | (w[7] << 16)
        recs.append({
            "index": i // REC,
            "unit_id": w[0], "race": w[1], "level": w[2], "side": w[3],
            "x": x, "y": y, "state": w[8], "mode": w[9],
            "equip0": w[10], "equip1": w[11], "equip2": w[12], "equip3": w[13],
        })
    return {"size": len(d), "count": len(recs), "records": recs}


def to_text(res: dict) -> str:
    out = ["idx unit race  lvl side   x    y state mode eq0 eq1 eq2 eq3"]
    for r in res["records"]:
        out.append(f"{r['index']:3d} {r['unit_id']:4d} {r['race']:4d} {r['level']:4d} {r['side']:3d} {r['x']:4d} {r['y']:4d} "
                   f"{r['state']:5d} {r['mode']:4d} {r['equip0']:3d} {r['equip1']:3d} {r['equip2']:3d} {r['equip3']:4d}")
    return "\n".join(out)


def find_stage_files(paths):
    for s in paths:
        p = Path(s)
        if p.is_file():
            yield p
        else:
            for f in sorted(p.rglob("*")):
                if f.is_file() and f.name.upper().startswith("STAGE") and f.suffix.upper() == ".DAT":
                    yield f


def selftest(paths) -> int:
    ok, fails, nrec = 0, [], 0
    for f in find_stage_files(paths):
        try:
            res = parse(f.read_bytes())
            ok += 1
            nrec += res["count"]
        except Exception as e:  # noqa: BLE001
            fails.append((str(f), repr(e)))
    print(f"parsed OK: {ok} files, {nrec} records; failed: {len(fails)}")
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
        return selftest(argv[2:])
    res = parse(Path(argv[1]).read_bytes())
    print(json.dumps(res, indent=1) if "--json" in argv else to_text(res))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
