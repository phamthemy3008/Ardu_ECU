#!/usr/bin/env bash
# Re-runnable local checks for server.js of this repository. Localhost only; the only outbound request is the
# one-time `npm ci` that installs the server's dependencies into the work directory
# (Gemini is replaced by mock_gemini.mjs through GOOGLE_GEMINI_BASE_URL).
# Usage: check.sh [--slow]     --slow adds the 45 s AI timeout -> fallback test.
#   CHECK_REPO=<tree>   run the checks against another copy of the repository (before/after comparisons)
#   CHECK_WORK=<dir>    work directory (default: ${TMPDIR:-/tmp}/ecu-server-check); never inside the repository
set -u
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
REPO=${CHECK_REPO:-$(cd "$HERE/../.." && pwd -P)}
S=${CHECK_WORK:-${TMPDIR:-/tmp}/ecu-server-check}
mkdir -p "$S"
NM=$S/npmci/node_modules
if [ ! -d "$NM/express" ] || ! cmp -s "$REPO/package-lock.json" "$S/npmci/package-lock.json"; then
  rm -rf "$S/npmci"; mkdir -p "$S/npmci"
  cp "$REPO/package.json" "$REPO/package-lock.json" "$S/npmci/"
  (cd "$S/npmci" && npm ci --omit=dev --no-audit --no-fund >"$S/npm-ci.log" 2>&1) || { echo "npm ci failed, see $S/npm-ci.log"; exit 1; }
fi
RUN=$S/run
T=$S/tmp
SLOW=0; [ "${1:-}" = "--slow" ] && SLOW=1
PASS=0; FAIL=0; N=0
PIDS=()

cleanup() { for p in "${PIDS[@]}"; do kill "$p" 2>/dev/null; done; }
trap cleanup EXIT

ok()  { PASS=$((PASS+1)); echo "PASS  $*"; }
bad() { FAIL=$((FAIL+1)); echo "FAIL  $*"; }
eq()  { if [ "$2" == "$3" ]; then ok "$1 [$2]"; else bad "$1: got [$2] want [$3]"; fi; }
re()  { if [[ "$2" =~ $3 ]]; then ok "$1"; else bad "$1: got [$2] !~ /$3/"; fi; }
nre() { if [[ "$2" =~ $3 ]]; then bad "$1: [$2] unexpectedly matches /$3/"; else ok "$1"; fi; }
has()  { if [[ "$2" == *"$3"* ]]; then ok "$1"; else bad "$1: text does not contain [$3]"; fi; }
hasnt() { if [[ "$2" == *"$3"* ]]; then bad "$1: text unexpectedly contains [$3]"; else ok "$1"; fi; }
# Rate limits are keyed per IPv4 address / per IPv6 /64, so every "new client" gets its own /64.
newip() { N=$((N+1)); IP="2001:db8:$(printf %x $N)::1"; }
newip

# req <port> <curl args...>: headers -> $T/h, body -> $T/b, prints status code
req() { shift; rm -f "$T/b"; curl -s --noproxy '*' -m 30 -D "$T/h" -o "$T/b" -w '%{http_code}' -H "CF-Connecting-IP: $IP" "$@"; [ -e "$T/b" ] || : > "$T/b"; }
# reqr: req for an over-size body with a declared length. The server answers at once and closes while curl is still
# sending, so curl can miss the answer and report only the interim 100 (or nothing): asked again, at most 3 times.
reqr() { local c i; for i in 1 2 3; do c=$(req "$@"); [ "$c" != 100 ] && [ "$c" != 000 ] && break; done; echo "$c"; }
url() { echo "http://127.0.0.1:$1$2"; }
hdr() { grep -i "^$1:" "$T/h" | head -1 | cut -d' ' -f2- | tr -d '\r'; }
body() { cat "$T/b"; }
md5f() { md5sum "$1" | cut -d' ' -f1; }
freeport() { python3 -I -c 'import socket;s=socket.socket();s.bind(("127.0.0.1",0));print(s.getsockname()[1])'; }
rss() { awk '/^VmRSS/{print $2}' "/proc/$1/status"; }

start() { # start <name> <port> [ENV=VAL ...]
  local name=$1 port=$2; shift 2
  (cd "$RUN" && exec env -i PATH="$PATH" HOME="$RUN" PORT="$port" "$@" node server.js >"$T/$name.log" 2>&1) &
  local pid=$!; PIDS+=("$pid"); eval "PID_$name=$pid"
  for _ in $(seq 1 100); do grep -q 'running on' "$T/$name.log" 2>/dev/null && return 0; sleep 0.1; done
  echo "server $name did not start:"; cat "$T/$name.log"; exit 1
}

# ---------------------------------------------------------------- fixture tree
rm -rf "$RUN" "$T"; mkdir -p "$RUN" "$T"
cp "$REPO/server.js" "$REPO/package.json" "$REPO/version.json" "$RUN/"
ln -s "$NM" "$RUN/node_modules"
FW="$RUN/PROJECT_CURRENT/Firmware/ECU_ManualV1"; TOOLS="$RUN/PROJECT_CURRENT/Tools"
STL="$RUN/REFERENCES/Hardware/3D Printable Files"
mkdir -p "$TOOLS/vendor" "$FW" "$STL" "$RUN/fakehome/.ssh" "$RUN/.git"
cp "$REPO/PROJECT_CURRENT/Tools/index.html" "$TOOLS/"
echo 'window.vendorTest = 1;' > "$TOOLS/vendor/test.js"
echo 'HIDDEN-MARKER' > "$TOOLS/.hidden"; echo 'HIDDEN-MARKER' > "$TOOLS/vendor/.hidden"
cp "$REPO/PROJECT_CURRENT/Firmware/ECU_ManualV1/firmware.bin" "$REPO/PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino" "$FW/"
touch -d '2026-01-01 00:00:00' "$FW/firmware.bin"
cp "$REPO/REFERENCES/Hardware/3D Printable Files/"*.stl "$STL/"
for f in "$RUN/secret.txt" "$RUN/fakehome/.ssh/id_test" "$RUN/.git/config" "$STL/.secret.stl" "$STL/notes.txt"; do echo 'SECRET-MARKER' > "$f"; done
ln -s "$RUN/secret.txt" "$STL/link.stl"
printf 'solid u\nendsolid u\n' > "$STL/ổ.stl"
python3 -I - "$T" "$FW/firmware.bin" <<'EOF'
import os, struct, sys
t, ci = sys.argv[1], sys.argv[2]
def img(n, magic=0xE9, desc=0xABCD5432):
    b = bytearray(os.urandom(n)); b[0] = magic; b[1] = 1; struct.pack_into('<I', b, 32, desc); return bytes(b)
a = bytearray(open(ci, 'rb').read()); a[-1] ^= 0xFF; a[-2] ^= 0x55
open(f'{t}/valid_a.bin', 'wb').write(a)                      # repo image, 2 bytes changed
open(f'{t}/valid_b.bin', 'wb').write(img(200_000))
open(f'{t}/min_ok.bin', 'wb').write(img(65_536))
open(f'{t}/max_ok.bin', 'wb').write(img(1_310_720))
open(f'{t}/too_small.bin', 'wb').write(img(65_535))
open(f'{t}/over.bin', 'wb').write(img(1_310_721))
open(f'{t}/rnd.bin', 'wb').write(b'\x00' + os.urandom(100_000))
open(f'{t}/nodesc.bin', 'wb').write(img(100_000, desc=0))
open(f'{t}/huge5m.bin', 'wb').write(img(5_000_000))
open(f'{t}/big_json.json', 'w').write('{"logs":"' + 'x' * 2_200_000 + '"}')
import json
json.dump({"logs": "L" * 50_000 + "TAIL-OF-LOG", "errors": ["E" * 1000 + str(i) for i in range(1000)],
           "telemetryContext": "T" * 5000, "deepAnalysis": True}, open(f'{t}/caps.json', 'w'))
EOF
TOKEN=$(python3 -I -c 'import secrets;print(secrets.token_hex(32))')
AUTH="Authorization: Bearer $TOKEN"
CTB='Content-Type: application/octet-stream'
CTJ='Content-Type: application/json'

MP=$(freeport); node "$HERE/mock_gemini.mjs" "$MP" >"$T/mock.log" 2>&1 & PIDS+=($!); sleep 0.3
MOCKENV=(GEMINI_API_KEY=dummy-key-for-mock GOOGLE_GEMINI_BASE_URL="http://127.0.0.1:$MP")
mockcalls() { curl -s --noproxy '*' "http://127.0.0.1:$MP/__calls"; }
mockreset() { curl -s --noproxy '*' "http://127.0.0.1:$MP/__reset" >/dev/null; }

PA=$(freeport); start A "$PA" ADMIN_TOKEN="$TOKEN" "${MOCKENV[@]}" GEMINI_MODEL=mock-fail503 GEMINI_FALLBACK_MODEL=mock-ok
PB=$(freeport); start B "$PB" HOST=127.0.0.1
PC=$(freeport); start C "$PC" ADMIN_TOKEN=short-token-123
PD=$(freeport); start D "$PD" ADMIN_TOKEN="$TOKEN" "${MOCKENV[@]}" GEMINI_MODEL=mock-fail400 GEMINI_FALLBACK_MODEL=mock-ok
PE=$(freeport); start E "$PE" ADMIN_TOKEN="$TOKEN" "${MOCKENV[@]}" GEMINI_MODEL=mock-fail503 GEMINI_FALLBACK_MODEL=mock-fail503
PF=$(freeport); start F "$PF" ADMIN_TOKEN="$TOKEN" "${MOCKENV[@]}" GEMINI_MODEL=mock-fail429 GEMINI_FALLBACK_MODEL=mock-ok
PG=$(freeport); start G "$PG" ADMIN_TOKEN="$TOKEN"
PH=$(freeport); start H "$PH" ADMIN_TOKEN="$TOKEN" HOST=127.0.0.1 UPLOAD_DIR="$T/custom_up"
PI=$(freeport); start I "$PI" ADMIN_TOKEN="$TOKEN" UPLOAD_DIR=PROJECT_CURRENT/Tools/up
PW=$(freeport); start W "$PW" ADMIN_TOKEN="has space inside the token value"
PJ=$(freeport); start J "$PJ" ADMIN_TOKEN="$TOKEN" "${MOCKENV[@]}" GEMINI_MODEL=mock-ok
PM=$(freeport); start M "$PM" ADMIN_TOKEN="$TOKEN" HOST=127.0.0.1   # flood: one /64
PN=$(freeport); start N "$PN" ADMIN_TOKEN="$TOKEN" HOST=127.0.0.1   # flood: >10k distinct keys (api limiter)
PO=$(freeport); start O "$PO" ADMIN_TOKEN="$TOKEN" HOST=127.0.0.1   # flood: >10k distinct keys with wrong tokens

