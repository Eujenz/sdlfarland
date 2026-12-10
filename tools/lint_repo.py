#!/usr/bin/env python3
"""Repository lint: the rules that used to live only as prose. Needs no game data; exit 1 on any finding.

  python tools/lint_repo.py

Checks (each was a written rule before):
  hygiene      no game data, saves, binaries, secrets or personal absolute paths in tracked files
  links        every relative link in a tracked Markdown file points at an existing file
  doc-index    every docs/*.md and docs/formats/*.md is listed in docs/README.md, every docs/verify/*.md in verify/README.md
  readme-sync  README.md / README.en.md / README.ja.md keep the same structure (docs/TRANSLATING.md)
  dev-flags    every --flag named in docs/DEVELOPMENT.md is parsed somewhere in src/
  u8-paths     src/ opens, stats, lists and creates files only through src/u8file.h (UTF-8 names on Windows)
  header       every src/ and tests/ C file starts with the SPDX licence line and the owner's copyright line
  golden-text  display-list goldens (tests/golden/*.dl*) keep text records as hashes, never the original script's bytes
"""
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
findings = []


def bad(check, msg):
    findings.append("%s: %s" % (check, msg))


def tracked():
    out = subprocess.run(["git", "ls-files", "-z"], cwd=ROOT, capture_output=True, check=True).stdout
    return [p for p in out.decode("utf-8").split("\0") if p]


def read(path):
    with open(os.path.join(ROOT, path), "rb") as f:
        return f.read()


# ---- hygiene -------------------------------------------------------------------------------------------------
GAME_EXT = re.compile(r"\.(dat|bin|cue|iso|img|wav|mid|apd|fm2|map|sav|exe|dll|lzh|avi)$", re.I)
GAME_DIR = re.compile(r"^(gamedata|extracted|private|manual_verify|out|dist|build[^/]*)/|(^|/)SAVE/", re.I)
PERSONAL = re.compile(r"[A-Za-z]:[\\/]{1,2}Users[\\/]{1,2}(?!<|\{|%|\$|USER|Public|you)[A-Za-z]|/c/Users/(?!<|\$)|/home/(?!<|\$|user\b)[a-z]")
SECRET = re.compile(r"(sk_[A-Za-z0-9]{24,}|xi-api-key\s*[:=]\s*['\"]?[A-Za-z0-9]{16,}|ELEVENLABS_API_KEY\s*=\s*\S{8,}"
                    r"|ghp_[A-Za-z0-9]{30,}|-----BEGIN [A-Z ]*PRIVATE KEY-----)")
TEXT_EXT = re.compile(r"\.(c|h|py|sh|ps1|md|txt|cmake|cfg|example|json|yml|yaml|bat)$|CMakeLists\.txt$", re.I)
# Fixture images the tests and docs need are the only binaries allowed.
ALLOWED_BINARY = re.compile(r"^(docs/.*\.(png|gif|jpg)|win32/.*\.(ico|rc)|tests/fixtures/.*)$", re.I)


def check_hygiene(files):
    for p in files:
        base = os.path.basename(p)
        if GAME_EXT.search(p) or GAME_DIR.search(p):
            bad("hygiene", "game data / build output is tracked: " + p)
        if base == ".env" or base.endswith(".env"):
            bad("hygiene", "env file is tracked: " + p)
        if not TEXT_EXT.search(p) or p in ("tools/lint_repo.py", "tests/lint_repo_test.py"):  # these hold the patterns
            continue
        try:
            text = read(p).decode("utf-8", "replace")
        except OSError:
            continue
        for n, line in enumerate(text.splitlines(), 1):
            if PERSONAL.search(line):
                bad("hygiene", "personal absolute path %s:%d: %s" % (p, n, line.strip()[:100]))
            if SECRET.search(line):
                bad("hygiene", "secret-looking value %s:%d" % (p, n))


# ---- display-list goldens: no original script text -------------------------------------------------------------
def check_golden_text(files):
    import gzip
    for p in files:
        if not (p.startswith("tests/golden/") and re.search(r"\.dl(\.gz)?$", p)):
            continue
        data = read(p)
        if p.endswith(".gz"):
            data = gzip.decompress(data)
        for n, line in enumerate(data.decode("utf-8", "replace").splitlines(), 1):
            f = line.split(" ")
            if f[0] == "T" and len(f) > 4 and not f[4].startswith("h"):
                bad("golden-text", "%s:%d keeps text bytes; redact with tools/dlcap/dlcmp.py --redact" % (p, n))
                break


# ---- markdown links ------------------------------------------------------------------------------------------
LINK = re.compile(r"\]\(([^)\s]+)(?:\s+\"[^\"]*\")?\)")


def md_links(path):
    text = read(path).decode("utf-8", "replace")
    text = re.sub(r"```.*?```", "", text, flags=re.S)
    text = re.sub(r"`[^`\n]*`", "", text)
    for m in LINK.finditer(text):
        target = m.group(1)
        if re.match(r"^[a-z]+:", target) or target.startswith("#"):
            continue
        yield target.split("#")[0]


def check_links(files):
    have = set(files)
    for p in files:
        if not p.endswith(".md"):
            continue
        for t in md_links(p):
            if not t:
                continue
            full = os.path.normpath(os.path.join(os.path.dirname(p), t)).replace("\\", "/")
            if full not in have and not os.path.isdir(os.path.join(ROOT, full)):
                bad("links", "%s -> %s (not a tracked file)" % (p, t))


