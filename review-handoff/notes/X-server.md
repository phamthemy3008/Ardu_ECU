# X-server notes (server group, fix-up round) - DONE
Base commit 775d300. Changed: server.js (AI_SYSTEM_PROMPT only, lines ~569-631), .env.example (OTA URL comment),
review-handoff/server/check.sh (new assertions; one W07 assertion updated). Firmware route unchanged.

## Item 1 S-A1 + contract-4 (fixed)
Prompt rewritten from the code (EgtGuard.h, RpmV2.h, sketch emergencyStop/refuse/OTA, index.html advCmd/aiRedact).
Scratch copy of the prompt: fix/srvwork/prompt.txt. 10 statements corrected (E02 2-of-3, E03 three rules + UNCONFIRMED,
E06 untrusted+AMBIG/pair half limit, E07 trusted + fast rule, W07 incl. SIG=OK+UNTRUSTED, RNOISE full set, RPM meaning,
W08/TRIP2, NO_ROTATION definition, PEGT=EGT w/o gradient) + additions: stop table A14a/A15c, alloff family no purge,
button press/hold/held-LOW, BUSY/RX_BUSY, OTA_BUSY, OTA (empty URL, NO_URL, NO_MD5, CHANGED, UNVERIFIED older, tokens,
refusals, use-this-server), reconnect DTR/RTS caveat, dashboard actions (stop buttons on press, hot banner coolstop,
ACK, thresholds panel, advanced command line w/o energising commands), mask placeholders, never force / bypass.
check.sh: 39 new has-assertions + 11 hasnt for old statements; W07 assertion text updated (statement corrected).
Negative control: CHECK_REPO copy with 775d300 server.js -> 65 FAIL (all new prompt assertions + route ones below).

## Item 2 S-A2 (no defect; assertions added)
New check.sh block "ECU check": HTTP/1.0 GET with ESP32HTTPClient headers -> 200, x-MD5 32 lower hex = body, Content-Length,
no Transfer-Encoding, no Location, application/octet-stream; own md5 -> 304 with x-MD5, empty body; HTTPUpdate headers
(ESP32-http-Update, x-ESP32-mode etc.) -> 200 / 304. All pass on current route. Mutated route (no x-MD5, no 304) -> fail.
.env.example: comment with the URL path /firmware.bin for `set ota url`.

## Item 3 S-A3 (not a defect)
compile-firmware.yml timeout-minutes 45; tests/host/run.sh measured 65-76 s (fix notes), + 2 compiles ~4 min each.

## Suites
check.sh fast: 435/0. check.sh --slow: run 1 436 PASS-target had 2 FAIL (413 test got curl code 100: client race with
Expect: 100-continue under machine load, unrelated to the prompt); run 2: 436 passed, 0 failed. node --check OK.