echo "== start-up / config"
re  "A log: admin token configured" "$(cat $T/A.log)" 'ADMIN_TOKEN configured'
re  "B log: token not configured notice" "$(cat $T/B.log)" 'ADMIN_TOKEN is not set, shorter than 16'
re  "C log: short token treated as not configured" "$(cat $T/C.log)" 'ADMIN_TOKEN is not set, shorter than 16'
nre "no log contains the token value" "$(cat $T/*.log)" "$TOKEN|short-token-123|has space inside"
re  "I log: UPLOAD_DIR inside PROJECT_CURRENT rejected" "$(cat $T/I.log)" 'UPLOAD_DIR must not be inside PROJECT_CURRENT'
(cd "$RUN" && env -i PATH="$PATH" PORT=abc node server.js >"$T/K.log" 2>&1); eq "PORT=abc exits with 1" "$?" 1
re  "PORT=abc message" "$(cat $T/K.log)" 'PORT must be an integer'
NONLO=$(hostname -I 2>/dev/null | awk '{print $1}')
if [ -n "$NONLO" ]; then
  c=$(curl -s --noproxy '*' -m 3 -o /dev/null -w '%{http_code}' "http://$NONLO:$PB/api/health"); eq "HOST=127.0.0.1 not reachable on $NONLO" "$c" 000
  c=$(curl -s --noproxy '*' -m 3 -o /dev/null -w '%{http_code}' "http://$NONLO:$PA/api/health"); eq "default HOST 0.0.0.0 reachable on $NONLO" "$c" 200
fi

echo "== headers / static / catch-all"
CSP="default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; img-src 'self' data: blob:; connect-src 'self'; worker-src 'self' blob:; frame-ancestors 'none'"
for path in / /api/health /firmware.bin /api/nope /fw.bin; do
  req $PA "$(url $PA $path)" >/dev/null
  eq "CSP on $path" "$(hdr Content-Security-Policy)" "$CSP"
  eq "nosniff on $path" "$(hdr X-Content-Type-Options)" nosniff
  eq "XFO on $path" "$(hdr X-Frame-Options)" DENY
  eq "Referrer-Policy on $path" "$(hdr Referrer-Policy)" no-referrer
  eq "no X-Powered-By on $path" "$(hdr X-Powered-By)" ""
done
eq "/ -> 200" "$(req $PA "$(url $PA /)")" 200
re "/ is the dashboard html" "$(hdr Content-Type) $(head -c 300 $T/b)" 'text/html.*<!DOCTYPE html>|text/html.*<html'
eq "/ Cache-Control" "$(hdr Cache-Control)" no-cache
eq "/index.html -> 200" "$(req $PA "$(url $PA /index.html)")" 200
eq "/index.html Cache-Control" "$(hdr Cache-Control)" no-cache
eq "/vendor/test.js -> 200" "$(req $PA "$(url $PA /vendor/test.js)")" 200
eq "/vendor/test.js Cache-Control" "$(hdr Cache-Control)" no-cache
re "/vendor/test.js content-type" "$(hdr Content-Type)" 'javascript'
e=$(hdr ETag); eq "/vendor/test.js revalidates to 304" "$(req $PA "$(url $PA /vendor/test.js)" -H "If-None-Match: $e")" 304
for p in /.hidden /vendor/.hidden /%2ehidden /vendor/%2Ehidden /.git/config /.env /..%2Fserver.js /vendor/..%2F..%2F..%2Fsecret.txt; do
  c=$(req $PA "$(url $PA "$p")"); re "dotfile/traversal $p -> 404" "$c" '^(400|403|404)$'; nre "$p body has no marker" "$(body)" 'MARKER|import '
done
eq "/some/route (SPA) -> 200" "$(req $PA "$(url $PA /some/route)")" 200
re "/some/route is html" "$(hdr Content-Type)" 'text/html'
for p in /fw.bin /firmware.bin. /firmware.bin%20 /foo.js /x/y.css /favicon.ico; do
  eq "file-like $p -> 404" "$(req $PA "$(url $PA "$p")")" 404
done
for p in /api/nope /api/firmware/downloadbin /api /API/whatever /api/stl/download/; do
  eq "unknown api $p -> 404" "$(req $PA "$(url $PA "$p")")" 404; eq "unknown api $p body" "$(body)" '{"error":"not_found"}'
done
eq "POST /api/nope -> 404" "$(req $PA "$(url $PA /api/nope)" -X POST -d x)" 404
eq "POST / -> 404" "$(req $PA "$(url $PA /)" -X POST -d x)" 404
eq "malformed URI -> 400" "$(req $PA "$(url $PA /%E0%A4%A)")" 400
eq "malformed URI body" "$(body)" '{"error":"bad_request"}'

echo "== public API shapes"
eq "/api/health -> 200" "$(req $PA "$(url $PA /api/health)")" 200
eq "/api/health body" "$(body)" '{"status":"ok","app":"Ardu ECU Dashboard"}'
eq "/api/health Cache-Control" "$(hdr Cache-Control)" no-store
eq "/api/version -> 200" "$(req $PA "$(url $PA /api/version)")" 200
VJ=$(python3 -I -c 'import json,sys;d=json.load(open(sys.argv[1]));print(sorted(d), d["version"], d["webUiVersion"], d["firmwareVersion"], d["updatedAt"])' "$T/b")
VF=$(python3 -I -c 'import json,sys;d=json.load(open(sys.argv[1]));print(d["version"], d["updatedAt"])' "$RUN/version.json")
re "/api/version keys" "$VJ" "^\['firmwareVersion', 'updatedAt', 'version', 'webUiVersion'\]"
re "/api/version values from version.json" "$VJ" "$(echo "$VF" | cut -d' ' -f1) Web UI v.* VER=.* $(echo "$VF" | cut -d' ' -f2)"
CIMD5=$(md5f "$FW/firmware.bin")
eq "/api/firmware/info -> 200" "$(req $PA "$(url $PA /api/firmware/info)")" 200
INFO=$(python3 -I -c 'import json,sys;d=json.load(open(sys.argv[1]));print(sorted(d), d["md5"], d["source"], d["filename"], d["size"], d["downloadUrl"])' "$T/b")
eq "/api/firmware/info keys+md5+source" "$INFO" "['downloadUrl', 'filename', 'md5', 'name', 'rawVersion', 'size', 'source', 'updatedAt', 'version'] $CIMD5 ci ECU_ManualV1.ino $(stat -c %s "$FW/ECU_ManualV1.ino") /api/firmware/download?type=ino"
eq "/api/firmware/download -> 200" "$(req $PA "$(url $PA '/api/firmware/download?type=ino')")" 200
eq "/api/firmware/download content" "$(md5f $T/b)" "$(md5f "$FW/ECU_ManualV1.ino")"
re "/api/firmware/download disposition" "$(hdr Content-Disposition)" 'attachment; filename="ECU_ManualV1.ino"'
eq "/api/stl/list -> 200" "$(req $PA "$(url $PA /api/stl/list)")" 200
LIST=$(python3 -I -c 'import json,sys;d=json.load(open(sys.argv[1]));print("|".join(sorted(f["filename"] for f in d["files"])))' "$T/b")
SHAPE=$(python3 -I -c 'import json,sys;d=json.load(open(sys.argv[1]));print(sorted(d), all(sorted(f)==["downloadUrl","filename","size"] for f in d["files"]))' "$T/b")
WANT=$(cd "$STL" && ls -1 *.stl | grep -v '^link.stl$' | LC_ALL=C sort | paste -sd'|')
eq "/api/stl/list = real .stl files only (no dotfile/txt/symlink)" "$LIST" "$WANT"
eq "/api/stl/list shape" "$SHAPE" "['files'] True"

echo "== STL download"
eq "legit STL -> 200" "$(req $PA "$(url $PA '/api/stl/download/Bendix%20Sleeve.stl')")" 200
eq "legit STL bytes" "$(md5f $T/b)" "$(md5f "$STL/Bendix Sleeve.stl")"
re "legit STL disposition" "$(hdr Content-Disposition)" 'attachment; filename="Bendix Sleeve.stl"'
eq "legit STL content-type" "$(hdr Content-Type)" application/octet-stream
eq "non-latin STL name -> 200 (no header crash)" "$(req $PA "$(url $PA '/api/stl/download/%E1%BB%95.stl')")" 200
re "non-latin STL disposition has filename*" "$(hdr Content-Disposition)" "filename\\*=UTF-8''%E1%BB%95.stl"
for p in '..%2F..%2F..%2Fserver.js' '..%2F..%2F..%2Fsecret.txt' '%2e%2e%2f%2e%2e%2f%2e%2e%2fsecret.txt' \
         '..%2F..%2F..%2F.git%2Fconfig' '..%2F..%2F..%2Ffakehome%2F.ssh%2Fid_test' '..%5C..%5C..%5Csecret.txt' \
         '%2Fetc%2Fpasswd' '%2F' '.secret.stl' '%2Esecret.stl' 'a%00.stl' 'Bendix%20Sleeve.stl%00' 'notes.txt' \
         'link.stl' 'x%2FBendix%20Sleeve.stl' '..' '%2e%2e' 'BENDIX%20SLEEVE.STL' 'nope.stl' '%E0%A4%A' \
         'C%3A%5Cwindows%5Cwin.ini' '....%2F%2F....%2F%2Fsecret.txt'; do
  c=$(req $PA "$(url $PA "/api/stl/download/$p")")
  re "STL traversal $p -> 400/404" "$c" '^(400|404)$'
  nre "STL traversal $p leaks nothing" "$(body)" 'MARKER|import |node_modules|    at '
done

echo "== admin auth (A has a token, B none, C too short)"
newip; eq "auth/check no token -> 401" "$(req $PA "$(url $PA /api/auth/check)")" 401
eq "auth/check 401 body" "$(body)" '{"error":"unauthorized"}'
eq "auth/check WWW-Authenticate" "$(hdr WWW-Authenticate)" Bearer
newip; eq "auth/check wrong token -> 401" "$(req $PA "$(url $PA /api/auth/check)" -H "Authorization: Bearer ${TOKEN}x")" 401
newip; eq "auth/check prefix of token -> 401" "$(req $PA "$(url $PA /api/auth/check)" -H "Authorization: Bearer ${TOKEN:0:20}")" 401
newip; eq "auth/check Basic scheme -> 401" "$(req $PA "$(url $PA /api/auth/check)" -H "Authorization: Basic $TOKEN")" 401
newip; eq "auth/check valid -> 200" "$(req $PA "$(url $PA /api/auth/check)" -H "$AUTH")" 200
eq "auth/check 200 body" "$(body)" '{"ok":true}'
eq "auth/check Cache-Control" "$(hdr Cache-Control)" no-store
newip; eq "auth/check lower-case bearer -> 200" "$(req $PA "$(url $PA /api/auth/check)" -H "Authorization: bearer $TOKEN")" 200
newip; eq "Access-style headers alone -> 401" "$(req $PA "$(url $PA /api/auth/check)" -H 'Cf-Access-Authenticated-User-Email: owner@example.com' -H 'Cf-Access-Jwt-Assertion: x.y.z' -H 'Cookie: CF_Authorization=x.y.z')" 401
for P in $PB $PC; do
  newip; eq "no/short token server :$P auth/check -> 503" "$(req $P "$(url $P /api/auth/check)" -H "$AUTH")" 503
  eq "503 body" "$(body)" '{"error":"admin_token_not_configured"}'
  newip; eq "no/short token server :$P upload -> 503" "$(req $P "$(url $P /api/firmware/upload-bin)" -H "$AUTH" -H "$CTB" --data-binary @$T/valid_b.bin)" 503
  newip; eq "no/short token server :$P analyze -> 503" "$(req $P "$(url $P /api/analyze-logs)" -H "$AUTH" -H "$CTJ" -d '{"logs":"x"}')" 503
