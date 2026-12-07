#!/usr/bin/env python3
"""usage.py <fromISO> [<toISO>] [-v]   - token usage of the session (main loop + sub-agents) inside a UTC time window.

Example: usage.py 2026-12-11T13:00:00        (from that UTC time until now)
Prints raw token counts and a weighted total W = input + 1.25*cache_write + 0.1*cache_read + 5*output, which tracked
the 5-hour usage limit well enough for planning: agents were cut off at about W = 62M per window (ECU_KILL_M), and the
plan keeps each window below about 50M (ECU_CAP_M). Usage of other sessions on the same account is NOT visible here."""
import glob, json, os, sys
from datetime import datetime, timezone
from sessionlog import session_base

P = session_base()
KILL = float(os.environ.get('ECU_KILL_M', '62')) * 1e6
CAP = float(os.environ.get('ECU_CAP_M', '50')) * 1e6


def ts(s):
    return datetime.fromisoformat(s.replace('Z', '+00:00')).astimezone(timezone.utc)


argv = [a for a in sys.argv[1:] if a != '-v']
if not argv:
    sys.exit(__doc__)
t0 = ts(argv[0] + ('' if argv[0].endswith('Z') or '+' in argv[0] else '+00:00'))
t1 = ts(argv[1] + ('' if argv[1].endswith('Z') or '+' in argv[1] else '+00:00')) if len(argv) > 1 else datetime.now(timezone.utc)


def scan(path):
    tot = dict(inp=0, cw=0, cr=0, out=0, n=0)
    seen = set()
    try:
        for line in open(path, errors='replace'):
            if '"usage"' not in line:
                continue
            try:
                o = json.loads(line)
            except Exception:
                continue
            t = o.get('timestamp')
            m = o.get('message') or {}
            u = m.get('usage')
            if not t or not u:
                continue
            try:
                tt = ts(t)
            except Exception:
                continue
            if not (t0 <= tt <= t1):
                continue
            mid = m.get('id') or o.get('uuid')
            if mid in seen:          # one API response is logged once per content block
                continue
            seen.add(mid)
            tot['inp'] += u.get('input_tokens', 0) or 0
            tot['cw'] += u.get('cache_creation_input_tokens', 0) or 0
            tot['cr'] += u.get('cache_read_input_tokens', 0) or 0
            tot['out'] += u.get('output_tokens', 0) or 0
            tot['n'] += 1
    except FileNotFoundError:
        pass
    return tot


def weighted(r):
    return r['inp'] + 1.25 * r['cw'] + 0.1 * r['cr'] + 5 * r['out']


def fmt(r):
    return 'calls %5d | in %9d | cache-write %9d | cache-read %11d | out %8d | W %6.2fM' % (
        r['n'], r['inp'], r['cw'], r['cr'], r['out'], weighted(r) / 1e6)


sub = dict(inp=0, cw=0, cr=0, out=0, n=0)
per = []
for f in glob.glob(P + '/subagents/**/agent-*.jsonl', recursive=True):
    if os.path.getmtime(f) < t0.timestamp() - 60:
        continue
    r = scan(f)
    if r['n']:
        for k in sub:
            sub[k] += r[k]
        per.append((weighted(r), r, f.split('/subagents/')[1]))
main = scan(P + '.jsonl')
total = weighted(sub) + weighted(main)
print('window', t0.isoformat(), '->', t1.isoformat())
print('SUBAGENTS', fmt(sub))
print('MAIN     ', fmt(main))
print('TOTAL W %.1fM = %d %% of the ~%.0fM cut-off (planning cap %.0fM)' % (total / 1e6, total / KILL * 100, KILL / 1e6, CAP / 1e6))
if '-v' in sys.argv:
    for w, r, f in sorted(per, key=lambda x: -x[0])[:25]:
        lab = ''
        try:
            lab = json.load(open(P + '/subagents/' + f.replace('.jsonl', '.meta.json'))).get('description', '')
        except Exception:
            pass
        print('  W %5.2fM  out %7d  cr %10d  %s  %s' % (w / 1e6, r['out'], r['cr'], f[-60:], lab[:50]))
