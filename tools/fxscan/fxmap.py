"""Map FS1 spell ids to the original's effect code (setup switch 0x41b9bd, per-frame switch 0x41e586) and list the
position-related operations in each case body. Reads only the user's own FS.EXE and the disassembly out/fs.asm."""
import re, struct, sys, json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
GAMES = {  # exe, disassembly (tools/re/dumpasm.py), setup switch (index table, jump table, max, bias, end), per-frame switch
    1: ("FS", "fs.asm", (0x41d476, 0x41d42e, 0x51, 0, 0x41d3f7), (0x42123d, 0x4211fd, 0x56, 3, 0x4211fd)),
    2: ("FS2", "fs2.asm", (0x425110, 0x4250c0, 0x53, 0, 0x4250c0), (0x428d8c, 0x428d54, 0x4d, 3, 0x428d54)),
}

def pe(path):
    b = path.read_bytes()
    pe_off = struct.unpack_from("<I", b, 0x3c)[0]
    nsec = struct.unpack_from("<H", b, pe_off + 6)[0]
    opt = struct.unpack_from("<H", b, pe_off + 20)[0]
    base = struct.unpack_from("<I", b, pe_off + 24 + 28)[0]
    secs = []
    so = pe_off + 24 + opt
    for i in range(nsec):
        va, vs, ro, rs = struct.unpack_from("<IIII", b, so + 40 * i + 8)[0:4] if False else (
            struct.unpack_from("<I", b, so + 40 * i + 12)[0], struct.unpack_from("<I", b, so + 40 * i + 8)[0],
            struct.unpack_from("<I", b, so + 40 * i + 20)[0], struct.unpack_from("<I", b, so + 40 * i + 16)[0])
        secs.append((base + va, vs, ro))
    def rd(addr, n):
        for va, vs, ro in secs:
            if va <= addr < va + max(vs, 1):
                return b[ro + addr - va: ro + addr - va + n]
        raise KeyError(hex(addr))
    return rd

def switch(rd, idx_tab, jmp_tab, n, bias):
    out = {}
    for i in range(n + 1):
        k = rd(idx_tab + i, 1)[0]
        out[i + bias] = struct.unpack("<I", rd(jmp_tab + 4 * k, 4))[0]
    return out

def main():
    game = int(sys.argv[1]) if len(sys.argv) > 1 else 1
    d, asm, su, tk = GAMES[game]
    rd = pe(ROOT.parent / "gamedata" / d / "FS.EXE")
    setup = switch(rd, *su[:4])
    tick = switch(rd, *tk[:4])
    lines = (ROOT / "out" / asm).read_text(errors="replace").split("\n")
    addr = [int(l[:8], 16) if re.match(r"^[0-9a-f]{8} ", l) else None for l in lines]
    idx = {a: i for i, a in enumerate(addr) if a is not None}
    def body(start, stops):
        nxt = min([s for s in stops if s > start] + [start + 0x2000])
        i = idx.get(start)
        out = []
        while i is not None and i < len(lines) and addr[i] is not None and addr[i] < nxt:
            out.append(lines[i]); i += 1
        return out
    res = {}
    for name, tab, fn_end in (("setup", setup, su[4]), ("tick", tick, tk[4])):
        stops = sorted(set(tab.values())) + [fn_end]
        defaults = {a for a in tab.values() if list(tab.values()).count(a) > 20}
        for sid, a in tab.items():
            if a in defaults:
                continue
            res.setdefault(sid, {})[name] = (hex(a), body(a, stops))
    H = {1: dict(t2s=0x415528, cell=0x4141de, step=0x4371ff, place=0x433dba, off=0x433a96, dir=0x43738d, rand=0x43d0c8),
         2: dict(t2s=0x41c445, cell=0x41aef6, step=0x43eec6, place=0x43b8b5, off=0x43b591, dir=0x43f0aa, rand=0x445218)}[game]
    feats = {
        "tile2screen": r"call   0x%x" % H["t2s"], "cell/height": r"call   0x%x" % H["cell"], "step": r"call   0x%x" % H["step"],
        "place": r"call   0x%x" % H["place"], "offset": r"call   0x%x" % H["off"], "x8 height": r"\[e.x \+ e.x\*8\]", "+0x18": r"add    e.x, 0x18\b",
        "dir": r"call   0x%x" % H["dir"], "rand": r"call   0x%x" % H["rand"], "sin/cos": r"fsin|fcos", "anims": r'; "([^"]+)"'}
    rep = {}
    for sid in sorted(res):
        r = {}
        for part, (a, b) in res[sid].items():
            txt = "\n".join(b)
            f = {k: len(re.findall(v, txt)) for k, v in feats.items() if k != "anims"}
            f = {k: v for k, v in f.items() if v}
            f["anims"] = sorted(set(re.findall(feats["anims"], txt)))
            r[part] = {"addr": a, "n": len(b), **f}
        rep[sid] = r
    json.dump(rep, sys.stdout, ensure_ascii=False, indent=0)

if __name__ == "__main__":
    main()