done
newip; eq "token with whitespace treated as not configured -> 503" "$(req $PW "$(url $PW /api/auth/check)" -H 'Authorization: Bearer has')" 503
re  "W log: whitespace token notice" "$(cat $T/W.log)" 'contains whitespace'
newip; eq "short token itself on C -> 503" "$(req $PC "$(url $PC /api/auth/check)" -H 'Authorization: Bearer short-token-123')" 503

echo "== admin auth: requests without an Authorization header are not auth failures (cross-site <img> GETs)"
# server H (own UPLOAD_DIR, so the uploads here do not change what A serves)
newip; IPX=$IP; CODES=""; for i in $(seq 1 5); do CODES="$CODES $(req $PH "$(url $PH /api/auth/check)")"; done
eq "5 token-less GET auth/check -> 401 x5" "$CODES" " 401 401 401 401 401"
eq "then valid token auth/check -> 200" "$(req $PH "$(url $PH /api/auth/check)" -H "$AUTH")" 200
eq "then valid upload -> 200" "$(req $PH "$(url $PH /api/firmware/upload-bin)" -H "$AUTH" -H "$CTB" --data-binary @$T/valid_b.bin)" 200
nre "token-less 401s are not logged as auth failures" "$(grep 'auth failed' "$T/H.log")" "$IPX"
newip; CODES=""; for i in $(seq 1 5); do CODES="$CODES $(req $PH "$(url $PH /api/firmware/upload-bin)" -H "$CTB" --data-binary @$T/valid_b.bin)"; done
eq "5 token-less POST upload -> 401 x5" "$CODES" " 401 401 401 401 401"
eq "then valid upload -> 200" "$(req $PH "$(url $PH /api/firmware/upload-bin)" -H "$AUTH" -H "$CTB" --data-binary @$T/valid_b.bin)" 200
newip; IPW=$IP; CODES=""; for i in $(seq 1 5); do CODES="$CODES $(req $PH "$(url $PH /api/auth/check)" -H "Authorization: Bearer wrong-token-$i-0123456789")"; done
eq "5 wrong Bearer tokens -> 401 x5" "$CODES" " 401 401 401 401 401"
eq "then valid token -> 429 (brute-force lock unchanged)" "$(req $PH "$(url $PH /api/auth/check)" -H "$AUTH")" 429
re "wrong-token failures are logged with the client address" "$(grep 'auth failed' "$T/H.log")" "from $IPW"
newip; CODES=""; for i in $(seq 1 5); do CODES="$CODES $(req $PH "$(url $PH /api/auth/check)" -H "Authorization: Basic $TOKEN")"; done
eq "5 malformed (Basic) Authorization headers -> 401 x5" "$CODES" " 401 401 401 401 401"
eq "then valid token -> 429 (a presented header counts)" "$(req $PH "$(url $PH /api/auth/check)" -H "$AUTH")" 429
newip; CODES=""; for i in $(seq 1 5); do CODES="$CODES $(req $PH "$(url $PH /api/auth/check)" -H 'Authorization;')"; done
eq "5 empty Authorization headers -> 401 x5" "$CODES" " 401 401 401 401 401"
eq "then valid token -> 429 (an empty header still counts)" "$(req $PH "$(url $PH /api/auth/check)" -H "$AUTH")" 429
newip; CODES=""; for i in $(seq 1 20); do CODES="$CODES $(req $PH "$(url $PH /api/auth/check)")"; done
eq "20 token-less GETs -> 401 x20" "$(echo $CODES | tr ' ' '\n' | sort | uniq -c | tr -s ' ' | tr '\n' ',')" " 20 401,"
CODES=""; for i in $(seq 1 11); do CODES="$CODES $(req $PH "$(url $PH /api/auth/check)" -H "$AUTH")"; done
eq "they did not use the admin budget: then 10 x 200, 11th 429" "$CODES" " 200 200 200 200 200 200 200 200 200 200 429"
newip; CODES=""; for i in $(seq 1 12); do CODES="$CODES $(req $PB "$(url $PB /api/auth/check)" -H "$AUTH")"; done
eq "no token configured: 503 every time (not counted as failures)" "$CODES" " 503 503 503 503 503 503 503 503 503 503 503 503"

echo "== firmware upload"
newip; eq "upload without token -> 401" "$(req $PA "$(url $PA /api/firmware/upload-bin)" -H "$CTB" --data-binary @$T/valid_b.bin)" 401
newip; eq "upload wrong token -> 401" "$(req $PA "$(url $PA /api/firmware/upload-bin)" -H "Authorization: Bearer nottherighttoken123456" -H "$CTB" --data-binary @$T/valid_b.bin)" 401
newip; eq "upload valid token, text/plain -> 415" "$(req $PA "$(url $PA /api/firmware/upload-bin)" -H "$AUTH" -H 'Content-Type: text/plain' --data-binary @$T/valid_b.bin)" 415
newip; eq "upload valid token, gzip encoding -> 415" "$(req $PA "$(url $PA /api/firmware/upload-bin)" -H "$AUTH" -H "$CTB" -H 'Content-Encoding: gzip' --data-binary @$T/valid_b.bin)" 415
for f in rnd nodesc too_small; do
  newip; eq "upload $f -> 400" "$(req $PA "$(url $PA /api/firmware/upload-bin)" -H "$AUTH" -H "$CTB" --data-binary @$T/$f.bin)" 400
  re "upload $f body" "$(body)" '^\{"error":"invalid_image","detail":"[^"]+"\}$'
done
newip; eq "upload empty -> 400" "$(req $PA "$(url $PA /api/firmware/upload-bin)" -H "$AUTH" -H "$CTB" --data-binary '')" 400
newip; eq "upload 1,310,721 B -> 413" "$(reqr $PA "$(url $PA /api/firmware/upload-bin)" -H "$AUTH" -H "$CTB" --data-binary @$T/over.bin)" 413
eq "413 body" "$(body)" '{"error":"payload_too_large"}'
newip; eq "upload 5 MB chunked (no length) -> 413" "$(req $PA "$(url $PA /api/firmware/upload-bin)" -H "$AUTH" -H "$CTB" -H 'Transfer-Encoding: chunked' --data-binary @$T/huge5m.bin)" 413
[ ! -e "$RUN/uploads/firmware.bin" ] && ok "nothing stored after rejected uploads" || bad "a rejected upload was stored"
newip; eq "upload 65,536 B boundary -> 200" "$(req $PA "$(url $PA /api/firmware/upload-bin)" -H "$AUTH" -H "$CTB" --data-binary @$T/min_ok.bin)" 200
newip; eq "upload 1,310,720 B boundary -> 200" "$(req $PA "$(url $PA /api/firmware/upload-bin)" -H "$AUTH" -H "$CTB" --data-binary @$T/max_ok.bin)" 200
AMD5=$(md5f $T/valid_a.bin)
newip; eq "upload valid image -> 200" "$(req $PA "$(url $PA /api/firmware/upload-bin)" -H "$AUTH" -H "$CTB" --data-binary @$T/valid_a.bin)" 200
UPJ=$(python3 -I -c 'import json,sys;d=json.load(open(sys.argv[1]));print(sorted(d), d["success"], d["size"], d["md5"], isinstance(d["message"], str))' "$T/b")
eq "upload 200 body" "$UPJ" "['md5', 'message', 'size', 'success'] True $(stat -c %s $T/valid_a.bin) $AMD5 True"
eq "stored file = uploaded bytes" "$(md5f "$RUN/uploads/firmware.bin")" "$AMD5"
eq "no temp files left" "$(ls -A "$RUN/uploads" | tr '\n' ' ')" "firmware.bin "
re "upload logged with md5" "$(cat $T/A.log)" "\[upload\] firmware.bin saved: [0-9]+ bytes, md5 $AMD5"
[ ! -e "$RUN/PROJECT_CURRENT/uploads" ] && ! ls "$FW" | grep -qv -e '^firmware.bin$' -e '^ECU_ManualV1.ino$' && ok "nothing written inside PROJECT_CURRENT" || bad "upload touched PROJECT_CURRENT"
eq "CI firmware.bin untouched" "$(md5f "$FW/firmware.bin")" "$CIMD5"
newip; eq "UPLOAD_DIR env (H) upload -> 200" "$(req $PH "$(url $PH /api/firmware/upload-bin)" -H "$AUTH" -H "$CTB" --data-binary @$T/valid_b.bin)" 200
eq "UPLOAD_DIR env file stored there" "$(md5f "$T/custom_up/firmware.bin" 2>/dev/null)" "$(md5f $T/valid_b.bin)"
newip; eq "UPLOAD_DIR inside PROJECT_CURRENT (I) falls back to ./uploads" "$(req $PI "$(url $PI /api/firmware/upload-bin)" -H "$AUTH" -H "$CTB" --data-binary @$T/valid_a.bin)$( [ -e "$TOOLS/up" ] && echo ' tools/up created' )" 200

