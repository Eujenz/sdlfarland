#!/usr/bin/env python3
"""Dump Farland Saga (FS, FS2) data tables as readable text.

Read-only. Python 3.12 standard library only.

Usage:
    python tools/dump_tables.py                 # both games, all tables
    python tools/dump_tables.py --game FS2      # one game
    python tools/dump_tables.py --table ITEM    # one table (ITEM, MAGIC, RACE, GRPLIST, SAMPLE)
    python tools/dump_tables.py --stats         # per-offset value statistics instead of rows
    python tools/dump_tables.py --raw           # also print the hex of every record

The gamedata root defaults to <port>/../gamedata; override with --root.

Confidence tags used in the field tables (see docs/formats/tables.md):
    confirmed - directly supported by file contents (e.g. ASCII IDs that match sprite file names)
    likely    - consistent across many records and/or matches the description text
    guess     - pattern observed, meaning not established
"""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fsroot  # noqa: E402

DEFAULT_ROOT = Path(fsroot.gamedata())
GAMES = ("FS", "FS2")

# Field: (offset, kind, name, confidence, note)
# kind: u8 / u16 / s16 / ascii / big5 / raw
ITEM_FIELDS = [
    (0x14, "u16", "price", "likely", "rises with item tier inside each weapon/armor family"),
    (0x16, "u16", "hp_restore", "likely", "herb 20 matches its text '可恢復體力20點'"),
    (0x18, "u16", "mp_restore", "likely", "妖精的眼淚 10 matches '魔力10點'"),
    (0x1A, "u16", "attack", "likely", "weapon power, monotonic in each sword/spear/rod/bow family"),
    (0x1C, "u16", "defense", "likely", "armor and glove values, monotonic with price"),
    (0x1E, "u16", "magic_bonus", "guess", "staves/rods only, 4..42, rises with price"),
    (0x22, "s16", "mod_22", "guess", "signed modifier, -20..+15; weapons and armor"),
    (0x24, "s16", "mod_24", "guess", "signed modifier, sparse"),
    (0x26, "s16", "mod_26", "guess", "signed modifier, sparse"),
    (0x28, "s16", "mod_28", "guess", "signed modifier, sparse"),
    (0x2A, "u16", "is_equip", "likely", "0 consumable, 1 equipment, 2 seen on a few records"),
    (0x2C, "u16", "subkind", "guess", "1 sword/armor, 2 spear, 3 club/rod, 5-7 bow"),
    (0x2E, "u16", "category", "likely", "0 weapon, 1 body armor, 3 consumable"),
    (0x30, "u16", "grade_or_icon", "guess", "weapons 0..5 tier; consumables 67..70"),
    (0x32, "u16", "unk_32", "guess", "0..15"),
    (0x34, "u16", "unk_34", "guess", "mostly 0"),
    (0x36, "u16", "equip_mask", "guess", "bitmask 1,2,4,8,16,32,64,128,256 per family; 185/187 on some armor"),
]
ITEM = dict(
    label="ITEM", file="ITEM.DAT", com="ITEMCOM.DAT", com_shift=0,
    rec={"FS": 56, "FS2": 56}, name_off=0x00, name_len=20,
    fields=ITEM_FIELDS,
)

MAGIC_FIELDS = [
    (0x14, "u16", "mp_cost", "likely", "1..24; cheap early spells, expensive late ones"),
    (0x16, "u16", "power", "likely", "heal or damage amount, e.g. 80 for the top-tier spell"),
    (0x18, "s16", "secondary", "guess", "signed, e.g. -10 on BLIZZARD"),
    (0x1E, "u16", "target_kind", "guess", "0..2"),
    (0x20, "u16", "group", "guess", "0..15"),
    (0x22, "ascii8", "anim_id", "confirmed", "ASCII ID that matches SPRITE/<ID>.APD and .BMP names"),
    (0x34, "u16", "flags", "guess", "bitmask; values up to 768"),
]
MAGIC = dict(
    label="MAGIC", file="MAGIC.DAT", com="MAGICCOM.DAT", com_shift=0,
    rec={"FS": 54, "FS2": 64}, name_off=0x00, name_len=10,
    fields=MAGIC_FIELDS,
)

