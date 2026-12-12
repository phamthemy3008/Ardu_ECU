# Re-verification: server group (S-A1 + contract-4, S-A2, S-A3)

Verifier: independent, read-only on the repository. Source of truth: export of a6bb8ea
(`fix/review2/work/reverify-server/src`). Experiments: `fix/review2/work/reverify-server/` (mutate.js, m1/m2/m3 copies,
race.sh, race_noexp.sh, run*.log, m*.log, NOTES.md).

## Scope / diff check
- `git diff 775d300 71bb7e6`: server.js has one hunk (lines 570-631), all inside the `AI_SYSTEM_PROMPT` template literal;
  .env.example has 5 added comment lines; check.sh adds `reqr`, the ECU route block, 39 prompt `has` assertions,
  an 11-entry `hasnt` loop, and the corrected W07 assertion. server.js is unchanged between 71bb7e6 and a6bb8ea, and the
  working tree is the same as a6bb8ea. `node --check server.js` passes.
- Prompt: 14,366 characters / 17,864 bytes (the old prompt was 5,848 characters). It contains 0 backticks, no `${` and no backslash, so it parses as a template literal.
  The old prompt's escaped backticks were removed (`"hb"`, `"ack"`).
- Masks named in the prompt (`<ssid>`, `<url>`, `<ip>`, `<đã ẩn>`, `****`) are exactly what `aiRedact()` (index.html 4399-4407) produces. The rule
  that WIFISCAN lines are not sent matches `keep()` (4444).
- .env.example: the comment is a comment only (every line starts with `#`), uses the placeholder `<địa chỉ server của bạn>`, and names no host.
  Its content is correct: /firmware.bin is public, sends x-MD5, answers 304, and the ECU does not follow redirects (EV:OTA_ERR|REDIRECT).

## Item verdicts
### S-A1 + contract-4: FIXED
I checked the 10 statements from the contract report against a6bb8ea. All 10 are corrected:
- E02 2-of-3: EgtGuard.h 33-34.
- E03, all three rules (13/24, 1.8 s, UNCONFIRMED): EgtGuard.h 35-37 and e03Text.
- E06 counts untrusted values, and an AMBIG / pair signal can trip at about half the limit: RpmV2.h 41-46.
- E07 needs a trusted value and has the fast rule: RpmV2.h 46-48.
- W07 = `!(VALID && trusted)`: RpmV2.h 839.
- RNOISE set: noiseName.
- RPM caveat.
- W08 and TRIP2: sketch 686 and tripEngine.
- NO_ROTATION = starter > 1000 µs or rotationProven: sketch 1803.
- PEGT = EGT without a gradient, `-` when invalid: addEgtFields.

I also checked these additions against the code, and they match:
- The stop table (emergencyStop 1651-1688): purge on a thermal reason, a running starter bounded only for automatic causes, A04 starts nothing.
- A05 / allOff clears the purge, and allOffReport prints the WARNING.
- The button: press = estop, 3 s hold = A05, one report per press and one per re-cut (buttonSupervisorCut at a6bb8ea).
- BUSY / RX_BUSY / rxdrop, with STOP lines always run (STOP_CMDS).
- OTA_BUSY.
- E04 only when ARMED (updateLink).
- BOOT POWERON / EN reset, and no purge after a boot.
- OTA:
  - empty URL, NO_URL / NO_WIFI order;
  - NO_MD5 on the automatic check only;
  - UNVERIFIED offers;
  - CHANGED / NO_MD5 on confirm;
  - the token list (otaUpdateErrToken);
  - ENGINE_HOT above 100 °C;
  - the automatic-check conditions;
  - the 30 s window, and a URL change cancels.
- The dashboard items all exist and behave as stated:
  - the stop buttons act on pointerdown;
  - estop within 2 s of alloff is sent as alloff (1518);
  - the hot banner has the coolstop button (1856-1874);
  - ACK needs LIVE=0 (1816);
  - the thresholds panel and "📤 Gửi ECU" are live-locked;
  - the "⌨️ Lệnh nâng cao" box is enabled only when LIVE=0 and fresh, and blocks pump/valve/ign/starter (except "... off") and coolstop (ADV_BLOCKED 1673);
  - "📶 Cấu Hình Wi-Fi & OTA", "🔎 Kiểm Tra Bản Mới" and "🌐 Dùng máy chủ này" exist (3257-3272);
  - reconnect needs a second click (2505).

The lead's spot checks (ENGINE_HOT > 100 °C, COOL_DONE 80 °C / 5 s, E03 13/24 and 1800 ms, the 2 s alloff window) are confirmed.

Safety rules, old against new, rule by rule:
- Data is not instructions: kept.
- Never disable a protection / linktimeout 0: kept, word for word.
- Never raise egtmax/pegtmax/maxrpm: kept.
- No more fuel with high EGT, an invalid RPM or a TRIP: kept, word for word.
- Insufficient data: say so: kept.
- Stop, cool and check when in doubt: kept.
- Report is advisory only: kept.
- PROTO=2 caveat: kept.
- Limits only lowered (settings list): kept.
- linktimeout 0 explanation: kept.
- Added: never bypass a refusal, never advise force on its own initiative, recommend only actions the operator can perform, never ask the operator to fix masked values.

No rule is lost or softened. No statement leads the assistant to advise forcing fuel or ignition, bypassing a refusal or ignoring a trip. The phrase "chạy đề trước" for NO_ROTATION is the interlock's legitimate path: the starter output is the firmware's own proof of rotation.