echo "== GET /firmware.bin"
newip; eq "firmware.bin (upload newer) -> 200" "$(req $PA "$(url $PA /firmware.bin)")" 200
eq "serves the upload" "$(md5f $T/b)" "$AMD5"
eq "x-MD5 = body md5" "$(hdr x-MD5)" "$AMD5"
eq "Content-Type" "$(hdr Content-Type)" application/octet-stream
eq "Content-Length" "$(hdr Content-Length)" "$(stat -c %s $T/valid_a.bin)"
eq "Cache-Control" "$(hdr Cache-Control)" no-store
eq "info source after upload" "$(req $PA "$(url $PA /api/firmware/info)" >/dev/null; python3 -I -c 'import json,sys;d=json.load(open(sys.argv[1]));print(d["source"], d["md5"])' $T/b)" "upload $AMD5"
eq "304 when x-ESP32-sketch-md5 matches" "$(req $PA "$(url $PA /firmware.bin)" -H "x-ESP32-sketch-md5: $AMD5")" 304
eq "304 has empty body" "$(stat -c %s $T/b)" 0
eq "304 still carries x-MD5" "$(hdr x-MD5)" "$AMD5"
eq "304 with upper-case md5" "$(req $PA "$(url $PA /firmware.bin)" -H "x-ESP32-sketch-md5: ${AMD5^^}")" 304
eq "200 when sketch md5 differs" "$(req $PA "$(url $PA /firmware.bin)" -H "x-ESP32-sketch-md5: $CIMD5")" 200
eq "HEAD -> 200, no body" "$(curl -s --noproxy '*' -I -D $T/h -o /dev/null -w '%{http_code} %{size_download}' -H "CF-Connecting-IP: $IP" "$(url $PA /firmware.bin)")" "200 0"
eq "HEAD Content-Length" "$(hdr Content-Length)" "$(stat -c %s $T/valid_a.bin)"
eq "HEAD x-MD5" "$(hdr x-MD5)" "$AMD5"
eq "/api/firmware/download-bin -> 200" "$(req $PA "$(url $PA /api/firmware/download-bin)")" 200
eq "/api/firmware/download-bin same file" "$(md5f $T/b) $(hdr x-MD5)" "$AMD5 $AMD5"
eq "/Firmware.BIN (case-insensitive route)" "$(req $PA "$(url $PA /Firmware.BIN)")" 200
# The ECU's update check: HTTP/1.0 GET, redirects not followed, x-ESP32-sketch-md5 = running firmware, Cache-Control:
# no-cache. It needs 200 + Content-Length + x-MD5 (32 hex) + a non-text content type, or 304 for its own firmware.
ECUCHK=(--http1.0 -H "User-Agent: ESP32HTTPClient" -H "Cache-Control: no-cache" -H "Connection: close")
newip; eq "ECU check (HTTP/1.0, other sketch md5) -> 200" "$(req $PA "$(url $PA /firmware.bin)" "${ECUCHK[@]}" -H "x-ESP32-sketch-md5: $CIMD5")" 200
eq "ECU check: x-MD5 is 32 lower-case hex = body md5" "$(hdr x-MD5 | grep -E '^[0-9a-f]{32}$') $(md5f $T/b)" "$AMD5 $AMD5"
eq "ECU check: Content-Length = file size" "$(hdr Content-Length)" "$(stat -c %s $T/valid_a.bin)"
eq "ECU check: no redirect (no Location)" "$(hdr Location)" ""
eq "ECU check: binary content type" "$(hdr Content-Type)" application/octet-stream
# A body that is streamed without a length would be chunked for an HTTP/1.1 client (an HTTP/1.0 answer never is).
newip; eq "same file over HTTP/1.1 -> 200" "$(req $PA "$(url $PA /firmware.bin)" --http1.1 -H "x-ESP32-sketch-md5: $CIMD5")" 200
eq "HTTP/1.1: Content-Length = file size, no chunked transfer" "$(hdr Content-Length) [$(hdr Transfer-Encoding)]" "$(stat -c %s $T/valid_a.bin) []"
newip; eq "ECU check (HTTP/1.0, own md5) -> 304" "$(req $PA "$(url $PA /firmware.bin)" "${ECUCHK[@]}" -H "x-ESP32-sketch-md5: $AMD5")" 304
eq "ECU check 304: x-MD5, empty body, no Location" "$(hdr x-MD5) $(stat -c %s $T/b) [$(hdr Location)]" "$AMD5 0 []"
# The update download itself (HTTPUpdate request headers).
ECUUPD=(--http1.0 -H "User-Agent: ESP32-http-Update" -H "x-ESP32-mode: sketch" -H "x-ESP32-free-space: 1966080" -H "x-ESP32-sketch-size: 1220000" -H "x-ESP32-STA-MAC: 02:00:00:00:00:01")
newip; eq "ECU update download (HTTP/1.0) -> 200" "$(req $PA "$(url $PA /firmware.bin)" "${ECUUPD[@]}" -H "x-ESP32-sketch-md5: $CIMD5")" 200
eq "ECU update download: body, x-MD5, Content-Length, no Location" "$(md5f $T/b) $(hdr x-MD5) $(hdr Content-Length) [$(hdr Location)]" "$AMD5 $AMD5 $(stat -c %s $T/valid_a.bin) []"
newip; eq "ECU update download, own md5 -> 304" "$(req $PA "$(url $PA /firmware.bin)" "${ECUUPD[@]}" -H "x-ESP32-sketch-md5: $AMD5")" 304
touch "$FW/firmware.bin"   # CI file now newest
eq "CI newer -> serves CI" "$(req $PA "$(url $PA /firmware.bin)" >/dev/null; md5f $T/b) $(hdr x-MD5)" "$CIMD5 $CIMD5"
eq "info source ci" "$(req $PA "$(url $PA /api/firmware/info)" >/dev/null; python3 -I -c 'import json,sys;d=json.load(open(sys.argv[1]));print(d["source"], d["md5"])' $T/b)" "ci $CIMD5"
touch "$RUN/uploads/firmware.bin"   # upload newest again
eq "upload newer again -> serves upload" "$(req $PA "$(url $PA /firmware.bin)" >/dev/null; md5f $T/b)" "$AMD5"
mv "$FW/firmware.bin" "$T/ci.bak"; mv "$RUN/uploads/firmware.bin" "$T/up.bak"
eq "no firmware at all -> 404" "$(req $PA "$(url $PA /firmware.bin)")" 404
eq "info without firmware: md5/source null" "$(req $PA "$(url $PA /api/firmware/info)" >/dev/null; python3 -I -c 'import json,sys;d=json.load(open(sys.argv[1]));print(d["md5"], d["source"])' $T/b)" "None None"
mv "$T/ci.bak" "$FW/firmware.bin"; mv "$T/up.bak" "$RUN/uploads/firmware.bin"

echo "== atomic replace: md5 header always matches body while uploads run"
cp $T/valid_b.bin $T/vb.bin; BMD5=$(md5f $T/valid_b.bin)
( for i in $(seq 1 8); do f=valid_a; [ $((i%2)) = 0 ] && f=valid_b
    curl -s --noproxy '*' -o /dev/null -H "CF-Connecting-IP: 198.51.100.$((100+i))" -H "$AUTH" -H "$CTB" --data-binary @$T/$f.bin "$(url $PA /api/firmware/upload-bin)"; done ) &
UPL=$!
MIS=0; CNT=0
for i in $(seq 1 60); do
  curl -s --noproxy '*' -D $T/ah -o $T/ab -H "CF-Connecting-IP: 198.51.100.$((i%50+1))" "$(url $PA /firmware.bin)"
  h=$(grep -i '^x-MD5:' $T/ah | cut -d' ' -f2 | tr -d '\r'); m=$(md5f $T/ab); CNT=$((CNT+1))
  if [ "$h" != "$m" ] || { [ "$m" != "$AMD5" ] && [ "$m" != "$BMD5" ]; }; then MIS=$((MIS+1)); fi
done
wait $UPL
eq "60 downloads during 8 uploads: header/body mismatches or torn files" "$MIS" 0
eq "no temp files left after concurrent uploads" "$(ls -A "$RUN/uploads" | tr '\n' ' ')" "firmware.bin "

echo "== unauthenticated large POSTs are not buffered"
newip; R0=$(rss $PID_A)
OUT=$(curl -s --noproxy '*' -m 60 -o $T/b -w '%{http_code} %{time_total}' --limit-rate 200k -H "CF-Connecting-IP: $IP" -H "$CTB" --data-binary @$T/huge5m.bin "$(url $PA /api/firmware/upload-bin)")
re "slow 5 MB unauth upload: 401 long before the body could be sent (25 s at 200 kB/s)" "$OUT" '^401 (0|1)\.'
newip
OUT=$(curl -s --noproxy '*' -m 60 -o $T/b -w '%{http_code} %{time_total}' --limit-rate 200k -H 'Expect:' -H "CF-Connecting-IP: $IP" -H "$CTB" --data-binary @$T/huge5m.bin "$(url $PA /api/firmware/upload-bin)")
re "same without Expect: 100-continue" "$OUT" '^401 (0|1)\.'
newip
OUT=$(curl -s --noproxy '*' -m 60 -o $T/b -w '%{http_code} %{time_total}' --limit-rate 200k -H "CF-Connecting-IP: $IP" -H "$CTJ" --data-binary @$T/huge5m.bin "$(url $PA /api/analyze-logs)")
re "slow 5 MB unauth analyze-logs: 401 immediately" "$OUT" '^401 (0|1)\.'
newip
OUT=$(curl -s --noproxy '*' -m 60 -o $T/b -w '%{http_code} %{time_total}' --limit-rate 200k -H "CF-Connecting-IP: $IP" -H "$AUTH" -H "$CTB" --data-binary @$T/huge5m.bin "$(url $PA /api/firmware/upload-bin)")
re "slow 5 MB authenticated upload with Content-Length: 413 immediately" "$OUT" '^413 (0|1)\.'
CP=()
newip
OUT=$(curl -s --noproxy '*' -m 60 -o $T/b -w '%{http_code} %{time_total}' --limit-rate 200k -H "CF-Connecting-IP: $IP" -H "$AUTH" -H "$CTJ" --data-binary @$T/huge5m.bin "$(url $PA /api/analyze-logs)")
re "slow 5 MB authenticated analyze-logs with Content-Length: 413 immediately" "$OUT" '^413 (0|1)\.'
for i in $(seq 1 20); do
  curl -s --noproxy '*' -m 60 -o /dev/null -H "CF-Connecting-IP: 203.0.113.$i" -H "$CTB" --data-binary @$T/huge5m.bin "$(url $PA /api/firmware/upload-bin)" &
  CP+=($!)
done; wait "${CP[@]}"
sleep 0.5; R1=$(rss $PID_A)
echo "      RSS before ${R0} kB, after 20 parallel unauth 5 MB uploads ${R1} kB"
[ $((R1 - R0)) -lt 30000 ] && ok "RSS growth $((R1 - R0)) kB < 30 MB (buffering 20 x 5 MB would be ~100 MB)" || bad "RSS grew by $((R1 - R0)) kB"