RACE_FIELDS = [
    (0x14, "u16", "unk_14", "guess", "0..26, 54 records"),
    (0x16, "u16", "base_a", "guess", "12..96; low for mage types, high for knights (HP-like)"),
    (0x38, "u16", "unk_38", "guess", "0..4"),
    (0x3A, "u16", "unk_3a", "guess", "0/4/8/99; 99 recurs at 0x3C..0x4C, possibly a cap value"),
    (0x4E, "u16", "unk_4e", "guess", "sparse"),
]
RACE = dict(
    label="RACE", file="RACE.DAT", com="RACECOM.DAT", com_shift=1,
    rec={"FS": 86, "FS2": 86}, name_off=0x00, name_len=10,
    fields=RACE_FIELDS,
)

GRP_FIELDS = [
    (0x00, "u16", "group", "likely", "0..7; 7 = NO_ENTRY sentinel"),
    (0x02, "u16", "subgroup", "guess", "0..2"),
    (0x04, "u16", "seq", "guess", "sequence within group"),
    (0x06, "ascii8", "bmp_name", "confirmed", "base name of a BMP in BMP/ (checked by this tool)"),
    (0x18, "u16", "unk_18", "guess", "0/16/32/128, present on 34 records"),
    (0x1A, "u16", "unk_1a", "guess", "0 or 10"),
    (0x1C, "u16", "unk_1c", "guess", "0/112/208; may be screen position"),
]
GRPLIST = dict(
    label="GRPLIST", file="GRPLIST.DAT", com=None, com_shift=0,
    rec={"FS": 30, "FS2": 30}, name_off=0x06, name_len=8,
    fields=GRP_FIELDS,
)

SAMPLE = dict(
    label="SAMPLE", file="SAMPLE.DAT", com=None, com_shift=0,
    rec={"FS": 74}, name_off=0x00, name_len=10,
    fields=[],  # bytes 10..73 not decoded; name is Shift-JIS (cp932)
)

TABLES = [ITEM, MAGIC, RACE, GRPLIST, SAMPLE]


def decode_str(raw: bytes, codec: str = "cp950") -> str:
    """Decode a NUL-terminated string in `codec` (cp950 = Big5, cp932 = Shift-JIS).

    Decoding is tolerant: a byte pair that is not a valid character is shown as [hh].
    """
    raw = raw.split(b"\0", 1)[0]
    out: list[str] = []
    i = 0
    while i < len(raw):
        b = raw[i]
        if b < 0x80 or (codec == "cp932" and 0xA1 <= b <= 0xDF):
            out.append(raw[i:i + 1].decode("cp932" if b >= 0x80 else "ascii"))
            i += 1
            continue
        try:
            out.append(raw[i:i + 2].decode(codec))
            i += 2
            continue
        except UnicodeDecodeError:
            pass
        try:  # a pair that is Shift-JIS inside a Big5 table (or the reverse): mark it
            other = "cp932" if codec == "cp950" else "cp950"
            out.append("«" + raw[i:i + 2].decode(other) + "»")
            i += 2
        except UnicodeDecodeError:
            out.append(f"[{b:02x}]")
            i += 1
    return "".join(out)


def read_com(path: Path) -> list[str]:
    """Parse a *COM.DAT description file.

    The file starts with a table of little-endian u32 offsets, zero padded to 0x400.
    Entry k is the start of string k; the last non-zero entry is an end-of-data sentinel
    equal to the file length. Strings are NUL-terminated Big5 with 0x0D/0x0A line breaks.
    """
    data = path.read_bytes()
    offs: list[int] = []
    for i in range(0, min(0x400, len(data)), 4):
        v = struct.unpack_from("<I", data, i)[0]
        if v == 0:
            break
        offs.append(v)
    if offs and offs[-1] == len(data):
        offs_body = offs
    else:
        offs_body = offs + [len(data)]
    out: list[str] = []
    for k in range(len(offs_body) - 1):
        chunk = data[offs_body[k]:offs_body[k + 1]].split(b"\0", 1)[0]
        text = chunk.decode("cp950", errors="replace")
        out.append(" ".join(text.replace("\r", " ").replace("\n", " ").split()))
    return out


def read_records(path: Path, rec_size: int) -> list[bytes]:
    data = path.read_bytes()
    n = len(data) // rec_size
    return [data[i * rec_size:(i + 1) * rec_size] for i in range(n)]


def read_field(rec: bytes, off: int, kind: str):
    if kind == "u8":
        return rec[off]
    if kind == "u16":
        return struct.unpack_from("<H", rec, off)[0]
    if kind == "s16":
        return struct.unpack_from("<h", rec, off)[0]
    if kind == "ascii8":
        return rec[off:off + 8].split(b"\0", 1)[0].decode("latin-1")
    raise ValueError(kind)


def comment_for(table: dict, comments: list[str], index: int) -> str:
    k = index + table["com_shift"]
    if 0 <= k < len(comments):
        return comments[k]
    return ""


