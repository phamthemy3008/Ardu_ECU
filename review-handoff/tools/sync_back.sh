#!/usr/bin/env bash
# sync_back.sh <work_dir>
#
# Copies what a run produced in <work_dir>/fix back into review-handoff/ so that it can be committed with the next
# checkpoint: fix/notes/* (engineers' notes, structured results) and fix/review2/*.md (verification reports).
# The work-dir path is written back as the placeholder "SCR" (its parent directory as "SCR/.."). Files are only added
# or updated, never deleted.
# Stops without copying if a file contains something that must not be published (e-mail address, key material).
set -euo pipefail
[ $# -eq 1 ] || { echo "usage: sync_back.sh <work_dir>" >&2; exit 2; }
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
HAND="$(cd "$HERE/.." && pwd -P)"
W="$(cd "$1" && pwd -P)"
[ -d "$W/fix/notes" ] || { echo "sync_back.sh: $W/fix/notes not found" >&2; exit 2; }
python3 -I - "$W" "$HAND" <<'PY'
import glob, os, re, sys
W, HAND = sys.argv[1:3]
# e-mail addresses (except the documentation domains), private keys, long bearer / API tokens
BAD = re.compile(r'[A-Za-z0-9._%+-]+@(?!example\.(?:com|org|net)\b)[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)*\.[A-Za-z]{2,}\b|-----BEGIN [A-Z ]*PRIVATE KEY-----|(?i:bearer)\s+[A-Za-z0-9_\-\.]{24,}|AIza[0-9A-Za-z_\-]{30,}')
todo = []
for src in sorted(glob.glob(W + '/fix/notes/*')) + sorted(glob.glob(W + '/fix/review2/*.md')):
    if not os.path.isfile(src):
        continue
    rel = os.path.relpath(src, W + '/fix')
    try:
        t = open(src, encoding='utf-8').read()
    except UnicodeDecodeError:
        print('skipped (not text):', rel)
        continue
    t = t.replace(W, 'SCR').replace(os.path.dirname(W), 'SCR/..')      # the work dir, then its parent directory
    t = re.sub(r'(?<![\w/.])scratchpad/', 'SCR/../', t)                    # relative mentions of the parent directory
    m = BAD.search(t)
    if m:
        sys.exit('sync_back.sh: %s contains text that must not be published (%r) - nothing copied' % (rel, m.group(0)[:40]))
    dst = os.path.join(HAND, rel)
    old = open(dst, encoding='utf-8').read() if os.path.exists(dst) else None
    if old != t:
        todo.append((dst, t, rel, old is None))
for dst, t, rel, new in todo:
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    open(dst, 'w', encoding='utf-8').write(t)
    print('added  ' if new else 'updated', 'review-handoff/' + rel)
print('%d file(s) copied' % len(todo))
PY