echo "== rate limits"
newip; CODES=""; for i in $(seq 1 121); do CODES="$CODES $(curl -s --noproxy '*' -o /dev/null -w '%{http_code}' -H "CF-Connecting-IP: $IP" "$(url $PA /api/health)")"; done
eq "general API: 120 x 200 then 429" "$(echo $CODES | tr ' ' '\n' | sort | uniq -c | tr -s ' ' | tr '\n' ',')" " 120 200, 1 429,"
req $PA "$(url $PA /api/health)" >/dev/null; re "429 has Retry-After" "$(hdr Retry-After)" '^[0-9]+$'; eq "429 body" "$(body)" '{"error":"rate_limited"}'
SAVE=$IP; newip; eq "other client still served" "$(req $PA "$(url $PA /api/health)")" 200
IP=$SAVE; eq "firmware.bin shares the general budget" "$(req $PA "$(url $PA /firmware.bin)")" 429
newip; CODES=""; for i in $(seq 1 11); do CODES="$CODES $(curl -s --noproxy '*' -o /dev/null -w '%{http_code}' -H "CF-Connecting-IP: $IP" -H "$AUTH" "$(url $PA /api/auth/check)")"; done
eq "admin endpoints: 10 x 200 then 429" "$CODES" " 200 200 200 200 200 200 200 200 200 200 429"
newip; CODES=""; for i in $(seq 1 6); do CODES="$CODES $(curl -s --noproxy '*' -o /dev/null -w '%{http_code}' -H "CF-Connecting-IP: $IP" -H 'Authorization: Bearer wrongwrongwrongwrong' "$(url $PA /api/auth/check)")"; done
eq "failed auth: 5 x 401 then 429" "$CODES" " 401 401 401 401 401 429"
eq "blocked client gets 429 even with the valid token" "$(req $PA "$(url $PA /api/auth/check)" -H "$AUTH")" 429
eq "blocked client upload -> 429" "$(req $PA "$(url $PA /api/firmware/upload-bin)" -H "$AUTH" -H "$CTB" --data-binary @$T/valid_b.bin)" 429
newip; eq "other client with valid token unaffected" "$(req $PA "$(url $PA /api/auth/check)" -H "$AUTH")" 200
if [ -n "$NONLO" ]; then
  CODES=""; for i in $(seq 1 6); do CODES="$CODES $(curl -s --noproxy '*' -o /dev/null -w '%{http_code}' -H "CF-Connecting-IP: 192.0.2.$((50+i))" -H 'Authorization: Bearer wrongwrongwrongwrong' "http://$NONLO:$PA/api/auth/check")"; done
  eq "non-loopback peer: CF-Connecting-IP ignored, one bucket per socket address" "$CODES" " 401 401 401 401 401 429"
fi
CODES=""; for i in $(seq 1 6); do CODES="$CODES $(curl -s --noproxy '*' -o /dev/null -w '%{http_code}' -H "CF-Connecting-IP: not-an-ip-$i" -H 'Authorization: Bearer wrongwrongwrongwrong' "$(url $PB /api/auth/check)")"; done
eq "invalid CF-Connecting-IP values fall back to the peer address (B, 503 path counts no failures)" "$CODES" " 503 503 503 503 503 503"
CODES=""; for i in $(seq 1 6); do CODES="$CODES $(curl -s --noproxy '*' -o /dev/null -w '%{http_code}' -H "CF-Connecting-IP: bogus$i" -H 'Authorization: Bearer wrongwrongwrongwrong' "$(url $PH /api/auth/check)")"; done
eq "invalid CF-Connecting-IP values share the loopback bucket" "$CODES" " 401 401 401 401 401 429"

echo "== rate-limit keys: IPv6 per /64, IPv4-mapped = IPv4"
wrong_from() { local c="" a; for a in "$@"; do c="$c $(curl -s --noproxy '*' -o /dev/null -w '%{http_code}' -H "CF-Connecting-IP: $a" -H 'Authorization: Bearer wrongwrongwrongwrong' "$(url $PA /api/auth/check)")"; done; echo "$c"; }
valid_from() { curl -s --noproxy '*' -o /dev/null -w '%{http_code}' -H "CF-Connecting-IP: $1" -H "$AUTH" "$(url $PA /api/auth/check)"; }
eq "5 wrong tokens from 5 addresses of 2001:db8:aaaa:1::/64" "$(wrong_from 2001:db8:aaaa:1::1 2001:db8:aaaa:1::2 2001:db8:aaaa:1:1:2:3:4 2001:db8:aaaa:1:abcd::5 2001:db8:aaaa:1::ffff)" " 401 401 401 401 401"
eq "same /64, other address, valid token -> 429" "$(valid_from 2001:db8:aaaa:1:ffff:ffff:ffff:ffff)" 429
eq "same /64 written expanded/upper-case -> 429" "$(valid_from 2001:0DB8:AAAA:0001:0:0:0:9)" 429
eq "neighbouring /64 2001:db8:aaaa:2::/64 -> 200" "$(valid_from 2001:db8:aaaa:2::1)" 200
eq "5 wrong tokens from 198.51.100.71 in 5 spellings (plain, ::ffff:, upper-case, expanded, hex)" "$(wrong_from ::ffff:198.51.100.71 198.51.100.71 ::FFFF:198.51.100.71 0:0:0:0:0:ffff:198.51.100.71 ::ffff:c633:6447)" " 401 401 401 401 401"
eq "198.51.100.71 -> 429 (one client whatever the spelling)" "$(valid_from 198.51.100.71)" 429
eq "::ffff:198.51.100.72 -> 200 (IPv4 clients do not share one ::ffff:0:0/64 bucket)" "$(valid_from ::ffff:198.51.100.72)" 200
eq "198.51.100.73 -> 200" "$(valid_from 198.51.100.73)" 200
# One household (PC dashboard, phone, ECU) behind one /64: normal use stays far below the 120/min budget.
HH=""; for s in 1 2 3; do
  for d in 2001:db8:bbbb:1::10 2001:db8:bbbb:1::20; do
    for p in /api/firmware/info /api/version; do HH="$HH $(curl -s --noproxy '*' -o /dev/null -w '%{http_code}' -H "CF-Connecting-IP: $d" "$(url $PA $p)")"; done
  done
  HH="$HH $(curl -s --noproxy '*' -o /dev/null -w '%{http_code}' -H 'CF-Connecting-IP: 2001:db8:bbbb:1::10' -H "$AUTH" "$(url $PA /api/auth/check)")"
  for e in 1 2; do HH="$HH $(curl -s --noproxy '*' -o /dev/null -w '%{http_code}' -H 'CF-Connecting-IP: 2001:db8:bbbb:1:a:b:c:d' -H "x-ESP32-sketch-md5: $CIMD5" "$(url $PA /firmware.bin)")"; done
done
nre "household /64: 3 dashboard sessions + 6 ECU OTA checks, no 429" "$HH" '429'
re  "household /64: all answers 200/304" "$HH" '^( (200|304))+$'

echo "== rate-limit unit checks (RateLimiter + rateKey taken from server.js)"
{ echo "const net = require('net');"
  awk '/^const OVERFLOW_KEY/,/^}/' "$REPO/server.js"
  awk '/^function rateKey/,/^}/' "$REPO/server.js"
  cat <<'EOF'
const out = [];
const t = (name, got, want) => out.push(`${JSON.stringify(got) === JSON.stringify(want) ? 'PASS' : 'FAIL'}  ${name}: got ${JSON.stringify(got)} want ${JSON.stringify(want)}`);
// evict-oldest table: bounded, every new key has its own bucket, the oldest key goes first
const ev = new RateLimiter(3, 60000, { maxKeys: 100, evictOldest: true });
for (let i = 0; i < 4; i++) ev.hit('flood');
for (let i = 0; i < 30000; i++) ev.hit('k' + i);
t('evictOldest: table never exceeds maxKeys after 30,000 new keys', ev.hits.size <= 100, true);
t('evictOldest: oldest keys evicted, newest kept', [ev.hits.has('flood'), ev.hits.has('k0'), ev.hits.has('k29999')], [false, false, true]);
t('evictOldest: a new key on a full table gets its own bucket', [ev.hit('new'), ev.hit('new'), ev.hit('new'), ev.hit('new') > 0], [0, 0, 0, true]);
t('evictOldest: blocked() never creates or evicts', (() => { const s = ev.hits.size, f = [...ev.hits.keys()][0]; ev.blocked('other'); return [ev.hits.size === s, ev.hits.has(f), ev.hits.has('other')]; })(), [true, true, false]);
// fail-closed table (auth failures): new keys share one bucket once full, size stays maxKeys + 1
const fc = new RateLimiter(5, 60000, { maxKeys: 100 });
for (let i = 0; i < 100; i++) fc.hit('a' + i);
const r = []; for (let i = 0; i < 6; i++) r.push(fc.hit('x' + i) > 0);
t('fail-closed: new keys on a full table share one bucket', r, [false, false, false, false, false, true]);
t('fail-closed: never-seen key then blocked', fc.blocked('never-seen') > 0, true);
for (let i = 0; i < 30000; i++) fc.hit('y' + i);
t('fail-closed: table bounded at maxKeys + 1', fc.hits.size, 101);
t('fail-closed: existing keys keep their own bucket', fc.blocked('a1'), 0);
// rateKey: IPv4 / IPv4-mapped -> dotted IPv4; IPv6 -> /64 prefix; anything else unchanged
const K = {
  '198.51.100.7': '198.51.100.7', '::ffff:198.51.100.7': '198.51.100.7', '::FFFF:198.51.100.7': '198.51.100.7',
  '0:0:0:0:0:ffff:198.51.100.7': '198.51.100.7', '::ffff:c633:6407': '198.51.100.7', '::ffff:127.0.0.1': '127.0.0.1',
  '2001:db8:1:2:3:4:5:6': '2001:db8:1:2::/64', '2001:DB8:0001:0002::9': '2001:db8:1:2::/64',
  '2001:db8:1:2::': '2001:db8:1:2::/64', '2001:db8::1': '2001:db8:0:0::/64', 'fe80::1%eth0': 'fe80:0:0:0::/64',
  '::1': '0:0:0:0::/64', '::': '0:0:0:0::/64', '1::': '1:0:0:0::/64', 'unknown': 'unknown', '': '',
};
for (const [a, k] of Object.entries(K)) t(`rateKey(${JSON.stringify(a)})`, rateKey(a), k);
t('rateKey: two IPv4-mapped clients are not one bucket', rateKey('::ffff:198.51.100.7') === rateKey('::ffff:198.51.100.8'), false);
console.log(out.join('\n'));
EOF
} > "$T/limiter_unit.js"
while IFS= read -r line; do
  case "$line" in PASS*) ok "${line#PASS  }";; FAIL*) bad "${line#FAIL  }";; *) bad "limiter unit: $line";; esac
done < <(node "$T/limiter_unit.js" 2>&1)

echo "== rate-limit tables under a key flood (memory bounded, new clients still served)"
cat > "$T/flood.mjs" <<'EOF'
// flood.mjs <port> <mode> <n> [offset]: one request per address; prints {"status":count}
import http from 'http';
const [port, mode, n, off] = [+process.argv[2], process.argv[3], +process.argv[4], +(process.argv[5] || 0)];
const agent = new http.Agent({ keepAlive: true, maxSockets: 64 });
const ipOf = (i) => mode === 'one64'
  ? `2001:db8:1:2::${(i >> 16).toString(16)}:${(i & 0xffff).toString(16)}`       // every address in ONE /64
  : `10.${(i >> 16) & 255}.${(i >> 8) & 255}.${i & 255}`;                         // distinct IPv4 addresses
