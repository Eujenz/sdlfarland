#!/usr/bin/env python3
"""Self-test for tools/lint_repo.py: each check must fire on a known-bad input and stay quiet on the real tree.

  python tests/lint_repo_test.py
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "tools"))
import lint_repo as L  # noqa: E402

fails = 0


def expect(name, cond):
    global fails
    if not cond:
        print("FAIL", name)
        fails += 1


expect("personal Windows path", L.PERSONAL.search(r"see C:\Users\Bob\x"))
expect("personal MSYS path", L.PERSONAL.search("cd /c/Users/bob/x"))
expect("placeholder path allowed", not L.PERSONAL.search(r"C:\Users\<you>\x"))
expect("game file", L.GAME_EXT.search("DATA/EVENT01.DAT"))
expect("save folder", L.GAME_DIR.search("FS/SAVE/save01"))
expect("ElevenLabs key", L.SECRET.search("ELEVENLABS_API_KEY=abcdef123456"))
expect("source file is not game data", not L.GAME_EXT.search("src/map.c"))

expect("raw fopen", L.RAW_FS.search(L.strip_c_comments('    FILE *f = fopen(path, "rb");')))
expect("raw mkdir", L.RAW_FS.search(L.strip_c_comments("    _mkdir(dir);")))
expect("u8_fopen allowed", not L.RAW_FS.search(L.strip_c_comments('    FILE *f = u8_fopen(path, "rb");')))
expect("comment ignored", not L.RAW_FS.search(L.strip_c_comments("/* a plain fopen( breaks here */")))
expect("struct stat allowed", not L.RAW_FS.search(L.strip_c_comments("    struct stat st;")))

H = L.SPDX_LINE + "\n/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */\n"
expect("header ok", L.header_ok(H + "int x;\n"))
expect("header missing copyright", not L.header_ok(L.SPDX_LINE + "\nint x;\n"))
expect("header missing spdx", not L.header_ok("/* Copyright (C) 2026 Eujenz */\nint x;\n"))

# readme-sync: a dropped section in a translation is reported
real = L.readme_shape
try:
    def shape(path):
        s = real(path)
        if path == "README.ja.md":
            s["h2 count"] -= 1
        return s
    L.readme_shape = shape
    L.findings.clear()
    L.check_readme_sync(L.tracked())
    expect("readme-sync fires", any(f.startswith("readme-sync") for f in L.findings))
finally:
    L.readme_shape = real

# the real tree is clean
L.findings.clear()
expect("real tree clean", L.main() == 0)

print("lint_repo_test: %s" % ("ALL PASS" if not fails else "%d FAILED" % fails))
sys.exit(1 if fails else 0)
