# Re-verification r3-web (dashboard round 3, commit cc260c8; branch tip feb4640)

Scope: work order `fix/orders/order-r3-web.md` (SPEC A21), items W3-1 .. W3-5. Files: `PROJECT_CURRENT/Tools/index.html`,
`review-handoff/web/harness/**`. `git diff cc260c8 feb4640` is empty for both paths, so the tip holds exactly the round-3
state; the round diff is `git diff d44718f cc260c8`. Working tree clean; `mask_fuzz.js` is tracked. Repository not
modified; all experiments under `fix/review2/work/reverify-r3-web/` (harness copy in `harness/`, d44718f page in `old/`
and `mut/OLD_page`, probes in `probes/`, own fuzz in `node/`, mutant runner `tools/vmut_rv.py` = the engineer's
`vmut3.py` with my work directory + 7 own mutants XA..XG, outputs in `out/` and `mutout/`).

## Verdicts

| Item | Verdict | Evidence |
|------|---------|----------|
| W3-1 console masking of `set wifi` | FIXED | `maskSecrets` = `/^(set wifi +)("[^"]*"\|"\|[^\s"]\S*)([\s\S]*)$/i`, mask when the rest has a non-blank or the name is a lone `"`. Checked against the sketch: `handleCommand` (trim, lower-case keyword, `cmdArg` needs a blank after `set wifi`, `off`/`disconnect` on the lower-cased argument, quoted name up to the next `"` with the password directly after it, unquoted name up to the first blank, leading blanks of the password removed) and `rxEcho` (closed quoted run / lone quote / run without blanks; mask when anything follows or unterminated). Page inputs are always `normCmd` output (one blank after `set wifi`). Own differential fuzz `node/mask_diff.js` (independent ports of rxEcho and handleCommand, 400,000 lines incl. upper case, several blanks, tabs, `off`/`disconnect` fragments, quotes inside names, empty `""`): current page 0 lines with a password character, 0 differences from the firmware's own echo; page of d44718f 11,844 leaks. Harness `node mask_fuzz.js`: current 295,149 lines, 0 / 0, exit 0; d44718f 20,757 leaks / 22,532 differences, exit 1. Probe q1: now 5/0 (`TX -> set wifi "Net" ****`, `"My Net" ****`, `Plain ****`, `set wifi off` readable), d44718f 4/1. s35 on the d44718f page: 50 pass / 4 fail (the 4 new checks), now 54/0. Other places (read): every console / toast path that shows a typed command uses `maskSecrets` (drainQueue TX line, non-ASCII toast, SIM TX line, "Chưa kết nối ECU" toast); STOP-lane and hold-drop logs only carry STOP / fuel commands; the advanced line has no history and clears the field after sending; `localStorage` only holds the two auto-scroll flags; `aiRedact` unchanged (masks to the end of the line, q1 "AI payload" check passes). |
| W3-2 starter-only step during a BUSY episode | FIXED (test gap, see N-r3-1) | Code: the starter-only branch keeps the `updateStarterFromSlider` send unchanged and only moves the toast into a `DUAL_CONFIRM_MS` timer: refusal of `starter` since t0 -> no extra toast; `busyAtStartS` (captured at the send) or `link.busyOpenedAt >= t0` -> busy text in the round-2 wording; else "chỉ tăng Đề (N µs) ..."; no toast without a writer (sendCmd's "Chưa kết nối ECU — lệnh ... chưa được gửi" appears). No command added, removed or repeated (diff read). Probe q4: now 1/0 (toast "⚡ ĐỒNG BỘ: cổng serial ECU đang bận - lệnh Đề có thể CHƯA được thực hiện ..."), d44718f 0/1. s31 on the d44718f page 51/4 (exactly the four W3-2 checks), now 55/0. Own mutants XE (timer 0 ms) and XF (refusal keyword `pump`) killed. Own mutant XD (busy state read at toast time, `link.busyOpen`, instead of at the send) SURVIVES s31 (55/0); my probe `probes/x1_starter_only_short_episode.js` (episode open at the send, closed by EV:RX_BUSY before the toast) passes 3/3 on the current page and fails 3/3 on XD -> the page is right, the harness does not pin that sub-case for this branch. |
| W3-3 pins (s37 / s31) | FIXED | Re-run of the verifier's mutants against the new scenarios: V5 (bootLineAt from every line) killed by s37 part 7 (boot loop); V6 (no hideLinkLost in the starting state) killed by part 8; V11 (`NVS: ` broad) killed by part 4 (2 fails); V20 (busyOpen not reset by connect) killed by the s31 reconnect part. No page change needed (V20 is conservative: the old page passes that check). |
| W3-4 pins (s33 / s31) | FIXED | Re-run: V30 (no 3-min limit), V31 (refusal does not drop the request), V34 (button does not note the request), V35 (cause missing in the "EGT sau khởi động" branch), V61 (hint ignores purge), V62 (A05 short hint), V63 (any `WIFI:` line ends the time-out state): all killed. EV:A05: `hotHint(true)` is intended - after `alloff` the starter and IGN are off and there is no purge, so the hot warning with the button is shown; the pin matches the code. The engineer's results for V32, V33, V37 (killed) not repeated. |
| W3-5 loopback `localhost.` / `0.0.0.0` | FIXED | `isLoopbackHost` strips one trailing dot and accepts `0.0.0.0`; used only for the warning box and the warning toast of "Dùng máy chủ này" (the URL is still sent; nothing refused). s33 table extended (12 old rows unchanged + 8 new, incl. negatives `localhost.example.com.`, `0.0.0.1`, `ecu.example.`). Own mutant XG (`/^0\./` as loopback) killed. |

## Mutation checks run by me

| Mutant | Scenario | Result |
|--------|----------|--------|
| XA always mask (also `set wifi off` / open network) | s35 | killed (52/2) |
| XB regex without `i` (upper-case keyword) | s35 | killed (52/2) |
| XC shows the first 3 password characters | s35 | killed (50/4) |
| XD starter-only busy check reads `link.busyOpen` at toast time | s31 | SURVIVES (55/0); killed by probe x1 (0/3) |
| XE starter-only toast without the 0.7 s delay | s31 | killed (54/1) |
| XF starter-only refusal check on `pump` | s31 | killed (54/1) |
| XG `0.x.x.x` taken as loopback | s33 | killed (71/1) |
| V5, V6, V11 | s37 | killed (23/1, 23/1, 22/2) |
| V20, V61, V62 | s31 | killed (54/1 each) |
| V30, V34, V63 | s33 | killed (71/1, 70/2, 71/1) |
| V31, V35 | s33 | killed (71/1 each) |
| page of d44718f | s31 / s35 | 51/4 / 50/4 - the new W3-2 / W3-1 checks fail |

## Changed assertions (harness)

Removed or rewritten lines in `git diff d44718f cc260c8 -- review-handoff/web/harness`: four README table rows
(extended), header comments of s33 / s35 / s37 (extended), the s33 loopback table (same first 12 hosts and expected
values, 8 rows added: stronger) and the s37 part-4 line list (one more runtime line `NVS: Saved ...`: stronger). No
assertion weakened. Wording of the added comments / test names is neutral (no review ids, no scratchpad references).

## Regression hunt

- STOP / heartbeat / energising paths: not edited (only `maskSecrets`, the toast part of the starter-only branch of
  `adjustDual`, `isLoopbackHost` and one comment changed in index.html). Protocol strings unchanged.
- W3-2 side effects (all on the safe side): toast now 0.7 s after the key; no "chỉ tăng Đề" without an open port; with
  rapid presses each press still gets its own toast; a starter refusal or a BUSY refusal of the starter itself
  suppresses the extra toast (the refusal toast explains). A USB loss inside the 0.7 s window can still give "chỉ tăng
  Đề" (same as the both-controls branch; not energising).
- W3-1: the TX line, toasts and SIM line all receive `normCmd` output, so the one-blank assumption of the regex holds.
- Docs: `PROJECT_CURRENT/README.md` already describes the delayed toast, the busy text and the loopback names
  (l. 279-283, 536).
- Known and unchanged (engineer's open issues, not regressions): a Wi-Fi dialog pick of an open network named `off` /
  `disconnect` sends `set wifi off|disconnect` (pre-existing); `[::]` not treated as loopback; OTA_LOOPBACK_WARN does
  not name 0.0.0.0 (documented in README l. 536).

## New findings

N-r3-1 (low, test gap, page correct): s31 does not pin that the starter-only branch takes the BUSY state at the send
(`busyAtStartS`). Mutant XD (`if (link.busyOpen || link.busyOpenedAt >= t0)`) passes s31 55/0; with it, a starter
command dropped in an episode that closes (EV:RX_BUSY) within 0.7 s would be reported "chỉ tăng Đề (N µs)". The current
page handles that case (probe x1 3/3). Fix (harness only): add to s31 the starter-only twin of part A (episode open when
the step is sent, closed before the toast) - `probes/x1_starter_only_short_episode.js` is ready to copy.

## Suites

- Dashboard harness, complete run from a copy of the harness (`ECU_REPO` = repository at feb4640, `ECU_BOOT_APP0` =
  core 3.3.11 boot_app0.bin, `nice -n 10`, 12:09:31-12:25:26 UTC, a mutant runner in parallel): TOTAL 1008 pass,
  0 fail in 37 scenarios, ALL PASS, exit 0 (`out/full.txt`). 985 / 37 before the round.
- `node mask_fuzz.js`: exit 0 (295,149 lines, 0 / 0).
- Firmware compile, host tests, server check: not run (lead's note: r3-web needs none; no firmware or server file changed).

## Log
- W3-1: mask_diff 400k lines 0 leaks / 0 echo differences (d44718f 11,844); mask_fuzz 0/0 (d44718f 20,757/22,532); q1 5/0 (old 4/1).
- W3-2: q4 1/0 (old 0/1); x1 3/3 (XD 0/3).
- full run 1008/0 in 37.
- batch 1: XA XB XC XE XF XG V5 V6 V11 V20 V62 V34 killed; XD survives; old page s31 51/4, s35 50/4.
- batch 2: V61 V63 V30 V35 V31 killed (out/batch2.log).
- Status: DONE.
