"""Battle-effect data report for Farland Saga (FS1). Read-only.

Prints Markdown sections used by docs/battle-fx.md:
  1. MAGIC.DAT records -> anim id -> SPRITE\\<id>.APD presence and anim names
  2. Damage-number / popup APDs (POP_n, miss!, well, ...)
  3. Character variant anim lists for a few representative races
  4. Top-level WAVE\\*.WAV listing and MAGIC record small-int candidates

Usage: python tools/fx_report.py [GAMEDATA_FS_DIR]
Default GAMEDATA_FS_DIR: <repo parent>\\gamedata\\FS
"""
import glob
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from dump_apd import parse  # noqa: E402
from dump_tables import decode_str  # noqa: E402  (Big5 first, Shift-JIS marked with «»)

sys.stdout.reconfigure(encoding="utf-8")

DEFAULT_FS = os.path.join(os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")), 'gamedata', 'FS')
FS = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_FS
SPRITE = os.path.join(FS, "SPRITE")
MAGIC = os.path.join(FS, "DATA", "MAGIC.DAT")
WAVE = os.path.join(FS, "WAVE")
REC = 54  # FS1 MAGIC record size (confirmed in docs/formats/tables.md)


def cstr(b):
    return b.split(b"\0")[0].decode("cp950", "replace")


def name_text(b):
    return decode_str(b, "cp950")


def find_ci(dirpath, name):
    want = name.upper()
    for f in os.listdir(dirpath):
        if f.upper() == want:
            return os.path.join(dirpath, f)
    return None


def load_apd(name):
    p = find_ci(SPRITE, name + ".APD")
    if not p:
        return None
    with open(p, "rb") as fh:
        return parse(fh.read())


def anim_names(a):
    return [n for n, _ in a.anims] if a else []


def section1():
    print("## 1. MAGIC records (FS1)\n")
    data = open(MAGIC, "rb").read()
    n = len(data) // REC
    print("Records: %d (file %d bytes, %d B each)\n" % (n, len(data), REC))
    print("| id | Big5 name | ASCII anim id (0x22) | sound (0x2e) | sprite | anim names |")
    print("|---|---|---|---|---|---|")
    missing = []
    for i in range(n):
        r = data[i * REC:(i + 1) * REC]
        name = name_text(r[0:0x14])
        aid = cstr(r[0x22:0x2A])
        snd = struct.unpack_from("<h", r, 0x2E)[0]
        # "0" (or empty) in the ID field means no animation ID
        if aid in ("", "0"):
            aid = ""
        if aid:
            path = find_ci(SPRITE, aid + ".APD")
            bmp = find_ci(SPRITE, aid + ".BMP")
            if path:
                a = parse(open(path, "rb").read())
                sp = os.path.basename(path)
                an = ", ".join(anim_names(a)) or "-"
            elif bmp:
                sp = os.path.basename(bmp) + " (BMP only)"
                an = "-"
            else:
                sp = "**MISSING**"
                an = "-"
                missing.append((i, name, aid))
        else:
            sp = "(no id)"
            an = "-"
        print("| %d | %s | %s | %d | %s | %s |" % (i, name, aid or "-", snd, sp, an))
    print("\nRecords with an ID but no SPRITE APD/BMP: %d" % len(missing))
    for i, name, aid in missing:
        print("- %d %s -> %s" % (i, name, aid))
    print()


def section2():
    print("## 2. Damage-number and popup APDs\n")
    for p in sorted(glob.glob(os.path.join(SPRITE, "*.APD"))):
        try:
            a = parse(open(p, "rb").read())
        except Exception as e:  # noqa: BLE001
            print("- %s: parse error %r" % (os.path.basename(p), e))
            continue
        names = [n for n, _ in a.anims]
        hits = [n for n in names if n.upper().startswith("POP") or n.lower().startswith(("miss", "well", "hp_up", "mp_up", "str_up", "def_up", "wis_up", "mgr_up", "agr_up"))]
        if hits:
            print("### %s (%s, bmps=%s, frames=%d)" % (os.path.basename(p), a.magic, a.bmps, a.nframes))
            for n, s in a.anims:
                if n in hits:
                    print("- anim `%s`: script `%s`" % (n, s.replace("\r\n", " | ").replace("\n", " | ")))
            print("- frames:")
            for i, f in enumerate(a.frames):
                print("  - frame %d: bmp=%d rect=(%d,%d,%d,%d) anchor=(%d,%d) key=%d" % (i, f["bmp"], f["x"], f["y"], f["w"], f["h"], f["ox"], f["oy"], f["key"]))
            print()


def section3():
    print("## 3. Character variant anims\n")
    races = ["CHAR_00", "CHAR_02", "CHAR_06", "CHAR_34", "CHAR_51"]
    for r in races:
        files = sorted(glob.glob(os.path.join(SPRITE, r + "*.APD")))
        print("### %s" % r)
        if not files:
            print("- no files")
        for p in files:
            a = parse(open(p, "rb").read())
            base = os.path.basename(p)
            print("- %s (bmps=%s, frames=%d): %s" % (base, ",".join(a.bmps), a.nframes, ", ".join(anim_names(a))))
        print()


def section4():
    print("## 4. WAVE top-level files\n")
    wavs = sorted(os.listdir(WAVE))
    top = [w for w in wavs if os.path.isfile(os.path.join(WAVE, w))]
    for w in top:
        print("- %s (%d bytes)" % (w, os.path.getsize(os.path.join(WAVE, w))))
    print("\nTotal top-level files: %d" % len(top))
    print("\n### MAGIC record small-int candidates (values 1..24 per field, offsets 0x00..0x35)\n")
    data = open(MAGIC, "rb").read()
    n = len(data) // REC
    print("| field offset | records with value in 1..24 | distinct values |")
    print("|---|---|---|")
    for off in range(0, REC - 1, 2):
        vals = [struct.unpack_from("<h", data, i * REC + off)[0] for i in range(n)]
        small = [v for v in vals if 1 <= v <= 24]
        if small:
            print("| 0x%02x | %d | %s |" % (off, len(small), sorted(set(small))))
    print()


if __name__ == "__main__":
    section1()
    section2()
    section3()
    section4()
