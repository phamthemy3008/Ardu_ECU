#!/usr/bin/env bash
# restore_workdir.sh <work_dir> [--no-toolchain]
#
# Re-creates, outside the repository, the working directory the work orders were written for:
#   <work_dir>/fix/{SPEC.md,HW_DECISIONS.md,review_final_note.txt,review2/,notes/,orders/}   copies of review-handoff/
#   <work_dir>/fix/review2/work/<area>/...     the reviewers' experiments (review2/work-experiments*.zip)
#   <work_dir>/fix/web/harness, fix/server     links to the tracked folders review-handoff/web/harness and server
#   <work_dir>/fix/build/                      build output of the firmware compiles
#   <work_dir>/toolchain/                      arduino-cli + pinned ESP32 core (tools/toolchain/install.sh)
# In the copies the placeholder "SCR/" (and __ECU_SCR__ / __ECU_REPO__ in the experiments) becomes the real path,
# and every entry of fix/orders/args.json gets the keys the workflow scripts need (scr, repo, compile, harness,
# serverCheck). Nothing inside the repository is changed. Refuses to overwrite an existing <work_dir>/fix.
set -euo pipefail
[ $# -ge 1 ] || { echo "usage: restore_workdir.sh <work_dir outside the repository> [--no-toolchain]" >&2; exit 2; }
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
HAND="$(cd "$HERE/.." && pwd -P)"
REPO="$(git -C "$HERE" rev-parse --show-toplevel)"
mkdir -p "$1"
W="$(cd "$1" && pwd -P)"
case "$W/" in "$REPO/"*) echo "restore_workdir.sh: <work_dir> must be outside the repository" >&2; exit 2;; esac
[ ! -e "$W/fix" ] || { echo "restore_workdir.sh: $W/fix already exists - choose another directory or remove it first" >&2; exit 2; }
for t in python3 unzip git; do command -v "$t" >/dev/null || { echo "missing tool: $t" >&2; exit 2; }; done

mkdir -p "$W/fix/review2/work" "$W/fix/build" "$W/fix/web"
cp -p "$HAND/SPEC.md" "$HAND/HW_DECISIONS.md" "$HAND/review_final_note.txt" "$W/fix/"
cp -pr "$HAND/notes" "$HAND/orders" "$W/fix/"
cp -p "$HAND"/review2/*.md "$W/fix/review2/"
for z in "$HAND"/review2/work-experiments*.zip; do unzip -q "$z" -d "$W/fix/review2/work"; done
ln -s "$HAND/web/harness" "$W/fix/web/harness"
ln -s "$HAND/server" "$W/fix/server"

python3 -I - "$W" "$REPO" <<'PY'
import json, os, re, sys
W, REPO = sys.argv[1:3]
n_files = n_repl = 0
pat = re.compile(r'(?<![A-Za-z0-9_$={/.-])SCR/')
for root, dirs, files in os.walk(W + '/fix', followlinks=False):
    dirs[:] = [d for d in dirs if not os.path.islink(os.path.join(root, d))]
    for f in files:
        p = os.path.join(root, f)
        if os.path.islink(p):
            continue
        try:
            t = open(p, encoding='utf-8').read()
        except (UnicodeDecodeError, OSError):
            continue
        u = t.replace('__ECU_SCR__', W).replace('__ECU_REPO__', REPO)
        u, k = pat.subn(lambda m: W + '/', u)
        if u != t:
            st = os.stat(p)
            open(p, 'w', encoding='utf-8').write(u)
            os.chmod(p, st.st_mode)
            n_files += 1
            n_repl += k
p = W + '/fix/orders/args.json'
a = json.load(open(p, encoding='utf-8'))
for k, v in a.items():
    v.update({'scr': W, 'repo': REPO, 'compile': W + '/toolchain/compile.sh',
              'harness': REPO + '/review-handoff/web/harness', 'serverCheck': REPO + '/review-handoff/server/check.sh'})
json.dump(a, open(p, 'w', encoding='utf-8'), indent=1, ensure_ascii=False)
print('paths rewritten in %d files; launch arguments: %s' % (n_files, p))
PY

if [ "${2:-}" != "--no-toolchain" ]; then
  bash "$HERE/toolchain/install.sh" "$W/toolchain"
  # names used by older notes and by some experiment scripts
  ln -sfn "data/esp32-3.3.11" "$W/toolchain/arduino-data"
  ln -sfn "compile.sh" "$W/toolchain/compile_fw.sh"
fi
echo
echo "work dir   : $W   (written as SCR in the hand-off documents)"
echo "repository : $REPO"
echo "compile    : $W/toolchain/compile.sh $REPO/PROJECT_CURRENT/Firmware/ECU_ManualV1 $W/fix/build/<name>"
echo "harness    : ECU_BOOT_APP0=$W/toolchain/arduino-data/packages/esp32/hardware/esp32/3.3.11/tools/partitions/boot_app0.bin node $REPO/review-handoff/web/harness/run_all.js"
echo "server     : CHECK_WORK=$W/fix/servercheck $REPO/review-handoff/server/check.sh [--slow]"
