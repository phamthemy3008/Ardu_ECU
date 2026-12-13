#!/usr/bin/env python3
"""agentcost.py <runId>...   - weighted usage and run time of every agent of the given workflow runs (see usage.py for W)."""
import glob, json, os, sys
from sessionlog import session_base

P = session_base() + '/subagents/workflows/'
for run in sys.argv[1:]:
    for f in sorted(glob.glob(P + run + '/agent-*.jsonl'), key=os.path.getmtime):
        tot = dict(i=0, cw=0, cr=0, o=0, n=0)
        seen = set()
        t0 = t1 = None
        for line in open(f, errors='replace'):
            if '"usage"' not in line:
                continue
            try:
                o = json.loads(line)
            except Exception:
                continue
            m = o.get('message') or {}
            u = m.get('usage')
            t = o.get('timestamp')
            if not u or not t:
                continue
            mid = m.get('id') or o.get('uuid')
            if mid in seen:
                continue
            seen.add(mid)
            t0 = t0 or t
            t1 = t
            tot['i'] += u.get('input_tokens', 0) or 0
            tot['cw'] += u.get('cache_creation_input_tokens', 0) or 0
            tot['cr'] += u.get('cache_read_input_tokens', 0) or 0
            tot['o'] += u.get('output_tokens', 0) or 0
            tot['n'] += 1
        lab = ''
        try:
            lab = json.load(open(f.replace('.jsonl', '.meta.json'))).get('description', '')
        except Exception:
            pass
        w = tot['i'] + 1.25 * tot['cw'] + 0.1 * tot['cr'] + 5 * tot['o']
        print('%-24s W %5.2fM calls %3d cr %5.1fM out %4dk  %s..%s' % (
            lab[:24], w / 1e6, tot['n'], tot['cr'] / 1e6, tot['o'] / 1e3, (t0 or '')[11:16], (t1 or '')[11:16]))
