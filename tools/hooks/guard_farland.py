"""PreToolUse guard: farland.exe runs from an agent must be headless and fast.

Reads the hook JSON on stdin. Blocks (exit 2) a Bash / PowerShell command that starts farland.exe
without SDL_VIDEODRIVER=offscreen, or without --turbo / --realtime. Commands that only name the exe
(taskkill, ls, cp, a build) pass. Python test drivers set these themselves and are not checked here.
"""
import json
import re
import sys

# farland / farland.exe followed by an argument, at a command position (start, after ; & | ( or env assignments)
RUN = re.compile(r"""(?:^|[;&|(\n]|\s)(?:&\s*)?["']?(?:[^\s"';&|]*[/\\])?farland(?:\.exe)?["']?\s+(?:--|["'.A-Za-z0-9/\\$~])""")
NOT_A_RUN = re.compile(r"\b(taskkill|tasklist|Stop-Process|Get-Process|Remove-Item|Test-Path|Copy-Item|ls|cp|mv|rm|file|strip|objdump|ldd|cmake|ninja|grep|rg|git)\b[^;&|\n]*farland", re.I)


def main() -> int:
    try:
        data = json.load(sys.stdin)
    except Exception:
        return 0
    cmd = (data.get("tool_input") or {}).get("command") or ""
    # a path passed to a driver script (--exe build3/farland.exe) is an argument, not a run: the driver sets its own flags
    cmd = re.sub(r"--exe[=\s]+[\"']?[^\s\"';&|]*farland(?:\.exe)?[\"']?", "--exe EXE", cmd)
    # a heredoc body is data (a script or a file's text), not a command line
    cmd = re.sub(r"<<-?\s*(['\"]?)(\w+)\1[^\n]*\n.*?\n\2[ \t]*(?=\n|$)", "<<HEREDOC", cmd, flags=re.S)
    # a | ; & inside a quoted argument (grep "a\|farland.exe") separates nothing
    cmd = re.sub(r"\"[^\"\n]*\"|'[^'\n]*'", lambda m: re.sub(r"[|;&]", " ", m.group(0)), cmd)
    if "farland" not in cmd or not RUN.search(cmd) or NOT_A_RUN.search(cmd) and not re.search(r"--(turbo|realtime|shot|trace|autoplay|ctl|event|stage)\b", cmd):
        return 0
    problems = []
    if not re.search(r"SDL_VIDEODRIVER\s*=\s*['\"]?offscreen", cmd):
        problems.append("set SDL_VIDEODRIVER=offscreen (bash: SDL_VIDEODRIVER=offscreen farland ...; PowerShell: $env:SDL_VIDEODRIVER='offscreen')")
    if not re.search(r"--(turbo|realtime)\b", cmd):
        problems.append("pass --turbo (fixed 16 ms steps, same results as real time); use --realtime only for a real-time timing check and say why")
    if not problems:
        return 0
    sys.stderr.write("farland.exe run blocked by the fast-path guard (port/AGENTS.md, Verification):\n- " + "\n- ".join(problems) + "\n"
                     "Prefer the in-process checks (check_all.sh, the self-test sweep) over launching the game when one covers the case.\n")
    return 2


if __name__ == "__main__":
    sys.exit(main())
