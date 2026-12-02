"""Data root resolver shared by the tools (the folder that holds gamedata/ and extracted/).

Same order as tools/check_all.sh: env FS_BASE, else walk up from the checkout, else (git worktree) walk up from the
main checkout found through git's common dir.  `base()` raises SystemExit with a hint when nothing is found.
"""
import os
import subprocess

TOOLS = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(TOOLS)


def _is_root(d):
    return os.path.isdir(os.path.join(d, 'gamedata')) or os.path.isdir(os.path.join(d, 'extracted', 'TGL', 'FS'))


def _walk_up(d):
    d = os.path.abspath(d)
    while True:
        if _is_root(d):
            return d
        p = os.path.dirname(d)
        if p == d:
            return None
        d = p


def find_base():
    env = os.environ.get('FS_BASE')
    if env and _is_root(env):
        return os.path.abspath(env)
    r = _walk_up(REPO)
    if r:
        return r
    try:
        out = subprocess.run(['git', 'rev-parse', '--git-common-dir'], cwd=REPO, capture_output=True, text=True,
                             timeout=20).stdout.strip()
        if out:
            common = out if os.path.isabs(out) else os.path.join(REPO, out)
            return _walk_up(os.path.dirname(os.path.abspath(common)))
    except (OSError, subprocess.SubprocessError):
        pass
    return None


_cache = []


def base():
    if not _cache:
        b = find_base()
        if not b:
            raise SystemExit('data root not found; set FS_BASE (folder holding gamedata/ and extracted/)')
        _cache.append(b)
    return _cache[0]


def gamedata():
    return os.path.join(base(), 'gamedata')


if __name__ == '__main__':
    print(base())