const path = mode === 'authfail' ? '/api/auth/check' : '/api/health';
const headers = mode === 'authfail' ? { Authorization: 'Bearer wrongwrongwrongwrong' } : {};
const get = (ip) => new Promise((res) => {
  const r = http.get({ host: '127.0.0.1', port, path, agent, headers: { 'CF-Connecting-IP': ip, ...headers } },
    (s) => { s.resume(); s.on('end', () => res(s.statusCode)); });
  r.on('error', () => res(0));
});
const counts = {};
for (let i = 0; i < n; i += 256) {
  const b = []; for (let j = i; j < Math.min(n, i + 256); j++) b.push(get(ipOf(off + j)));
  for (const c of await Promise.all(b)) counts[c] = (counts[c] || 0) + 1;
}
console.log(JSON.stringify(counts));
agent.destroy();
EOF
probe() { curl -s --noproxy '*' -o /dev/null -w '%{http_code}' -H "CF-Connecting-IP: $2" "${@:4}" "$(url $1 $3)"; }
eq "10,300 requests from distinct addresses of ONE /64 -> one bucket: 120 x 200, rest 429" "$(node "$T/flood.mjs" $PM one64 10300)" '{"200":120,"429":10180}'
eq "after the /64 flood: never-seen client /firmware.bin -> 200" "$(probe $PM 198.51.100.77 /firmware.bin)" 200
eq "after the /64 flood: never-seen client /api/version -> 200" "$(probe $PM 198.51.100.78 /api/version)" 200
eq "after the /64 flood: owner with valid token -> 200" "$(probe $PM 198.51.100.79 /api/auth/check -H "$AUTH")" 200
eq "after the /64 flood: another address of that /64 -> 429" "$(probe $PM 2001:db8:1:2:ffff::1 /api/health)" 429
R0=$(rss $PID_N)
eq "10,300 distinct IPv4 clients (> 10,000-key table) -> all 200 (oldest key evicted, no shared bucket)" "$(node "$T/flood.mjs" $PN v4many 10300)" '{"200":10300}'
eq "after the key flood: never-seen client /firmware.bin -> 200" "$(probe $PN 198.51.100.77 /firmware.bin)" 200
eq "after the key flood: owner with valid token -> 200" "$(probe $PN 198.51.100.79 /api/auth/check -H "$AUTH")" 200
R1=$(rss $PID_N)
for k in 1 2 3; do node "$T/flood.mjs" $PN v4many 10300 $((k * 20000)) >/dev/null; done
sleep 0.5; R2=$(rss $PID_N)
echo "      N RSS: start ${R0} kB, after 1st flood ${R1} kB, after 3 more floods of 10,300 new keys ${R2} kB"
G=$((R2 - R1)); GN=""
if [ $G -ge 40000 ]; then   # R1 may have been read right after a garbage collection: measure the next 30,900 new keys against R2
  for k in 4 5 6; do node "$T/flood.mjs" $PN v4many 10300 $((k * 20000)) >/dev/null; done
  sleep 0.5; R3=$(rss $PID_N); GN=" (second measurement ${R2} -> ${R3} kB; the first showed $G kB)"; G=$((R3 - R2))
fi
[ $G -lt 40000 ] && ok "memory bounded: RSS growth over 30,900 further new keys $G kB < 40 MB$GN" || bad "RSS grew by $G kB over 30,900 further keys$GN"
{ [ -n "$R1" ] && [ -n "$R2" ] && { [ -z "$GN" ] || [ -n "${R3:-}" ]; }; } && ok "memory measurement: server N was alive at every RSS reading" || bad "server N gone during the memory measurement (empty RSS reading)"
eq "after the key floods: server N still answers a never-seen client" "$(probe $PN 198.51.100.81 /api/health)" 200
eq "auth-fail table stays fail-closed: 10,300 distinct clients with wrong tokens -> 10,005 x 401 then 429" "$(node "$T/flood.mjs" $PO authfail 10300)" '{"401":10005,"429":295}'
eq "auth-fail table full: never-seen client is blocked (fail-closed, admin endpoints only)" "$(probe $PO 198.51.100.79 /api/auth/check -H "$AUTH")" 429
eq "auth-fail table full: public endpoints still served" "$(probe $PO 198.51.100.80 /firmware.bin)" 200
if node -e "require('net').createServer().listen(0,'::',function(){this.close()}).on('error',()=>process.exit(1))" 2>/dev/null && [ -n "$NONLO" ]; then
  PV=$(freeport); start V "$PV" ADMIN_TOKEN="$TOKEN" HOST=::
  CODES=""; for i in $(seq 1 6); do CODES="$CODES $(curl -s --noproxy '*' -o /dev/null -w '%{http_code}' -H 'Authorization: Bearer wrongwrongwrongwrong' "http://$NONLO:$PV/api/auth/check")"; done
  eq "HOST=:: IPv4 peer (::ffff:$NONLO): 5 x 401 then 429" "$CODES" " 401 401 401 401 401 429"
  eq "HOST=:: other IPv4 client (loopback + CF IPv4) not in the same bucket -> 200" "$(curl -s --noproxy '*' -o /dev/null -w '%{http_code}' -H 'CF-Connecting-IP: 198.51.100.200' -H "$AUTH" "http://127.0.0.1:$PV/api/auth/check")" 200
else
  echo "SKIP  HOST=:: dual-stack peer test (IPv6 sockets not available here; rateKey IPv4-mapped handling is covered via CF-Connecting-IP above)"
fi

