#!/usr/bin/env bash
# tick.sh <windowStartISO> [<runId> ...] - one-screen status while a run is supervised:
# time, repository state, state of every agent of the given workflow runs, usage of the current limit window.
[ $# -ge 1 ] || { echo "usage: tick.sh <windowStartISO (UTC)> [<runId> ...]" >&2; exit 2; }
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
REPO="$(git -C "$HERE" rev-parse --show-toplevel)"
W="$1"; shift
BR="$(git -C "$REPO" rev-parse --abbrev-ref HEAD)"
echo "NOW $(date -u +%Y-%m-%dT%H:%M:%SZ)"
echo "GIT $BR tip $(git -C "$REPO" rev-parse --short HEAD) remote $(git -C "$REPO" rev-parse --short "origin/$BR" 2>/dev/null) dirty $(git -C "$REPO" status --short | wc -l)"
git -C "$REPO" status --short | head -10
for r in "$@"; do
  echo "== $r"
  (cd "$HERE" && python3 - "$r" <<'PY'
import json, os, sys, time
from sessionlog import session_base
J = session_base() + '/subagents/workflows/' + sys.argv[1]
st = {}; order = []
try:
    lines = open(J + '/journal.jsonl').readlines()
except FileNotFoundError:
    sys.exit('  no journal at ' + J)
for l in lines:
    try: e = json.loads(l)
    except Exception: continue
    k = e.get('key')
    if e.get('type') == 'started':
        st[k] = {'label': e.get('label'), 'agent': e.get('agentId'), 'state': 'RUNNING'}; order.append(k)
    elif e.get('type') == 'result' and k in st:
        r = e.get('result'); st[k]['state'] = 'DONE' if r else 'EMPTY'
        if isinstance(r, dict):
            st[k]['n'] = len(r.get('items') or r.get('findings') or r.get('mismatches') or [])
    elif e.get('type') in ('error', 'failed') and k in st:
        st[k]['state'] = 'ERROR'
now = time.time()
for k in order:
    s = st[k]; f = J + '/agent-%s.jsonl' % s['agent']
    age = ''
    if os.path.exists(f):
        age = 'last write %4ds ago, %5dkB' % (now - os.path.getmtime(f), os.path.getsize(f) / 1024)
    print('  %-8s %-26s %s %s' % (s['state'], s['label'], age if s['state'] == 'RUNNING' else '', ('items %d' % s['n']) if 'n' in s else ''))
PY
  )
done
(cd "$HERE" && python3 usage.py "$W" | tail -3)
