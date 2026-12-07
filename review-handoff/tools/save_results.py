#!/usr/bin/env python3
"""save_results.py <notes_dir> <runId>...   - write the structured result of every finished workflow agent to
<notes_dir>/<label with ':' -> '-'>.result.json (e.g. fix-fw-rpm.result.json) and print a short overview.
The verifiers read these files (key resultFile in the launch arguments)."""
import json, os, sys
from sessionlog import session_base

if len(sys.argv) < 3:
    sys.exit(__doc__)
ROOT = session_base() + '/subagents/workflows'
OUT = sys.argv[1]
os.makedirs(OUT, exist_ok=True)
for run in sys.argv[2:]:
    j = os.path.join(ROOT, run, 'journal.jsonl')
    if not os.path.exists(j):
        print('no journal', run)
        continue
    labels = {}
    for line in open(j):
        try:
            e = json.loads(line)
        except Exception:
            continue
        lab = e.get('label') or (e.get('opts') or {}).get('label')
        key = e.get('agentId') or e.get('id') or e.get('callIndex')
        if lab and key is not None:
            labels[key] = lab
        if e.get('type') == 'result':
            lab = e.get('label') or labels.get(key) or ('call%s' % key)
            val = e.get('result', e.get('value'))
            fn = os.path.join(OUT, lab.replace(':', '-') + '.result.json')
            json.dump(val, open(fn, 'w'), indent=1, ensure_ascii=False)
            if isinstance(val, dict):
                acts = {}
                for it in val.get('items') or []:
                    k = it.get('action') or it.get('verdict')
                    acts[k] = acts.get(k, 0) + 1
                print(lab, '->', fn, '| status', val.get('status'), '| items', acts,
                      '| open', len(val.get('open_issues') or []), '| new', len(val.get('new_defects') or []))
            else:
                print(lab, '->', fn)