echo "== AI analysis (mock Gemini)"
mockreset
newip; eq "analyze without token -> 401" "$(req $PA "$(url $PA /api/analyze-logs)" -H "$CTJ" -d '{"logs":"x"}')" 401
eq "analyze without token: no upstream call" "$(mockcalls)" "[]"
newip; eq "analyze 503 -> fallback 200" "$(req $PA "$(url $PA /api/analyze-logs)" -H "$AUTH" -H "$CTJ" -d '{"logs":"WEB_DATA|EGT=500C","errors":["ERR:E02|PEGT=900|EGT=800"]}')" 200
eq "analyze body" "$(body)" '{"analysis":"MOCK ANALYSIS by mock-ok","modelUsed":"mock-ok"}'
eq "upstream calls primary then fallback" "$(mockcalls | python3 -I -c 'import json,sys;print([c["model"] for c in json.load(sys.stdin)])')" "['mock-fail503', 'mock-ok']"
SP=$(mockcalls | python3 -I -c 'import json,sys;c=json.load(sys.stdin)[0];b=json.loads(c["body"]);print(json.dumps(b.get("systemInstruction",b.get("system_instruction","")), ensure_ascii=False))')
re "system prompt: old-firmware caveat" "$SP" 'không có PROTO=2'
for w in 'ERR:E03' 'ERR:E04' 'ERR:E05' 'ERR:E06' 'ERR:E07' 'SIG = OK' 'STALE' 'NO_ROTATION' 'PWM' 'trung vị 3' 'set rpmfilter <20..250>'; do re "system prompt mentions $w" "$SP" "$w"; done
for w in 'MIN_PULSE_US' 'MEDIAN_FILTER_SIZE' 'EMA_ALPHA' 'SLEW_RATE' '0.1µF' 'v5.9'; do nre "system prompt no stale '$w'" "$SP" "$w"; done
# Advice limits: no range that includes a disabled protection, no upper range for the engine limits.
hasnt "system prompt: no 'linktimeout <0' range" "$SP" 'linktimeout <0'
has   "system prompt: linktimeout range 1000..10000 only" "$SP" 'set linktimeout <1000..10000>'
has   "system prompt: never advise linktimeout 0" "$SP" 'Không bao giờ khuyên set linktimeout 0'
for w in 'maxrpm <5000..250000>' '<300..1200>' '5000..250000' '250000' '1200>'; do hasnt "system prompt: no upper range '$w' as allowed advice" "$SP" "$w"; done
has   "system prompt: never raise egtmax/pegtmax/maxrpm (rule)" "$SP" 'không bao giờ khuyên nâng egtmax/pegtmax/maxrpm (chỉ được khuyên giữ nguyên hoặc hạ xuống)'
has   "system prompt: egtmax/pegtmax/maxrpm only lowered (settings list)" "$SP" 'set egtmax / set pegtmax / set maxrpm: chỉ được khuyên HẠ giới hạn đang dùng (hoặc giữ nguyên), không bao giờ nâng lên'
has   "system prompt: W07 = not VALID or not trusted now (incl. STALE, SIG=OK+UNTRUSTED) and not qualified, E07 not armed" "$SP" 'EV:W07|RPM_UNVERIFIED: đang cấp nhiên liệu > 3 s, RPM hiện không hợp lệ hoặc chưa đáng tin (SIG khác OK, kể cả STALE, hoặc SIG=OK với RNOISE=UNTRUSTED) và động cơ chưa đạt chuẩn, nên E07 chưa được kích hoạt'
hasnt "system prompt: no old W07 'never had a valid RPM' text" "$SP" 'chưa từng có RPM hợp lệ'
# Trip rules, RPM / EGT meanings and the stop table as the firmware implements them.
has   "system prompt: E02 = current sample over and 2 of the last 3" "$SP" 'Lỗi khi mẫu hiện tại vượt VÀ ít nhất 2 trong 3 mẫu gần nhất vượt'
has   "system prompt: E03 flapping rule (13 of the last 24 reads)" "$SP" '≥ 13 trong 24 lần đọc gần nhất'
has   "system prompt: E03 no confirmed sample for 1.8 s" "$SP" 'không có mẫu EGT nào được xác nhận trong 1,8 s'
has   "system prompt: E03 FAULT=UNCONFIRMED" "$SP" 'UNCONFIRMED (có số đo nhưng không mẫu nào được xác nhận trong 1,8 s'
has   "system prompt: E03 handled as EGT not known (A03 EGT=ERR, purge)" "$SP" 'E03 luôn được xử lý như'
has   "system prompt: E06 counts untrusted VALID values" "$SP" 'Mọi RPM hợp lệ đều được tính, kể cả RNOISE=UNTRUSTED'
has   "system prompt: E06 on an ambiguous train at about half the limit" "$SP" 'có thể cắt khi tốc độ thật chỉ khoảng một nửa giới hạn'
has   "system prompt: E06 with an unreliable RPM signal" "$SP" 'tín hiệu RPM không đáng tin, có thể do nhiễu hoặc xung đôi'
has   "system prompt: E07 qualification needs a trusted value" "$SP" 'RPM hợp lệ VÀ đáng tin ≥ 30000 trong ≥ 2 s khi có nhiên liệu'
has   "system prompt: E07 fast rule" "$SP" '≥ 85 % maxrpm mà phép đo mất hợp lệ trong lúc xung vẫn tiếp tục'
has   "system prompt: RNOISE full set" "$SP" 'RNOISE = CLEAN / WARN / NOISY / NO_SIGNAL / AMBIG / UNTRUSTED'
has   "system prompt: AMBIG incl. two unequal pulses per revolution, a drop to 0.4..0.625 x at any rate, a 1.6..2.5 x rise faster than 20,000 RPM/s; never valid" "$SP" 'hai xung không cách đều mỗi vòng, giá trị nhảy xuống còn khoảng 0,4..0,625 lần giá trị hợp lệ gần nhất (bất kể nhanh hay chậm), hoặc nhảy lên 1,6..2,5 lần nhanh hơn khoảng 20 000 RPM/s): báo SIG=LOST, RPM=0, không bao giờ thành hợp lệ khi còn mập mờ'
hasnt "system prompt: the drop to about half is not described as depending on the rate" "$SP" 'nhảy xuống khoảng một nửa / nhảy lên khoảng gấp đôi nhanh hơn mức trục tăng tốc được'
has   "system prompt: RPM is rotation proof only with SIG=OK and not UNTRUSTED" "$SP" 'RPM chỉ là bằng chứng trục quay khi SIG=OK và RNOISE khác UNTRUSTED'
has   "system prompt: EV:W08" "$SP" 'EV:W08|RPM_UNTRUSTED|RPM='
has   "system prompt: EV:TRIP2" "$SP" 'EV:TRIP2|<mã>: thêm một điều kiện lỗi khác trong lúc đã chốt lỗi'
has   "system prompt: NO_ROTATION definition" "$SP" 'đề > 1000 µs hoặc RPM hợp lệ, đáng tin > 1000'
has   "system prompt: PEGT equals EGT without a gradient" "$SP" 'PEGT = EGT + 3 × dEGT khi có độ dốc, bằng EGT khi chưa tính được độ dốc'
has   "system prompt: stop table, thermal reason purges" "$SP" 'EGT không hợp lệ trong khi máy có thể còn nóng'
has   "system prompt: stop table, operator stop on a cool engine leaves the starter running (LIVE=1)" "$SP" 'đề chạy tiếp ở mức đang đặt, PURGE=0, LIVE=1, ECU KHÔNG tự tắt đề: người vận hành tắt bằng nút'
has   "system prompt: ... and how to stop it (starter-off button or all-off)" "$SP" 'Tắt Đề\" hoặc ⚡ TẮT TOÀN BỘ.'
has   "system prompt: stop table, automatic stop bounds the starter" "$SP" 'thổi làm mát có giới hạn, PURGE=1, ECU tự tắt đề khi xong'
has   "system prompt: stop table, EV:A04 starts nothing" "$SP" 'EV:A04: không có lý do nhiệt và đề không chạy: không khởi động gì'
has   "system prompt: alloff / stop / off / shutdown / 3 s hold never purge" "$SP" 'KHÔNG thổi làm mát (hủy cả lần thổi đang chạy): nút ⚡ TẮT TOÀN BỘ, lệnh alloff / stop / off / shutdown, hoặc giữ nút dừng cứng ≥ 3 s'
has   "system prompt: hot-engine warning with the cooling button" "$SP" 'nút 🌀 Thổi làm mát (coolstop)'
has   "system prompt: stop button = one report per press, held input keeps cutting" "$SP" 'mỗi lần cắt báo một lần dừng khẩn cấp'
has   "system prompt: a button LOW from any boot is not a press and the hardware stop has no effect until released" "$SP" 'nút đã ở mức LOW ngay từ lúc ECU khởi động (bật nguồn hoặc bất kỳ lần khởi động lại nào) thì KHÔNG được coi là nhấn - nút dừng cứng không có tác dụng (không cắt, không báo) cho tới khi ECU thấy nút được nhả ra một lần'
has   "system prompt: press without a [BUTTON] line -> check button and wiring" "$SP" '-> [BUTTON]\": kiểm tra nút và dây trước khi chạy tiếp'
has   "system prompt: no fuel advice when the RPM value is not trusted" "$SP" 'khi RPM không hợp lệ hoặc chưa đáng tin (SIG khác OK, hoặc SIG=OK mà RNOISE=UNTRUSTED)'
has   "system prompt: E05 only with fuel or igniter on" "$SP" 'vòng lặp điều khiển bị treo > 800 ms trong lúc nhiên liệu hoặc bugi đang bật'
has   "system prompt: stop commands by name" "$SP" 'pump off, ign off, valve1 off, valve2 off, starter off, esccal cancel / esccal off) luôn được thực hiện, kể cả lúc bận'
has   "system prompt: ACK needs LIVE=0" "$SP" 'nút chỉ bấm được khi LIVE=0 (nhiên liệu, bugi và đề đều đã tắt; đang thổi làm mát thì đợi thổi xong)'
has   "system prompt: update error tokens HTTP_<code> and HTTP_CODE" "$SP" 'HTTP_<mã> (mã trạng thái server trả về, vd. HTTP_404) hoặc HTTP_CODE'
has   "system prompt: serial gate BUSY (not executed, resend)" "$SP" 'ERR:REFUSED|BUSY|<lệnh> và EV:RX_BUSY|DROPPED=n'
has   "system prompt: serial gate, check state and resend" "$SP" 'KHÔNG được thực hiện; người vận hành kiểm tra lại trạng thái rồi gửi lại'
has   "system prompt: OTA_BUSY" "$SP" 'OTA_BUSY (chỉ bản bench'
has   "system prompt: OTA default URL empty, NO_URL from ota check / ota confirm, plain line from the automatic check" "$SP" 'URL mặc định để trống: ota check / ota confirm trả EV:OTA_ERR|NO_URL (kể cả khi chưa có Wi-Fi); lần kiểm tra tự động chỉ in \"no OTA URL set - automatic check skipped\"'
has   "system prompt: OTA use-this-server button" "$SP" 'Dùng máy chủ này'
has   "system prompt: OTA check refusals" "$SP" 'EGT không hợp lệ (EGT_INVALID) hoặc EGT > 100 °C (ENGINE_HOT)'
has   "system prompt: OTA unverified offer may be older" "$SP" 'EV:OTA_NEW_VER|UNVERIFIED (server không gửi x-MD5: file chưa xác minh, CÓ THỂ LÀ BẢN CŨ HƠN)'
has   "system prompt: OTA confirm flashes only the checked file (NO_MD5 / CHANGED)" "$SP" 'EV:OTA_ERR|NO_MD5 hoặc EV:OTA_ERR|CHANGED'
has   "system prompt: never advise force" "$SP" 'không tự khuyên dùng'
has   "system prompt: never bypass a refusal" "$SP" 'Không bao giờ khuyên lách một lệnh bị từ chối'
has   "system prompt: reconnect may reset the ECU (DTR/RTS)" "$SP" 'kết nối lại có thể KHỞI ĐỘNG LẠI ECU trên board có mạch tự reset DTR/RTS'
has   "system prompt: advanced command line, engine stopped only" "$SP" '(chỉ khi động cơ đã dừng, LIVE=0): gửi một lệnh firmware như set ppr / set rpmfilter / set rpmedge / set linktimeout, set sdlog on|off, sdstatus'
has   "system prompt: advanced command line blocks energising commands" "$SP" 'Ô này chặn các lệnh bật bơm / van / bugi / đề và coolstop'
has   "system prompt: esccal start is not blocked there and is not advised" "$SP" 'Lệnh esccal start (hiệu chuẩn ESC: phát xung 2000 µs ra hai ESC, van đóng, chỉ khi LIVE=0) không bị chặn nhưng là thao tác bảo trì: không khuyên dùng khi chẩn đoán'
has   "system prompt: masked values are placeholders" "$SP" '<ssid>, <url>, <ip>, <đã ẩn> và **** là chỗ che, KHÔNG phải giá trị thật'
has   "system prompt: never ask to fix or guess a masked value" "$SP" 'không bao giờ yêu cầu người vận hành sửa chúng, không đoán giá trị bị che'
has   "system prompt: E06 at ppr 2, two over-limit pair values within 1.5 s" "$SP" 'hai giá trị cặp xung vượt giới hạn trong vòng 1,5 s (không cần liên tiếp) cũng gây E06'
has   "system prompt: E06 at ppr 2 from a burst of one extra pulse per period above half the limit" "$SP" 'với ppr 2 khi một đợt nhiễu chèn thêm một xung mỗi chu kỳ (dài hơn khoảng 20 ms) lúc tốc độ đang trên nửa giới hạn'
has   "system prompt: E07 while pulses continue can come from an ambiguous signal; no ppr advice" "$SP" 'không khuyên đổi ppr chỉ để tránh E07'
has   "system prompt: AMBIG pair value at ppr 2 counts from the first occurrence" "$SP" '(ppr 2: giá trị cặp xung ngay từ lần xuất hiện đầu)'
has   "system prompt: established pair, about twice the last valid value is not valid" "$SP" 'số đo khoảng gấp đôi giá trị hợp lệ trước đó cũng không được coi là hợp lệ'
has   "system prompt: ppr 1, a candidate at about twice the last valid value is never taken as an acceleration (not valid until the step is plausible at 20,000 RPM/s against the reference age, or the reference expires; E07 possible)" "$SP" 'Với ppr 1, giá trị ứng viên khoảng gấp đôi (1,8..2,2 lần) giá trị hợp lệ gần nhất luôn bị coi là xung thừa chứ không phải tăng tốc: ngay sau một đợt nhiễu hoặc mất xung, một lần tăng tốc thật cỡ đó không được tin ngay — số đo không hợp lệ cho tới khi bước tăng đó hợp lý ở khoảng 20 000 RPM/s so với tuổi của giá trị tham chiếu (khoảng 1 s ở 15 000 RPM, khoảng 2 s từ 40 000 RPM), và tới khi tham chiếu hết hạn (khoảng 2 s) nếu chuỗi xung ở tốc độ mới vẫn còn nhiễu (có thể dẫn tới E07).'
has   "system prompt: ppr 1, after an established pair the single train stays ambiguous; with random pulse loss E06 several seconds late or absent" "$SP" 'Sau một đợt xung đôi đã xác lập (xung thừa đều đặn từ khoảng 0,8 s), chuỗi xung đơn còn lại vẫn bị coi là mập mờ (SIG=LOST, RPM=0, E06 tính trên giá trị gấp đôi nên có thể cắt ở khoảng nửa giới hạn) chừng nào tốc độ không tăng vọt (hơn khoảng 25 % mỗi 100 ms); nếu khi đó tín hiệu còn mất xung ngẫu nhiên thì E06 có thể trễ nhiều giây hoặc không đến.'
hasnt "system prompt: no 'E06 up to about 1 s late' text" "$SP" 'E06 có thể trễ tới khoảng 1 s'
hasnt "system prompt: no 'E06 up to about 2 s late' text" "$SP" 'E06 có thể trễ tới khoảng 2 s'
hasnt "system prompt: the operator rule is not limited to W07 together with SIG other than OK" "$SP" 'Khi có W07 mà SIG khác OK'
has   "system prompt: NOISY may leave E06 without a value; not qualified = only W07, possibly no over-speed protection active; qualified = cut up to about 1.9 s late" "$SP" 'NOISY = có cạnh xung nhưng không thành chuỗi nhất quán (SIG=LOST, RPM=0): khi đó có thể không có giá trị nào để xét E06; nếu động cơ chưa đạt chuẩn thì E07 cũng chưa hoạt động và chỉ còn cảnh báo EV:W07 - tức là có thể không có bảo vệ quá tốc nào đang hoạt động. Động cơ đã đạt chuẩn thì E07 hoặc E06 cắt nhiên liệu, nhưng trong mô phỏng có lần muộn tới khoảng 1,9 s sau khi tốc độ thật vượt giới hạn.'
has   "system prompt: fuel on with SIG other than OK or W07 = over-speed protection not assured; while adding fuel reduce or stop at once, at steady speed no more fuel and stop after 1-2 s" "$SP" 'Khi đang cấp nhiên liệu mà SIG khác OK hoặc có W07 thì bảo vệ quá tốc không được bảo đảm (SIG khác OK: E06 có thể không có giá trị để xét; W07: E07 chưa hoạt động): nếu đang tăng nhiên liệu thì khuyên giảm ngay hoặc dừng ngay, không chờ; nếu đang giữ tốc độ thì khuyên không tăng nhiên liệu và dừng nếu kéo dài quá 1-2 s; kiểm tra mạch RPM trước khi chạy lại.'
has   "system prompt: ambiguity longer than 1.5 s with fuel on becomes E07" "$SP" 'Mập mờ kéo dài > 1,5 s lúc đang cấp nhiên liệu (động cơ đã đạt chuẩn) thành E07'
has   "system prompt: ppr 2 with one pulse per revolution reads half the speed" "$SP" 'đọc một nửa tốc độ thật và E06 chỉ cắt ở khoảng gấp đôi giới hạn'
has   "system prompt: ack, button needs LIVE=0 and the firmware refuses it with fuel on" "$SP" 'chỉ bấm được khi LIVE=0; firmware từ chối ack khi nhiên liệu còn bật'
has   "system prompt: restart the operator asked for (RST=SW after an update, POWERON / EXT after a USB flash)" "$SP" 'là khởi động lại theo yêu cầu'
has   "system prompt: start-up banner up to 7 s, then link lost" "$SP" 'tối đa 7 s trong lúc chờ telemetry (nút DỪNG vẫn gửi lệnh); hết thời gian đó mà vẫn không có telemetry thì là mất liên kết'
has   "system prompt: update button asks for a second click while the hot warning shows" "$SP" 'dashboard yêu cầu bấm nút đó lần hai'
has   "system prompt: restart after a successful update" "$SP" 'ECU tự khởi động lại (EV:BOOT|RST=SW)'
has   "system prompt: typed commands that need a second submit" "$SP" 'chỉ được gửi đi khi gửi lại đúng dòng đó lần hai trong 5 s (loadcfg, ota confirm force; ota confirm khi cảnh báo máy còn nóng đang hiện)'
# Statements that contradicted the firmware are gone.
for w in 'trên 2 mẫu liên tiếp' 'EGT không hợp lệ liên tục ≥ 1 s khi đang cấp nhiên liệu (FAULT' 'RPM hợp lệ > maxrpm trên 2 lần đánh giá 100 ms liên tiếp (hoặc' \
         '(RPM hợp lệ ≥ 30000 trong ≥ 2 s)' 'RPM hiện không hợp lệ (SIG khác OK, kể cả STALE) và' 'RNOISE = CLEAN / WARN / NOISY / NO_SIGNAL.' \
         'RPM = RPM đã kiểm chứng' 'NO_ROTATION (bugi + nhiên liệu khi trục chưa quay)' 'PEGT = EGT + 3 × dEGT.' \
         'EV:A04: dừng khẩn cấp, máy nguội, không cần thổi' 'nếu EGT không hợp lệ hoặc > 80 °C thì motor đề tự thổi làm mát'; do
  hasnt "system prompt: old statement gone '$w'" "$SP" "$w"
