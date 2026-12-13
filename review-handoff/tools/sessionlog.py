"""Locate the local transcript of the running assistant session (used by usage.py, agentcost.py, save_results.py).

The transcript is <dir>/<id>.jsonl; sub-agent transcripts and workflow journals live under <dir>/<id>/subagents/.
Set ECU_SESSION_LOG to that .jsonl file (or to the path without the extension) to override the automatic choice
(the most recently written transcript under ~/.claude/projects)."""
import glob, os, sys


def session_base():
    p = os.environ.get('ECU_SESSION_LOG')
    if p:
        return p[:-6] if p.endswith('.jsonl') else p
    cands = sorted(glob.glob(os.path.expanduser('~/.claude/projects/*/*.jsonl')), key=os.path.getmtime)
    if not cands:
        sys.exit('no session transcript found under ~/.claude/projects (set ECU_SESSION_LOG)')
    return cands[-1][:-6]
