"""Token cost of a Claude Code session or subagent transcript (where onboarding tokens go).

  python tools/agent_cost.py [TRANSCRIPT.jsonl ...] [--top 8]

With no file, reads the newest subagent transcripts of the newest session under
~/.claude/projects/<this project>/.  Per transcript prints: API calls, context at the first call
(fixed cost before any reading), peak context, total input tokens summed over calls (what a long
session really pays), and the tool results that put the most text into context.  stdlib only."""
import argparse
import collections
import glob
import json
import os


def project_dirs():
    root = os.path.join(os.path.expanduser('~'), '.claude', 'projects')
    here = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
    key = ''.join(c if c.isalnum() else '-' for c in here)
    return [d for d in glob.glob(os.path.join(root, '*')) if os.path.basename(d).lower().startswith(key.lower())]


def default_files(n=5):
    sessions = sorted((f for d in project_dirs() for f in glob.glob(os.path.join(d, '*.jsonl'))), key=os.path.getmtime)
    if not sessions:
        return []
    newest = sessions[-1]
    subs = sorted(glob.glob(os.path.join(newest[:-6], 'subagents', '*.jsonl')), key=os.path.getmtime)
    return subs[-n:] + [newest]


def ctx(u):
    return u.get('input_tokens', 0) + u.get('cache_read_input_tokens', 0) + u.get('cache_creation_input_tokens', 0)


def label(c):
    i = c.get('input') or {}
    arg = i.get('file_path') or i.get('command') or i.get('pattern') or i.get('prompt') or ''
    return '%s: %s' % (c.get('name'), ' '.join(str(arg).split())[:90])


def analyse(path, top):
    calls = {}
    names = {}
    sizes = collections.Counter()
    for line in open(path, encoding='utf-8'):
        try:
            d = json.loads(line)
        except ValueError:
            continue
        m = d.get('message')
        if not isinstance(m, dict):
            continue
        if m.get('usage') and m.get('id'):
            calls[m['id']] = m['usage']          # streamed blocks repeat the same message id
        for c in m.get('content') if isinstance(m.get('content'), list) else []:
            if c.get('type') == 'tool_use':
                names[c.get('id')] = label(c)
            elif c.get('type') == 'tool_result':
                sizes[names.get(c.get('tool_use_id'), '?')] += len(json.dumps(c.get('content'), ensure_ascii=False))
    if not calls:
        print('%s: no usage records' % path)
        return
    u = list(calls.values())
    print('%s\n  calls %d  first %dk  peak %dk  total input %.1fM  tool-result text %.1fM chars'
          % (os.path.basename(path), len(u), ctx(u[0]) // 1000, max(map(ctx, u)) // 1000,
             sum(map(ctx, u)) / 1e6, sum(sizes.values()) / 1e6))
    for k, v in sizes.most_common(top):
        print('  %9d  %s' % (v, k))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('files', nargs='*')
    ap.add_argument('--top', type=int, default=8)
    a = ap.parse_args()
    files = a.files or default_files()
    if not files:
        print('no transcripts found')
    for f in files:
        analyse(f, a.top)


if __name__ == '__main__':
    main()