def check_doc_index(files):
    def linked(index):
        d = os.path.dirname(index)
        return {os.path.normpath(os.path.join(d, t)).replace("\\", "/") for t in md_links(index)}
    top = linked("docs/README.md")
    for p in files:
        if re.match(r"^docs/(formats/)?[^/]+\.md$", p) and p != "docs/README.md" and p not in top:
            bad("doc-index", p + " is not listed in docs/README.md")
    if "docs/verify/README.md" in files:
        ver = linked("docs/verify/README.md") | top
        for p in files:
            if re.match(r"^docs/verify/[^/]+\.md$", p) and p != "docs/verify/README.md" and p not in ver:
                bad("doc-index", p + " is not listed in docs/verify/README.md")


# ---- README translations -------------------------------------------------------------------------------------



def readme_shape(path):
    text = read(path).decode("utf-8")
    blocks = re.findall(r"```.*?```", text, flags=re.S)
    body = re.sub(r"```.*?```", "", text, flags=re.S)
    lines = body.splitlines()
    tables, run = [], 0
    for ln in lines + [""]:
        if ln.startswith("|"):
            run += 1
        elif run:
            tables.append(run)
            run = 0
    badges = re.findall(r"img\.shields\.io/badge/([^\"?]+)", text)
    return {
        "h2 count": len([ln for ln in lines if ln.startswith("## ")]),
        "h3 count": len([ln for ln in lines if ln.startswith("### ")]),
        "table rows": tables,
        "code blocks": blocks,
        "badges": [b for b in badges if not re.match(r"(Linux|macOS)[-%]", b)],
        "badge count": len(badges),
        "relative links": sorted({t for t in md_links(path) if not t.startswith("README")}),
        "language bar": [ln for ln in lines[:6] if "README.en.md" in ln or "README.ja.md" in ln or "README.md" in ln][:1] != [],
    }


def check_readme_sync(files):
    # README.md is the source; every README.<lang>.md is a translation of it
    langs = sorted(p for p in files if re.match(r"^README\.[A-Za-z-]+\.md$", p))
    if "README.md" not in files:
        return
    ref = readme_shape("README.md")
    for p in langs:
        s = readme_shape(p)
        for k, v in ref.items():
            if s[k] != v:
                bad("readme-sync", "%s differs from README.md in %s" % (p, k))


# ---- UTF-8 file names --------------------------------------------------------------------------------------------
RAW_FS = re.compile(r"(?<![\w.>])(fopen|freopen|_wfopen|stat|_stat|lstat|opendir|_mkdir|mkdir|remove|rename|_access|"
                    r"FindFirstFileA|CreateFileA|GetFileAttributesA|CreateDirectoryA)\s*\(")


def strip_c_comments(text):
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    return re.sub(r'"(\\.|[^"\\\n])*"', '""', text)


def check_u8_paths(files):
    for p in files:
        if not re.match(r"^src/.*\.[ch]$", p) or p == "src/u8file.c":
            continue
        text = strip_c_comments(read(p).decode("utf-8", "replace"))
        for n, line in enumerate(text.splitlines(), 1):
            m = RAW_FS.search(line)
            if m:
                bad("u8-paths", "%s:%d calls %s(); use u8_fopen / u8_kind / u8_each_entry / u8_mkdir (src/u8file.h)"
                    % (p, n, m.group(1)))


# ---- licence / copyright header -----------------------------------------------------------------------------
SPDX_LINE = "/* SPDX-License-Identifier: GPL-3.0-or-later */"
COPYRIGHT = re.compile(r"^/\* Copyright \(C\) \d{4}(-\d{4})? Eujenz\b")


def header_ok(text):
    lines = text.splitlines()
    return len(lines) >= 2 and lines[0].strip() == SPDX_LINE and bool(COPYRIGHT.match(lines[1]))


def check_header(files):
    for p in files:
        if re.match(r"^(src|tests)/[^/]+\.[ch]$", p) and not header_ok(read(p).decode("utf-8", "replace")):
            bad("header", p + " does not start with the SPDX line and \"/* Copyright (C) <year> Eujenz ...\"")


# ---- DEVELOPMENT.md flags ------------------------------------------------------------------------------------
def check_dev_flags(files):
    if "docs/DEVELOPMENT.md" not in files:
        return
    doc = read("docs/DEVELOPMENT.md").decode("utf-8")
    doc = "\n".join(ln for ln in doc.splitlines() if not re.search(r"\b(cmake|pacman|apt|brew)\b", ln))
    src = "".join(read(p).decode("utf-8", "replace") for p in files if re.match(r"^src/.*\.[ch]$", p))
    tools = "".join(read(p).decode("utf-8", "replace") for p in files if re.match(r"^tools/[^/]+\.py$", p))
    for flag in sorted(set(re.findall(r"(?<![\w-])--[a-z][a-z0-9-]+", doc))):
        if '"%s"' % flag not in src and '"%s"' % flag not in tools and "'%s'" % flag not in tools:
            bad("dev-flags", "docs/DEVELOPMENT.md names %s, but neither src/ nor tools/ parses it" % flag)


def main():
    files = tracked()
    check_hygiene(files)
    check_links(files)
    check_doc_index(files)
    check_readme_sync(files)
    check_dev_flags(files)
    check_u8_paths(files)
    check_header(files)
    check_golden_text(files)
    for f in findings:
        print(f)
    print("lint_repo: %s" % ("%d finding(s)" % len(findings) if findings else "OK"))
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main())