def dump_table(table: dict, game: str, dat_dir: Path, show_raw: bool, stats: bool, out) -> None:
    path = dat_dir / table["file"]
    if not path.exists():
        print(f"## {game} {table['label']}: {table['file']} not present in this game\n", file=out)
        return
    rec_size = table["rec"][game]
    size = path.stat().st_size
    recs = read_records(path, rec_size)
    print(f"## {game} {table['file']}  size={size}  record={rec_size} bytes  "
          f"count={len(recs)}  remainder={size % rec_size}", file=out)

    if stats:
        for off in range(0, rec_size - 1, 2):
            vals = [struct.unpack_from("<H", r, off)[0] for r in recs]
            nz = sum(1 for v in vals if v)
            if not nz:
                continue
            distinct = sorted(set(vals))
            print(f"  u16@0x{off:02X} nonzero={nz:3d} min={min(vals)} max={max(vals)} "
                  f"distinct={len(distinct)} first={distinct[:10]}", file=out)
        print(file=out)
        return

    comments = read_com(dat_dir / table["com"]) if table["com"] else []
    if table["com"]:
        print(f"  {table['com']}: {len(comments)} strings (index shift {table['com_shift']:+d})", file=out)

    name_off, name_len = table["name_off"], table["name_len"]
    if table["label"] == "GRPLIST":
        hits = sum(1 for r in recs if (dat_dir.parent / "BMP" /
                   (r[6:14].split(b"\0", 1)[0].decode("latin-1") + ".BMP")).exists())
        print(f"  BMP names found in {game}/BMP: {hits} of {len(recs)}", file=out)
    for i, rec in enumerate(recs):
        codec = "cp932" if table["label"] == "SAMPLE" else "cp950"
        name = decode_str(rec[name_off:name_off + name_len], codec=codec)
        parts = [f"#{i:03d} {name!r}"]
        if table["label"] == "GRPLIST":
            bmp = rec[6:14].split(b"\0", 1)[0].decode("latin-1")
            exists = (dat_dir.parent / "BMP" / (bmp + ".BMP")).exists()
            parts.append(f"bmp={bmp}{'' if exists else ' (MISSING)'}")
        for off, kind, fname, conf, _note in table["fields"]:
            if off + (8 if kind == "ascii8" else 2) > rec_size:
                continue
            val = read_field(rec, off, kind)
            if kind == "ascii8":
                if val and table["label"] != "GRPLIST":  # GRPLIST prints its BMP name above
                    parts.append(f"{fname}={val}")
                continue
            if val:
                parts.append(f"{fname}={val}")
        if table["com"]:
            desc = comment_for(table, comments, i)
            if desc:
                parts.append(f"| {desc[:90]}")
        print("  " + "  ".join(parts), file=out)
        if show_raw:
            print("      " + rec.hex(" "), file=out)
    print(file=out)


def field_legend(table: dict, out) -> None:
    if not table["fields"]:
        return
    print(f"  fields ({table['label']}):", file=out)
    for off, kind, fname, conf, note in table["fields"]:
        print(f"    0x{off:02X} {kind:6s} {fname:14s} [{conf}] {note}", file=out)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", type=Path, default=DEFAULT_ROOT, help="gamedata directory")
    ap.add_argument("--game", choices=GAMES, action="append", help="limit to a game (repeatable)")
    ap.add_argument("--table", choices=[t["label"] for t in TABLES], action="append")
    ap.add_argument("--raw", action="store_true", help="print hex of each record")
    ap.add_argument("--stats", action="store_true", help="per-offset statistics instead of rows")
    ap.add_argument("--legend", action="store_true", help="print field layout with confidence tags")
    args = ap.parse_args(argv)

    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    out = sys.stdout
    games = args.game or list(GAMES)
    tables = [t for t in TABLES if not args.table or t["label"] in args.table]
    for game in games:
        dat_dir = args.root / game / "DATA"
        if not dat_dir.is_dir():
            print(f"error: {dat_dir} not found", file=sys.stderr)
            return 1
        print(f"==================== {game} ({dat_dir}) ====================", file=out)
        for table in tables:
            if table["label"] not in ("GRPLIST", "SAMPLE") and game not in table["rec"]:
                continue
            if table["label"] == "SAMPLE" and game != "FS":
                print(f"## {game} SAMPLE.DAT: not present in this game\n", file=out)
                continue
            if args.legend:
                field_legend(table, out)
            dump_table(table, game, dat_dir, args.raw, args.stats, out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