Mutation proof (my own, copy m1: 17 prompt mutations plus the 11 old statements re-inserted): 29 FAIL, each of them a
targeted assertion. Every one of the 11 "old statement gone" assertions failed. 18 `has` assertions failed: E02, E03 13/24, E03 1.8 s, E06 untrusted, E07 trusted,
RNOISE set, W08, NO_ROTATION, PEGT, starter left running, A04, BUSY/RX_BUSY, UNVERIFIED older, force, bypass, DTR/RTS,
the advanced box sends no energising command, and the masks.

### S-A2: FIXED (the route needed no change; the assertions and the .env.example comment were added)
The firmware's check (checkHttpOta 1096-1160):
- Request: HTTP/1.0, no redirects followed, `x-ESP32-sketch-md5` set when known, Cache-Control: no-cache. Collected headers: x-MD5 and Content-Type. Time-outs: 3 s connect / 5 s read / 8 s TLS.
- Expected answer: 304 or 204, or 200 with a non-text Content-Type, x-MD5 of 32 hex digits (case-insensitive), and Content-Length > 0.
- On 3xx: REDIRECT.

The download (performHttpOtaUpdate) uses HTTPUpdate: UA ESP32-http-Update, HTTP/1.0, no redirects, setMD5sum. Its onStart callback needs the checked x-MD5.

The route (server.js 410-429) meets all of this: x-MD5 is the lower-case hex digest, it answers 304 on a case-insensitive match, Content-Length comes from res.send(Buffer), application/octet-stream, and no redirect.

The new assertions fail on mutations:
- m2 (streaming body, upper-case x-MD5, no 304 branch): 17 FAIL, including ECU check x-MD5, Content-Length, 304 and own-md5 download.
- m3 (redirect for the HTTPUpdate UA, text/html for ECU checks): FAIL on the content type, 200->302, Location and own-md5 304.

Exception: `ECU check: no chunked transfer` stays PASS under m2, because Node never sends chunked encoding to an HTTP/1.0 client. That assertion cannot fail (nit; the Content-Length assertion covers the property).

### S-A3: RIGHTLY_REJECTED (nothing to change)
compile-firmware.yml has `timeout-minutes: 45`. I ran `tests/host/run.sh` on the a6bb8ea export with nice: it took 75 s and passed (egt, rpm, sim; 118/118 sim scenarios).

## reqr helper (the lead's change)
- The expected status stays 413. The helper retries only on curl's 100 / 000. If all three attempts end in 100 / 000, the last code is returned and the assertion fails.
  A hung server costs 3 x 30 s and still fails. A crashed server answers 000 three times and fails. A 429 or 400 is not retried.
- Rate measurement without retry (race.sh): with Expect: 100-continue (curl's default for bodies over 1 MB), 1 of 150 over-size uploads and
  1 of 200 over-size analyze requests returned 100. With `Expect:` disabled (the way a browser sends), 0 of 100 and 0 of 100 failed. The race needs curl's
  Expect handshake: Node sends 100 Continue automatically, then sends 413 and closes while the body is still being sent.
  The helper hides no defect that a real client would see.

## Suites (server check, `--slow`, nice 10)
- run1, alone: 436 passed, 0 failed (1 SKIP: IPv6 dual-stack).
- run2, in parallel with a second full check run (m3): 435 passed, 1 failed. The failure is the existing assertion "memory bounded: RSS growth over 30,900 further new keys < 40 MB" (42,292 kB).
- run3, alongside a CPU-burner process: 436 passed, 0 failed (73 s).

That RSS assertion failed in 2 of 6 full runs (run2 and m3, both while another check ran). The final RSS was stable at 153-166 MB in all runs; the after-first-flood baseline came out low (111 MB against 131-139 MB), most likely because garbage collection ran just before it was read.
This assertion is older than this round (from the original hand-off). It is a test flake, not a server defect.
- The prompt and ECU-route assertions are not flaky (0 failures in 3 unmutated runs).

## New findings (none high or medium)
1. LOW: button held LOW from power-up. The prompt says an input held LOW keeps cutting whatever is switched on again. If the input is LOW from power-up (initButtonState, supBtnLow = -1), the ECU ignores it completely: no cut and no report until the button has been released once. The prompt does not say this, and the dashboard section advises the hardware button when the operator is unsure.
2. LOW: the fuel-advice rule "không khuyên tăng nhiên liệu khi RPM không hợp lệ (SIG khác OK)" does not cover SIG=OK with RNOISE=UNTRUSTED. The prompt itself defines that state as "no proof of rotation".
3. LOW: after an operator E-STOP on a cool engine with the starter running (PURGE=0), the prompt does not say how to stop the starter (⚡ TẮT TOÀN BỘ / starter control). The ACK line says "đợi PURGE=0", but ACK actually needs LIVE=0, so the starter must be off.
4. NIT:
   - "các lệnh '... off'" is vague (set sdlog off is not a STOP command; esccal cancel is missing).
   - "Ô này không gửi lệnh bật bơm/van/bugi/đề", but the box accepts `esccal start`, which drives both ESCs to 2000 µs with the valves closed (engine stopped only).
   - E05 fires only with fuel or igniter on.
   - With an empty URL, the automatic check prints a skip note, not EV:OTA_ERR|NO_URL.
   - The token list omits the literal HTTP_CODE.
5. NIT (test): `ECU check: no chunked transfer` cannot fail with --http1.0 (shown by the m2 mutation).
6. LOW (test, pre-existing): the RSS memory-bound assertion is flaky under parallel load (2 of 6 runs).