done
mockreset
newip; eq "analyze caps -> 200" "$(req $PA "$(url $PA /api/analyze-logs)" -H "$AUTH" -H "$CTJ" --data-binary @$T/caps.json)" 200
CAP=$(mockcalls | python3 -I -c '
import json,sys
c=json.load(sys.stdin)[0]; b=json.loads(c["body"]); t=json.dumps(b["contents"], ensure_ascii=False)
print(len(t) < 120000, "TAIL-OF-LOG" in t, t.count("EEEE"*75) <= 200, "E"*301 not in t, "T"*1001 not in t, "PHÂN TÍCH CHUYÊN SÂU" in t)')
eq "prompt capped (size, log tail kept, <=200 errors x 300, telemetry 1000, deep flag)" "$CAP" "True True True True True True"
newip; eq "analyze body > 2 MB -> 413" "$(reqr $PA "$(url $PA /api/analyze-logs)" -H "$AUTH" -H "$CTJ" --data-binary @$T/big_json.json)" 413
eq "analyze 413 body" "$(body)" '{"error":"payload_too_large"}'
newip; eq "analyze chunked body > 2 MB -> 413" "$(req $PA "$(url $PA /api/analyze-logs)" -H "$AUTH" -H "$CTJ" -H 'Transfer-Encoding: chunked' --data-binary @$T/big_json.json)" 413
newip; eq "analyze malformed JSON -> 400" "$(req $PA "$(url $PA /api/analyze-logs)" -H "$AUTH" -H "$CTJ" -d '{bad')" 400
eq "malformed JSON body" "$(body)" '{"error":"invalid_json"}'
newip; eq "analyze errors as string (no crash) -> 200" "$(req $PA "$(url $PA /api/analyze-logs)" -H "$AUTH" -H "$CTJ" -d '{"errors":"E02","logs":"x"}')" 200
newip; eq "analyze errors with odd JSON values (no crash) -> 200" "$(req $PA "$(url $PA /api/analyze-logs)" -H "$AUTH" -H "$CTJ" -d '{"errors":[{"toString":"x"},null,5,["a"]],"logs":[{"valueOf":1},"line"]}')" 200
newip; eq "server still alive after odd JSON" "$(req $PA "$(url $PA /api/health)")" 200
newip; eq "analyze nothing to analyse -> 400" "$(req $PA "$(url $PA /api/analyze-logs)" -H "$AUTH" -H "$CTJ" -d '{"errors":[],"logs":"  "}')" 400
mockreset
newip; eq "primary 400 -> no fallback, 502" "$(req $PD "$(url $PD /api/analyze-logs)" -H "$AUTH" -H "$CTJ" -d '{"logs":"x"}')" 502
eq "primary 400: one upstream call" "$(mockcalls | python3 -I -c 'import json,sys;print([c["model"] for c in json.load(sys.stdin)])')" "['mock-fail400']"
nre "upstream error text not returned" "$(body)" 'UPSTREAM-SECRET|quota|12345'
mockreset
newip; eq "same model configured twice -> single call, 502" "$(req $PE "$(url $PE /api/analyze-logs)" -H "$AUTH" -H "$CTJ" -d '{"logs":"x"}')" 502
eq "same model: one upstream call" "$(mockcalls | python3 -I -c 'import json,sys;print(len(json.load(sys.stdin)))')" 1
mockreset
newip; eq "primary 429 -> fallback 200" "$(req $PF "$(url $PF /api/analyze-logs)" -H "$AUTH" -H "$CTJ" -d '{"logs":"x"}')" 200
re "fallback modelUsed" "$(body)" '"modelUsed":"mock-ok"'
newip; eq "no GEMINI_API_KEY -> 503" "$(req $PG "$(url $PG /api/analyze-logs)" -H "$AUTH" -H "$CTJ" -d '{"logs":"x"}')" 503
mockreset
newip; eq "single configured model works (J)" "$(req $PJ "$(url $PJ /api/analyze-logs)" -H "$AUTH" -H "$CTJ" -d '{"logs":"x"}')" 200
eq "API key sent upstream only to the mock" "$(mockcalls | python3 -I -c 'import json,sys;print(all(c["hasKey"] for c in json.load(sys.stdin)))')" True
if [ $SLOW = 1 ]; then
  PS=$(freeport); start SL "$PS" ADMIN_TOKEN="$TOKEN" "${MOCKENV[@]}" GEMINI_MODEL=mock-hang GEMINI_FALLBACK_MODEL=mock-ok
  newip; OUT=$(curl -s --noproxy '*' -m 120 -o $T/b -w '%{http_code} %{time_total}' -H "CF-Connecting-IP: $IP" -H "$AUTH" -H "$CTJ" -d '{"logs":"x"}' "$(url $PS /api/analyze-logs)")
  re "primary hangs -> timeout 45 s then fallback 200" "$OUT $(body)" '^200 4[5-9]\..*mock-ok'
fi

echo "== deploy: the clean step never removes ./uploads (directory or symlink)"
CLEAN=$(grep -E '^\s*run: git clean ' "$REPO/.github/workflows/deploy.yml" | sed -E 's/^\s*run: //; s/\s+$//')
eq "deploy.yml has exactly one clean step" "$(grep -cE '^\s*run: git clean ' "$REPO/.github/workflows/deploy.yml")" 1
re "deploy clean step keeps ignored files (no -x) and excludes uploads" "$CLEAN" '^git clean -fd -e uploads$'
GI=$T/gi
mkrepo() { # mkrepo <gitignore file>: fresh repo, one tracked file, the given .gitignore
  rm -rf "$GI" && mkdir -p "$GI/outside" "$GI/repo" && cp "$1" "$GI/repo/.gitignore" && echo x > "$GI/repo/a.txt" &&
  git -C "$GI/repo" init -q . && git -C "$GI/repo" add -A && git -C "$GI/repo" -c user.email=t@example.invalid -c user.name=t commit -qm init
}
gclean() { (cd "$GI/repo" && eval "$1 -n") | tr '\n' ';'; }
grep -v -E '^\s*/?uploads/?\s*$' "$REPO/.gitignore" > "$T/gitignore.no-uploads"
for setup in 'mkdir uploads && echo b > uploads/firmware.bin && touch uploads/.firmware-1-ab.tmp' \
             'ln -s ../outside uploads && echo b > ../outside/firmware.bin' \
             'ln -s ../outside/missing uploads'; do
  mkrepo "$REPO/.gitignore"; (cd "$GI/repo" && eval "$setup" && echo j > junk.txt && mkdir jd && echo j > jd/x)
  OUTP=$(gclean 'git clean -fd'); OUTD=$(gclean "$CLEAN")
  nre "repo .gitignore alone keeps uploads [$setup]" "$OUTP" 'uploads'
  nre "deploy clean keeps uploads [$setup]" "$OUTD" 'uploads'
  eq  "deploy clean still removes untracked files [$setup]" "$OUTD" 'Would remove jd/;Would remove junk.txt;'
  mkrepo "$T/gitignore.no-uploads"; (cd "$GI/repo" && eval "$setup")
  nre "deploy clean alone (no .gitignore rule) keeps uploads [$setup]" "$(gclean "$CLEAN")" 'uploads'
done
mkrepo "$REPO/.gitignore"; (cd "$GI/repo" && mkdir data && echo b > data/firmware.bin && touch data/.firmware-1-ab.tmp)
eq "UPLOAD_DIR=./data inside the checkout with an upload is kept" "$(gclean "$CLEAN")" ''
eq "no tracked path named uploads" "$(git -C "$REPO" ls-files | grep -ciE '(^|/)uploads(/|$)')" 0

echo "== no stack traces / paths in any response body seen"
nre "no node_modules path or stack in error bodies" "$(cat $T/b)" 'node_modules|    at |/tmp/'

echo
echo "RESULT: $PASS passed, $FAIL failed"
[ $FAIL = 0 ]
