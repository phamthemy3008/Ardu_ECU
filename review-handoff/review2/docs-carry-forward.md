# Documentation carry-forward list (lead) — items that the docs must state, collected over all fix-up rounds

Source of truth is always the code at the branch tip; every line below was true when written — check it again.
Wording rule for repository files: describe neutrally what the software does and what the limits are; no review
history, no round or finding ids, no host names, no personal data.

## A. Stop button (hardware button on the ECU)
1. The supervisor (timer on the second core, every 50 ms) samples the button itself: one sample = 4 reads at about
   0 / 60 / 99 / 177 us, LOW only if all four are LOW; two consecutive LOW samples with fuel or igniter on -> valves,
   igniter off and pump ESC to the safe value, whatever the main loop does. The starter is left as it is (cooling).
   Latency: about 100 ms after the press plus contact bounce (measured bound 106.8 ms in the simulation sweep).
2. One E-STOP report per physical press (`-> [BUTTON]`, EV:A03 / A04), plus one more for each cut of something that was
   energised again while the button stays pressed. 3 s hold -> ALL-OFF (EV:A05), timed from the cut when the
   supervisor reported the press.
3. ACCEPTED LIMITS to state: (a) interference that holds the input LOW for longer than about 0.2 ms at two consecutive
   samples stops the engine (one E-STOP report, no ALL-OFF) - recommend an RC filter on the button input and a short,
   shielded or twisted button lead; (b) a button input that is LOW from power-on is NOT a press: the hardware stop is ignored
   entirely (no cut, no report, no 3 s hold) until the input was seen HIGH once; an input that sticks LOW after it was
   HIGH keeps cutting - every attempt to energise is cut and reported as an E-STOP. Bench checklist: before every
   start press the stop button once and expect `-> [BUTTON]`; without that line check button and wiring before
   running. Owner option, NOT implemented: refuse energising commands while the button input is LOW; (c) a HIGH glitch at a supervisor sample while the button
   is held counts as a release (a second report and a later ALL-OFF are possible); (d) the main loop's debounce (one
   read per pass, 30 ms) can alias with periodic interference when loop passes are slow; (e) a button hold that is
   released during a long loop stall gives no ALL-OFF; a release and a new press inside one stall look like one press;
   a hold of 3 s or more that is released during a stall covering the 3 s mark gives no EV:A05; (f) under a held,
   already reported button, a cut of something energised again is not reported when the operator's own off command is
   handled in the same loop pass; (g) when the loop's output write and the supervisor's cut cross, a cut output can
   carry a pulse of about a microsecond.
4. Operator E-STOP on a cool engine no longer stops a running starter (E-STOP purge decision table) - state the table.
5. (round 5) One E-STOP report per press also when a command handled in the same loop pass was switched off by
   the cut. ACCEPTED: ERR:E05 can appear twice for one stall, or follow a button report after a stall of more
   than 0.8 s (rare timing; harmless: everything is already off). Pump ESC: when the loop's write and the cut
   cross, at most one 50 Hz frame can still carry the earlier pulse width; the safe value is always last.

## B. RPM measurement (RpmV2)
1. Supported signal: one pulse per revolution, or two pulses per revolution; with two unequally spaced pulses the
   module recognises the pair pattern. RECOMMENDATION: equal pulse spacing within +-15 % or one pulse per revolution.
2. Limits to state (numbers from the module's tests - re-check against the final header and its test output):
   short disturbances (one extra pulse per period for up to 80 ms) are ridden through; longer or recurring bursts can
   end in E06 / E07 (conservative); a signal that was acquired at half speed (every second pulse missing from the
   start) cannot be recognised from intervals alone - compare the displayed RPM with an independent tachometer at
   commissioning; `set ppr` must match the sensor; steady rising-edge bounce at 15-30 % of the period reads 2 x with
   ppr 2 (never VALID, W07, trip at about 0.53 x limit).
3. Telemetry / protocol: shape PAIR, RNOISE states, EV:W07 / W08, E06 / E07 texts incl. AMBIG / UNTRUSTED.
4. Third round of the module (header at the commit after a9ad545; numbers from the engineer's acceptance runs, to be
   re-checked against the independent verification report reverify-r3-fw-rpm.md before they go into the docs):
   a. `set ppr 2` (owner decision, to state prominently): the value of a pulse pair counts for over-speed from its
      first sighting, and two sightings above the limit within 1.5 s trip E06. Benefit: a real second pulse that is
      only seen now and then, or appears during a fast acceleration, cannot hide an over-speed. Cost: on a healthy,
      evenly spaced signal above HALF the limit a disturbance that adds one extra pulse per period can stop the engine
      with E06 (test grid: bursts of 10 / 20 ms never, 30 ms 1-2 %, 50 ms about 20 %, 80 ms about 45-55 % of runs; two
      50 ms bursts 1-1.5 s apart: 16 of 40). Never a wrong VALID, never E07 from it. Below half the limit: no E06.
      Text for the docs: "Use ppr 2 only with a clean second pulse verified on a scope at several speeds; otherwise
      keep ppr 1." With ppr 2 an over-limit second pulse seen at ONE evaluation only and not again within 1.5 s does
      not trip (the first train alone then reads half speed: the under-read risk of ppr 2 stays).
   b. ppr 1: a disturbance below half the limit no longer locks the reading at half speed / ends in E07 (noise lead-in
      E07 466 -> 0 of 1200 runs). Above half the limit a random-phase extra pulse that forms a regular 2 x train trips
      E06 at about half the limit (documented fail-safe of ppr 1, 3 of 120 noise runs at 0.66 x limit).
   c. A doubled reading is taken as a real change only when the reference is recent AND low: below about 38,700 RPM a
      doubling within 250 ms is physically reachable (150,000 RPM/s), so at low speed a pair can still become the
      reference.
   d. A burst followed by a mid-period extra pulse lasting >= 800 ms in total counts as a fact and ends in LOST / E07
      (fail-safe; same order of magnitude as before). ppr 2: bursts with the extra pulse at 46-54 % of the period can
      still end in E07 (20 of 33,600 grid runs).
   e. Known and unchanged (also in the header before this round): two short bursts within 700 ms while the engine
      accelerates at >= 30,000 RPM/s can trip E06 at about half the limit (5 of 10 runs at 30k RPM/s). Decide after the
      verification whether this needs an order or only a line in the docs.
   f. tests/host/rpm/mutate.sh now takes about an hour with two jobs (171 seeded defects); RPM_POLICY_ONLY=name,name
      runs only the named policy tests.

## C. EGT
1. `FAULT=UNCONFIRMED` when no sample is confirmed; E03 rules (three), E03 always purges with `EV:A03|EGT=ERR`.
2. EV:A04 text versus power-on with an invalid EGT; the help line omits two thermal conditions (carry-over from the
   dashboard verification).
3. Grounded thermocouple / glow plug wiring notes (HW_DECISIONS.md): glow plug one pole to ground, thermocouple two
   wires, grounded junction type - keep what the hardware document says.

## D. Serial protocol / commands
1. `ERR:REFUSED|BUSY` (a command that cannot run now), `RX_BUSY`, telemetry fields `txmin` / `rxdrop`, STOP always
   first; a flood of mixed STOP commands keeps a loop pass at or below 60 ms.
2. `esccal start` from the command line; pump command refused with both valves closed; pump ramp default.
3. WIFISCAN list with %XX-encoded names; SSIDs with non-ASCII characters or `"` are refused by the dashboard.
4. A14 a row 2 residual: a reset by the EN pin reads as POWERON.

## E. Update over the network (OTA)
1. Default update URL is empty; `set ota url <url>` must point to a path that answers without login or redirect and
   sends `x-MD5` (200) or 304 when `x-ESP32-sketch-md5` equals the file's MD5; the server's `/firmware.bin` does this.
2. If the server sits behind an access proxy with login, the firmware path must be exempt from the login or the ECU
   cannot update (state as a deployment note without naming any host).
3. Refusal order: NO_URL before NO_WIFI; refused while hot (ENGINE_HOT above 100 C) or with an EGT fault; one-time
   clean-up of the earlier default URL; `loadcfg` keeps a URL that the file does not set.
4. Old firmware no longer fills the dashboard's config fields (dashboard verification carry-over).

## F. Dashboard
1. Reconnect never sends commands by itself; second click when the engine was not stopped and cold; stop buttons act
   on press; hot-engine warning with a cooling button; command line never sends energising commands.
2. One-time real-browser check needed for the drop guard (cannot be covered by the headless harness); harness
   scenario s36 needs the full Chromium build.
3. Log analysis masks network names, addresses and URLs before sending.

- Second round of the dashboard (commit d44718f; to be re-checked against reverify-r2-web.md before it goes into the docs):
  a. After connecting, while the ECU prints its start-up lines and before the first telemetry, the page shows
     "ECU ĐANG KHỞI ĐỘNG (khoảng 5 s)" for at most 7 s instead of the link-lost banner; STOP keys work throughout;
     a kept running / hot state is named in the banner; afterwards the usual rules apply.
  b. Advanced command line: `ota confirm force` and `loadcfg` need a second submit within 5 s (same warning texts as the
     buttons); `ota confirm` too while the hot-engine warning is on. Stop words are sent at once as before.
  c. Assistant export / "copy for the assistant": Wi-Fi name and password are masked as a whole (also names with | = or
     spaces); `set wifi off` stays readable.
  d. Wi-Fi time-out chip is cleared by `WIFI: Disconnected` and by an ECU start. A two-step starter / pump action that
     meets a busy ECU ends with the "ECU bận" message (check the telemetry, press again).
  e. "Dùng máy chủ này" on a page opened from localhost / 127.x / ::1 shows a warning: the ECU cannot reach the
     operator's loopback address (the URL is still sent).
  f. Restart banner: after a USB flash / erase from the page or a confirmed OTA update, the matching restart within
     3 min is named as "khởi động lại theo yêu cầu"; any other restart keeps the cause list and the power / noise advice.
  g. Help text and tooltip for RNOISE=AMBIG (E06 uses the pair value: at 2 pulses/rev from the first occurrence, at
     1 pulse/rev when double pulses persist).
  h. Harness: 37 scenarios / 985 checks; the fake ECU follows the firmware for stops (purge above 80 C), heartbeat with
     link time-out 0 (LINK=OFF), CONFIG_DATA format, VER 8.0. Known remaining differences of the fake: no EV:A03/A04
     line on a trip, PEGT=ERR not simulated, the update window never expires.

## G. Server
1. Admin token for upload and analysis, upload checks, rate limits; over-size uploads are answered 413 and the
   connection is closed (a client may see a reset instead of the 413).
2. `.env.example` describes every setting.

## H. Hardware recommendations (bench checklist / known limitations)
1. Auto-reset: capacitor on EN (the EN-pin reset reads as POWERON).
2. RC filter on the stop-button input; button lead short and shielded.
3. RPM sensor: amplifier + comparator with hysteresis for the KMZ10 at 3-4 cm (HW_DECISIONS.md), equal pulse spacing.
4. Nothing of this change-set has run on the real engine: the bench dry-run checklist is the first step (no fuel).

## I. Test suites (README of tests)
1. `tests/host/run.sh`: egt, rpm (unit + policy), sim (118 scenarios, two builds; the sweep forks 3000 cases; about
   1 min 45 s on 4 CPUs); `SIM_UART_ALL=1` shows three known refusal failures by design (name them).
2. `tests/host/rpm/mutate.sh` (about 45 min, MUTATE_JOBS=2): 121 mutants, 7 accepted with reasons.
3. Dashboard harness: 36 scenarios; server check: `review-handoff/server/check.sh --slow`.

## J. Results of the verifications of 13/12 and the lead decisions A20 / A21 (newer than B.4 and F above)

J.1 RPM module (report `reverify-r3-fw-rpm.md`; the suites, both compiles and every number of round 3 were reproduced):
 - `set ppr 2`, false over-speed exposure as a rate (report 4.1): one structured disturbance (one extra pulse per
   period at a stable phase for 10..80 ms) every 5 s while running above half the limit gives about 1-3 false E06 per
   minute; one per second gives 10-28 per minute; below half the limit 0; isolated glitch groups (1 / 3 / 5 pulses of
   30 us, 3-10 per second) give 0 trips at both ppr settings. The docs carry the per-minute figure.
 - ACCEPTED limits (SPEC A20 b), all at `set ppr 2`, all to be written as known limitations:
   (1) half-speed reading (second pulse not seen), the second pulse shows for less than 0.8 s and vanishes: the reading
       returns to half speed, no E06 from that episode (at half-speed reading E06 is blind in every version);
   (2) a pair followed by an evenly spaced train for ever: never VALID, E07 after 1.5 s, E06 keeps working;
   (3) a rare over-read under dense burst noise below half the limit (about +0.01 per minute);
   (4) noise lead-in at 0.20..0.25 x limit (idle) can end in E07 (about 88 % of such lead-ins).
 - Both ppr settings (existed before): two short bursts within 700 ms while the engine accelerates at 30,000 RPM/s or
   more can trip E06 at about half the limit (5 of 10 runs at 30k RPM/s).
 - `set ppr 1`: the idle noise lead-in (4) is being removed by round 4 (SPEC A20 a) - write it from
   `notes/X-r4-fw-rpm.md` once that round is committed; until then b0bfdd4 / a2e18de behave like (4) at ppr 1 too.
 - Recommendation for the owner stays: ppr 1 unless two evenly spaced pulses per revolution are certain; ppr 2 errs
   on under-read (half speed, E06 blind) when one of the two pulses is not seen.
J.2 Dashboard (report `reverify-r2-web.md`): for the operator-visible changes of round 2 use the verifier's corrected
   list in that report (section "Behaviour changes an operator can see", 11 lines) INSTEAD of the engineer's list
   under F. Round 3 (SPEC A21) repairs the console masking of `set wifi "<name>"<password>` (no blank after the
   quote) - do not describe the round-2 state of that as a feature. Accepted: the start-up state can delay the
   link-lost banner up to 7 s when start-up lines were seen and telemetry never comes.
J.3 Server (report `reverify-server2-lead.md`): the assistant prompt is corrected by the lead in a commit of its own
   (E06 / E07 / AMBIG / `set ppr` sentences, second step on the command line, start-up banner, restart causes); the
   docs engineer does not edit `server.js`.

## K. State after the commits of 13/12 (newest: wins over J, B.4 and F where they differ)

K.1 RPM module, `set ppr 1` (commit `85a7fe9`, notes `X-r4-fw-rpm.md`, SPEC A20 a): a pair of pulses whose value is
   1.8..2.2 x a reference set by valid readings is treated as an extra pulse whatever the age of the reference.
   Measured by the engineer in host simulation (the independent verification of this commit is still running -
   if its report `reverify-r4-fw-rpm.md` exists when you write, its numbers win): noise lead-in at idle (0.20..0.28 x limit) that ends in a regular extra pulse at
   35 % or 50 % of the period - E07 in 0 of 960 runs each (before: 627 and 601 of 960), no E06, no wrong VALID,
   VALID again within 0.8 s. Limitation J.1 (4) therefore applies to `set ppr 2` ONLY.
   Cost at ppr 1: a real doubling of the speed that happens entirely inside a noise burst ends in E07 slightly more
   often (499 instead of 492 of the 720 runs of that experiment; the 7 extra runs are in configurations that already
   tripped in 85-95 % of the runs). Starter ramps 1.5k -> 40k RPM at 5k / 15k / 40k RPM/s with bursts and pairs: no
   run got worse (13 of 600 burst runs got better: no long LOST stretch).
   `set ppr 2`: behaviour unchanged; the limits (1)-(4) of J.1 are now written in the header comment of `RpmV2.h`
   and counted by the information rows P18ae / P18af / P18ag of `tests/host/rpm/policy_tests.cpp`.
   Two more notes of the engineer for the known-limitations text: (i) at ppr 2, pulses narrower than `minPulseUs`
   vanish near the limit (a pulse 5 % of a revolution wide lasts 18.6 us at 161k RPM, below the 20 us floor), so the
   floor must be chosen below the real pulse width at the limit - check the value against the code before writing
   it; (ii) on a steep starter ramp (40k RPM/s) the displayed value lags behind the true speed (display only: E06
   is judged on the higher candidate and E07 is not qualified below 30,000 RPM).
   Test numbers at this commit: rpm_tests 49 PASS / 0 FAIL / 1 INFO; policy_tests 100 PASS / 0 FAIL / 7 INFO;
   `mutate.sh` 187 mutants.
K.2 Dashboard (commit `cc260c8`, notes `X-r3-web.md`, SPEC A21). Operator-visible changes of this round:
   - console (also console copy / download and the "Chưa kết nối ECU" toast): `set wifi ...` shows the password as
     `****` in every form the firmware accepts - quoted name with or without a blank before the password, unquoted
     name, unterminated quote; `set wifi off`, `set wifi disconnect` and a name without password stay readable;
   - start sequence, the step that raises starter and pump together while the starter is not turning yet: the toast
     "ĐỒNG BỘ: chỉ tăng Đề ..." appears 0.7 s after the key; when the ECU serial port was busy it is replaced by
     "ĐỒNG BỘ: cổng serial ECU đang bận - lệnh Đề có thể CHƯA được thực hiện ..."; when the ECU refuses the
     starter, or no port is open, only that refusal / "Chưa kết nối ECU" toast appears;
   - "Dùng máy chủ này" in the update dialog: the loopback note and warning also appear when the page was opened
     from `localhost.` (trailing dot) or from `0.0.0.0`.
   Known and left as they are (known limitations of the dashboard): an open Wi-Fi network named `off` or
   `disconnect` cannot be joined from the Wi-Fi dialog (the command means "Wi-Fi off"); `http://[::]:port` is not
   treated as the local machine; the loopback warning text does not name 0.0.0.0.
   Harness at this commit: 1008 checks / 0 failed in 37 scenarios; `mask_fuzz.js` compares the console masking
   with a port of the firmware's `set wifi` parse (see the harness README).
K.3 Server (commit `9764ee5`, notes `X-server3-lead.md`): ten sentences of the assistant prompt were corrected to
   the current RPM module and dashboard; the server check now has 461 checks (1 more is skipped on a machine
   without IPv6). The docs writer does not edit `server.js`; the docs checker re-reads those sentences against the
   code and reports mismatches.

## L. State after the last commits of 13/12 (newest: wins over K where they differ)

L.1 RPM module, independent verification of `85a7fe9` (`reverify-r4-fw-rpm.md`; decision SPEC A22):
   - `set ppr 2`: results identical in 40,000 differential runs against the previous header.
   - `set ppr 1`, 60,000 differential runs: no real E06 lost; false E06 3718 -> 3546; E07 with the signal present:
     163 removed, 36 new (31 of them in runs where the previous header never qualified because its reading was
     locked at 2 x). E06 latency over 12,064 limit crossings: later in 61 (2 of them by more than 100 ms), earlier in
     6, missing 0. Targeted family (a pair at idle, then an acceleration with pulse loss; 5760 runs): later 18 (10 by
     more than 100 ms; worst 35 ms -> 1044 ms), earlier 8.
   - The idle-noise numbers of K.1 were reproduced. The explanation given in K.1 for the 7 additional E07 runs of
     the "doubling inside a noise burst" experiment was wrong: the first candidate after the gap is the real
     accelerated train, which the ppr-1 rule refuses until the reference expires (2 s).
   - Decision A22: the rule stays; its cost is documented (README, ppr-1 paragraph; header comment of `RpmV2.h`).
L.2 RPM module, round 5 (commit `bcb1068`, notes `X-r5-fw-rpm.md`, decision SPEC A23): tests and comments only; the
   header without comments is identical to `85a7fe9`, both firmware images keep their size. New pin P18ah (the
   mutant "ppr-1 doubled train refreshes the reference time" is caught and no longer accepted); information rows
   for known limits at ppr 1, measured on the previous header (`a2e18de`) and on the current code:
   - P18ai: an evenly spaced 2 x train right after noise that outlasted the reference is read as VALID at twice the
     true speed and the reading stays locked - 3 of 96 runs on both (over-read: E06 at about half the limit, E07
     when qualified).
   - P18aj: a pair for 1 s at idle, 1 s later +50k RPM/s to 1.1 x the limit, 10..30 % random pulse loss, 48 runs:
     E06 more than 100 ms late 19 -> 21, more than 1 s late 6 -> 7 (worst 2045 ms on both), no E06 within about 2 s
     3 -> 3. Without loss: 35..38 ms.
   - P18ak: noise during an acceleration to 2.1 x, 180 runs: E07 114 -> 122; the E06 value of the rows that are not
     VALID after the noise is never 0 and never below 0.919 x the true speed.
   Lead measurement that separates the causes (current code, 32 runs per cell, `work-experiments-rpm-r5.zip`,
   `lead_r5rpm/est_pair_vs_loss.txt`): pulse loss alone - E06 at most 63 / 126 / 126 / 409 ms late at 10 / 20 / 30 /
   40 % loss, none missing; with the pair before - no E06 in 0 / 1 / 8 / 23 of 32 runs. The weak spot is a reading
   that is not VALID when the loss sets in (re-acquisition needs 8 loss-free periods in a row). Operator rule in the
   README: with fuel on and `SIG` other than `OK`, overspeed protection is not guaranteed.
   Test numbers: rpm_tests 49 PASS / 0 FAIL / 1 INFO; policy_tests 101 PASS / 0 FAIL / 10 INFO. `mutate.sh` at
   `85a7fe9` (lead, clean clone): 187 mutants, 173 killed, 14 accepted with a reason, 0 survived; since `bcb1068`
   the mutant B06 is no longer on the accepted list (caught by P18ah). Complete run at the final code: in progress
   when this section was written - see `README.md` of this directory for the result.
L.3 Documentation (commits `54583d1`, `1ef4325`, `cb51cf5`): writer's notes `notes/D2.md`, checker's report
   `review2/docs-check.md` (28 corrections in the documents). Code-side mismatches the checker reported, all low:
   (1) assistant prompt, AMBIG sentence and (2) product name in comments / `.env.example` - fixed in `918bbd8`;
   left as they are: (3) the firmware help text does not list some aliases (`cfg`, `set rpmcal`, `scan wifi`,
   `check ota`, `set ota check|confirm|cancel|host`, `esccal off`, `set wifi disconnect`) and omits two thermal
   conditions of the purge decision; (4) the loopback warning text of the dashboard does not name 0.0.0.0;
   (5) the `VER=8.0` literal in the documents; (6) the Issues link of the root README.
   Lead's own changes after the check: two step numbers in the checklist (P5, P11 point to step 11); the measured
   ppr-1 limits and the operator rule in the README (not independently checked).
L.4 Server (commit `918bbd8`, notes `X-server4-lead.md`): the AMBIG sentence of the assistant prompt follows the
   code (a drop to 0.4..0.625 x is ambiguous at any rate; a rise to 1.6..2.5 x only above about 20,000 RPM/s), one
   sentence for the ppr-1 limit; server check 463 checks.
L.5 Final run of the check suites in a clean clone of `1ef4325` (the later commits change README text and hand-off
   notes only): dashboard harness 1008 checks / 0 failed in 37 scenarios; server check 463 passed / 0 failed
   (1 skipped: no IPv6 on the test machine); `tests/host/run.sh` 3 suites passed (EGT 30 tests; RPM 49 / 0 / 1 INFO
   and 101 / 0 / 10 INFO; simulation 118/118 in both builds); firmware compile 1,229,200 bytes, bench build
   1,282,416 bytes, 0 warnings in both. Logs: `work-experiments-rpm-r5.zip`, `lead_final/`.
L.6 Open decisions for the owner (final report): keep or remove the ppr-1 rule (A22 a); a remedy for the late E06
   with a reading that is not VALID plus pulse loss (A23 b); refusing energising commands while the stop-button pin
   is LOW; the update path behind an authenticating proxy; version bump and merge; where the dashboard harness and
   the server check should live if `review-handoff/` is removed.

## M. State after the measurements and the last rounds of 13/12 (newest: wins over L, K and B where they differ)

M.1 Correction of L.2. Its sentence "the weak spot is a reading that is not VALID when the loss sets in" is too wide,
   and "E06 up to about 1 s late" (first version of the README and of the assistant prompt) understated the result.
   Measured by the lead (`lead_noise/summary.txt` in `work-experiments-rpm-r6.zip`) and reproduced by the engineer of
   round 6 with a generator of his own inside `policy_tests` (decision SPEC A24):
   - Pulse loss alone, or random-phase extra pulses that ENDED before the loss (row P18an): E06 at most 43 / 100 /
     177 / 691 ms late at 10 / 20 / 30 / 40 % loss, none missing; after noise that ended, the same up to 30 % loss;
     with 40 % loss and the acceleration within 0.1 s of the end of the noise one run at 1493 ms and no E06 in 2 of
     192 runs.
   - After an ESTABLISHED PAIR (a regular extra pulse for PAIR_FACT_MS = 0.8 s or longer) the single train that
     follows is read as a lost every-2nd pulse of the pair value: not VALID (`SIG=LOST`, `RNOISE=AMBIG`), E06 value
     2 x the true speed, and every such evaluation renews the reference at 2 x. This lasts while each value is
     within 0.8..1.25 x the one before - at constant speed without end, and through a rise of +50k RPM/s from about
     17,400..20,000 RPM or more (E06 then trips at about half the limit). Only a faster relative rise ends it. Row
     P18ao pins it (never VALID above 1.25 x the true speed; E06 value below the true speed only within 0.2 s after
     the end of the pair; grid 0.15..0.30 x limit - at 0.12 x limit, 7,200 RPM, 2 of 64 runs had one VALID
     evaluation at 3 x the true speed at the end of the pair, outside the pinned grid).
     Random pulse loss in this state (row P18aj and the header comment): 20 % loss - E06 up to 1.3 s late, none
     within 2 s in 1 of 32 runs; 30 % - up to 2.0 s, none in 8; 40 % - none in 23; no loss - 38..40 ms.
M.2 NEW known limit (decision A24 b, rows P18al / P18am): noise that CONTINUES through an acceleration. One extra
   pulse at a random phase in a share of the periods, engine NOT qualified (idle below 30,000 RPM), +50k RPM/s to
   1.1 x limit, no pulse loss, 32 runs per share: 10 % - E06 at most 382 ms late; 20 % - at most 1327 ms (4 runs
   later than 1 s); 30 % - no E06 within 2 s in 21 runs; 50 % - in 32; 100 % - in 20 (a false E06 before the
   crossing in 5 more). Cause: an evaluation without a measurement, a self-consistent train or a pair candidate has
   the E06 value 0 (`RNOISE=NOISY`); E07 needs a qualified engine; what is left is `EV:W07` every 5 s.
   QUALIFIED engine (31k..45k RPM, limit 80k / 100k, +50k and +150k RPM/s, 1280 runs): every run is cut by E07 or
   E06, at the latest 1476 ms after the crossing (later than 1 s in 16 runs; 35 of 2560 and 1515 ms on a wider
   grid - VALID evaluations in between restart the 1.5 s of E07); from a share of 30 % most cuts are E07 BEFORE the
   crossing (a false stop caused by the noise).
   This is the measured form of the older accepted limit "noise that dominates the pickup signal can hide a real
   over-speed" - it does not need a dominating tone.
M.3 Comparison with the RPM algorithm of the original firmware (lead's port `lead_noise/estold.cpp`, same trains;
   SPEC A24 e; final verification: see M.7). At the original default limit (160,000) the original over-speed check
   could never trip. With a lower limit the new module is better under pulse loss, pair + loss, dense continuing
   noise and a fast clean acceleration. In ONE band the original cut and the new module does not: a continuing
   sparse random-phase extra pulse (30..75 % of the periods), engine not qualified, limit 60k, +20k RPM/s - original
   no cut in 0 / 0 / 4 of 16 runs, new module 10 / 16 / 13 of 16 (the original took the noise pulses into its
   median and read high).
M.4 Decisions (A24 c): NO functional change of the RPM module in this session. Candidate remedies for the owner
   (final report, decision 1): (1) the W07 condition as a trip (fuel on and no trusted VALID reading for a set
   time) - bounds the unprotected time, needs an exception for the phase of a start in which there are no pulses
   yet, costs availability with a bad sensor; (2) a ceiling from the counted pulse rate for the E06 value while no
   self-consistent candidate exists - over-reads under noise (false stops with a tone), under-reads under loss.
   Operator rule in the README and the assistant prompt: with fuel on and `SIG` other than `OK`, or `EV:W07`: do
   not increase the throttle, stop if it lasts longer than 1-2 s.
M.5 RPM module, round 6 (commit `527dabb`, notes `X-r6-fw-rpm.md`): tests and comments only; the header without
   comments is identical to `bcb1068` / `85a7fe9`; both firmware images keep their size. Rows P18al, P18am, P18an
   (information) and P18ao (check: it states a property of the phase after a pair - no VALID reading above
   1.25 x the true speed, E06 value not below the true speed; eight single mutants of the lead did not make it fail
   because existing rows catch them first or because the E06 value is covered twice there, so it documents the
   property rather than guarding one line). policy_tests 102 PASS / 0 FAIL / 13 INFO. `mutate.sh`: R02 is still on the table
   of accepted survivors although an existing check (P18m) kills it - a stale entry, harmless (a killed mutant is
   reported KILLED), to be removed with the next change of the script. Seen by the engineer, not changed: a VALID
   reading lags the true speed during a fast acceleration (0.65 x the true speed 0.13 s after the start of a rise
   of +150k RPM/s, 0.85 x at +50k RPM/s) - measurement lag of the evaluation cadence, the same on a clean train.
M.6 Stop button, independent verification of `eab9704` (`reverify-r5-fw-main.md`; SPEC A24 g): correct - R5-1,
   R5-2, R5-3 fixed, R5-4 rightly rejected; 18,100 + 39,100 interleavings: no output on again, no duplicate or
   missing button report; 21 mutants. One NEW low finding that was there before the change: one physical press can
   give two E-STOP reports when the press was reported by the supervisor (loop stalled) and a supervisor sample
   falls in the release bounce; one more report line and SD row, the 1.5 s hold restarted; no output can be
   energised. Accepted and documented (README, "Giới hạn đã biết"); a remedy needs a one-shot edge flag from the
   supervisor and a round of its own (treating the level `supBtnHigh` as a raw change would block the debounce).
M.7 NOT independently verified (the owner asked to stop spending on further verification rounds): the lead's
   measurement tool `estn.cpp` beyond what the engineer of round 6 reproduced (sections 1, 2, 3, 5, 7 of the summary,
   with a generator of his own in `policy_tests`), the port of the original algorithm `estold.cpp` and the
   old-versus-new tables (M.3), the README / assistant-prompt / report wording of 13/12, and round 6 itself (lead
   check in a clean clone only). The orders for that verification are written and can be run as they are:
   `orders/order-v6-measure.md` (key r6-fw-rpm) and `orders/order-v6-text.md` (key v6-text, lead's map
   `notes/X-v6-text.md`), mode `verify` of `tools/wf_orders.js`.
M.8 Open decisions for the owner (final report, section 5; replaces L.6): (1) a remedy for the blind / late E06
   (M.2, M.1) - recommended: remedy (1) of M.4 after the hardware rework and real logs; (2) `ppr` setting and the
   ppr-1 rule (A22 a); (3) the update path behind an authenticating proxy; (4) refusing energising commands while
   the stop-button pin is LOW; (5) version bump and merge; (6) where the dashboard harness and the server check
   should live if `review-handoff/` is removed; (7) flash headroom of the bench build.

## N. State after the independent verification of 20/12 (newest: wins over M, L, K, J and B where they differ)

N.1 What was verified on 20/12 (reports `reverify-r6-fw-rpm.md`, `reverify-v6-lead-measure.md`, `reverify-r3-web.md`,
   `reverify-v6-text-a.md`, `reverify-v6-text-b.md`; structured results `notes/reverify-*.result.json`): RPM rounds 5
   and 6 and the removal of R02 from the accepted table; the lead's measurement tool and the port of the original
   algorithm; dashboard round 3; the README, the assistant prompt, the PR description, the final report, SPEC A24
   and section M. Result: NO defect in the code of the firmware, the dashboard or the server. 35 findings in texts,
   numbers and test presentation (10 medium, 25 low; some found by more than one verifier) and one missing dashboard
   check. M.7 is therefore closed. Decision: SPEC A25.
N.2 Correction of M.2, qualified engine: every qualified run is cut by E07 or E06, but up to 1.86 s after the
   crossing, not "at most about 1.5 s" (185,792 runs; later than 1.5 s in 15 of 66,240 runs with the noise before
   the rise, in 891 of 51,072 and 8,033 of 68,480 runs when the noise sets in during a rise of 100k..150k RPM/s).
   Cause: the last VALID value lags below 85 % of the limit (the fast E07 rule is not armed), STALE evaluations do
   not count for the 1.5 s run, and a sporadic VALID evaluation restarts it. "Cut before the crossing in 181 / 250 /
   256 of 256" counts E07 or E06 (at 100 %: 254 E07, 2 E06).
N.3 Correction of M.2, engine not qualified: "no E06 within 2 s" must keep its window. In a 10 s window: share 30 % -
   of the 21 runs 16 are cut 2.4..8.1 s late and 5 not at all; 50 % - 32 not at all; 75 % - 8 later, 24 not; 100 % -
   15 later, 6 not. Dense noise (three extra pulses per period) with a realistic pulse width (8 % of the period, or
   a fixed 60 / 100 us): no E06 in 15..16 of 16 runs.
N.4 Correction of M.1, after an established pair: the state survives a rise of +50k RPM/s in every run from about
   22,500 RPM, at 20,000 RPM in 38 of 48 runs, at 17,500 RPM in 9 of 48, and not at 16,000 RPM or below ("17,400 RPM
   or more" was wrong); +100k RPM/s from 35k..40k RPM stays in it in 58 of 96 runs - what ends it is the relative
   step (more than about 25 % per 100 ms). Pair + random loss: "up to about 2 s late or absent" was the length of the
   window: 30 % loss - the 8 runs are cut 2.8..4.3 s late; 40 % - of the 23 runs 18 are cut 3.2..10.1 s late, 5 not
   within 10 s; on a wider grid (768 runs per level, 6 s window): 20 % - up to 3.7 s, none missing; 30 % - up to
   6.2 s, later than 2 s in 145, none within 6 s in 10; 40 % - none within 6 s in 238. Without loss: at most 40 ms
   (27..40 ms; 14 of 32 runs trip early at about half the limit); at most 91 ms on a grid of 2,112 runs.
N.5 Correction of M.1, noise that ended before the loss: on the test grid "the same up to 30 % loss" is not exact
   (366 ms against 177 ms for loss alone at 30 % loss with the rise 1 s after the noise). On a wider grid (3,456
   runs per level, 6 s window) it is usually close to loss alone but not always: 40 % loss - 17 runs later than 1 s
   (worst 5.75 s), no E06 within 6 s in 4; 30 % - worst 2.77 s; 20 % - worst 1.01 s. Loss alone on the same grid
   (1,152 runs at 40 %): worst 691 ms, none missing. Mechanisms: one random-phase extra pulse per period can itself
   establish a pair; an ambiguous noise value can leave a reference 1.8 x too high (the clean train then reads as
   a halving); or no candidate at all for more than 2.5 s after the noise.
N.6 Correction of M.3, comparison with the original algorithm. The port is faithful (nine deviations, none changes
   a result). It models the most favourable case for the original: starter off for more than 2 s; with the starter
   on, the original cuts in none of the cells tried. "ONE band" is wrong: under a continuing sparse random-phase
   extra pulse while the engine is not qualified, the original cut in many runs where the new module does not, or
   much earlier - limits 40k..100k, +10k..+30k RPM/s (and +50k RPM/s at limits 80k..100k), shares from about 30 %
   (20 % with random pulse loss, or for the latency: 1704 ms against 290 ms) up to 100 % (at limit 100k with the
   original 450 us filter: 30 % only; with a filter of 100 / 250 us also 50..100 %). "Dense continuing noise: the
   new module cuts, the original does not" was an artifact of the lead's tool (a noise pulse 4 % of the period wide
   falls below the 40 us minimum width above 60,000 RPM): with a realistic width both are blind. Still true: at the
   original default limit the original can never trip; the new module is better under pulse loss, after a pair,
   under noise bursts and at fast accelerations from a low idle.
N.7 Correction of M.4, operator rule and remedies. When the noise starts together with the throttle opening, at
   +50k RPM/s `SIG` other than `OK` precedes the crossing by only 0.7..1.5 s and `EV:W07` by 0.8..1.6 s (+20k RPM/s:
   2.0..3.9 s and 2.1..4.0 s). Rule now in the README, the assistant prompt and the final report: with fuel on and
   `SIG` other than `OK`, or `EV:W07` - while accelerating: throttle back or stop at once; at steady speed: do not
   open the throttle, stop if it lasts longer than 1-2 s. A cost of remedy (1) of M.4 that M.4 does not state: the
   W07 condition is also true with a correct but untrusted reading (after an ECU restart while the rotor spins; an
   episode acquired above 25,000 RPM), so promoting it unchanged would stop the engine on such readings. Further
   candidates named to the owner (no measurement of their cost yet): counting STALE evaluations for the 1.5 s of
   E07 and not letting a single sporadic VALID evaluation restart it; refusing a pump increase while the RPM is
   unverified.
N.8 Other corrections: clean-signal E06 latency worst 44 ms (not "35..40 ms in every experiment"); the cost of the
   ppr-1 near-doubling rule after a gap is 2 s only while the train at the new speed stays ambiguous - a clean
   train is VALID 0.87..1.1 s after the last VALID at 15k RPM, about 1.3 s at 25k, about 2 s at 40k (the general
   step check); the rare case of P18ai reads VALID at 2 x for about 0.2 s only, then not VALID with the E06 value
   at 2 x; the ppr-2 statement "below half the limit: no E06" (B.4 a, J.1) holds at 0.30 x the limit only - at
   0.35..0.49 x with dense bursts about 0.3 false E06 per minute (K, L and the README have it right); a regular
   loss of every third pulse is never VALID and trips E06 only at 1.5 x the limit (P12i); keeping one of every
   m >= 3 pulses reads 1/m with `SIG=OK`; a VALID reading lags the true speed during a fast rise (M.5) - now in the
   README; the stop-button exception applies to any start of the ECU, not only to power-on; R02 was removed from
   the accepted table (`feb4640`), so the note in M.5 is done.
N.9 RPM module after the verification (`c905b9d`; comments and tests only - the code of `RpmV2.h` has the same
   tokens as `feb4640`, both firmware images keep their size). The header comment now states N.2..N.5 and N.7 (the
   condition that keeps the state after an established pair, by rate and idle speed; pair + loss and noise that
   ended: several seconds late or absent in 6 s windows; the E07 rule as evaluated; the complete list of
   evaluations whose E06 value is 0; dense continuing noise; the qualified engine: 1.5 s / 1.9 s; noise that starts
   with the acceleration). Rows of `policy_tests` (now 105 PASS / 0 FAIL / 19 INFO): P18al and P18am print the noise
   pulse width, the runs that qualified during the run and the split of the early cuts (no number changed); new
   INFO rows P18ap (qualified engine, noise that starts during the rise: latest cut 1862 ms; later than 1.5 s in
   3 / 29 / 89 of 480 runs at +50k / +100k / +150k RPM/s), P18ar (pair + loss, 768 runs per level, 6 s), P18as (noise
   that ended + loss, 1728 runs per level - half of the grid of N.5 - 6 s: 40 % loss - later than 1 s in 8, none
   in 2, worst 5749 ms; 30 % - worst 2766 ms), P18at (noise that starts with the acceleration), P18au (dense noise
   with a fixed width of 60 / 100 us: no E06 in 15..16 of 16 per cell), P18av (state after a pair by idle speed and
   rate); new checks P18aq (every qualified run of the grids of P18am and P18ap is cut by E07 or E06 at most 2.5 s
   after the crossing), P07c (the fast E07 rule trips at the 2nd consecutive non-VALID evaluation) and P07d (the
   loss run: E07 at the first LOST / NO_SIGNAL evaluation more than 1.5 s after the first one of the run - the 17th
   with 100 ms evaluations; the STALE evaluations before it do not count; one VALID evaluation starts the run
   again). `RPM_POLICY_SKIP_INFO=1` skips the groups whose rows are all INFO; `mutate.sh` sets it and has seven new
   mutants of the E07 timing (L01..L07; 194 mutants in all). Why P07c and P07d exist: in the lead's check a mutant
   that lets the fast rule trip at the 3rd instead of the 2nd evaluation passed every row (P18aq then measures
   1963 ms instead of 1862 ms); with the two rows the mutants "3rd evaluation", "loss run 1.4 s" and "the run ends
   only after two VALID evaluations" are killed by exactly these rows.
N.10 Quick measurement for the owner's decision on the E07 loss run (lead only, NOT independently verified; tools and
   outputs in the archive of the experiments, directory `optc`): on the grids of P18am (1280 runs) and P18ap (1440
   runs), a variant in which the STALE evaluations count for the 1.5 s AND the run ends only after two consecutive
   VALID evaluations cuts at the latest 705 ms / 1576 ms after the crossing (today 1476 ms / 1862 ms; later than
   1.5 s in 0 / 11 / 40 of 480 instead of 3 / 29 / 89). Its price on the same grids: noise that the present rule
   rides through stops the engine - an extra pulse in 20 % / 30 % of the periods stops it before any over-speed in
   242 / 254 of 256 runs instead of 49 / 181 (10 %: 4 instead of 2). Counting STALE alone: 1476 / 1665 ms; two VALID
   evaluations alone: 705 / 1762 ms. The variant does nothing for an engine that is not qualified (N.3).
N.11 Other changes of 20/12 (none changes the behaviour of the firmware, the dashboard or the server):
   `0d8420f` - the dashboard scenario `s31` has one more check (a busy episode that is open when the step of the
   start sequence is sent and closed before the toast: the starter is dropped and the busy text names it); the
   harness total is 1009. `d285ce0` - four sentences of the assistant prompt of the server (the cost of the
   near-doubling rule; pair + loss: "many seconds late or absent"; the qualified engine: "up to about 1.9 s"; the
   operator rule of N.7) with their pinned strings in `review-handoff/server/check.sh` (469 checks with `--slow`).
   `e57f29d`, `6a295c1` - `PROJECT_CURRENT/README.md`: the ppr-1 limits with the numbers of N.2..N.8, the operator
   rule of N.7, the E07 rule as evaluated, the rows of `policy_tests` that print each number.
N.12 Verification of N.9 (report `reverify-v7-rpm.md`, state `7e12dfd`) and the follow-up (`e8e619d`; comments and
   tests only, the code of `RpmV2.h` has the same tokens as before). Confirmed: the header change is comment-only
   (preprocessed text and objects byte-identical), every number of the comment is the printed value of the row it
   names, the old rows are unchanged, the new rows measure what they print, the skip variable skips INFO rows only,
   L01..L07 are killed. The qualified engine was cut in every run of 228,480 further runs, latest 1874 ms. Corrected
   by the follow-up (this wins over N.2 and N.9 where they differ):
   a. "At most 1.5 s after the crossing when the noise started before the rise" holds on the grid of P18am only
      (limits 80k / 100k). With limit 60k and a rise of 100k..200k RPM/s that starts 0.5 / 1 / 2 s after the noise:
      latest cut 1774 ms, later than 1.5 s in 32 / 39 / 62 of 576 runs (new INFO row P18aw, 1,728 runs; the
      verification measured 1759 ms and 166 of 50,400 runs on its own grid). The bound that holds in every grid
      measured so far is 1.9 s. P18aq now checks the grids of P18am, P18ap and P18aw against 2.0 s (was 2.5 s).
   b. Test coverage: two weaker variants passed every row - a loss run of 1.599 s (latest cut 1986 ms on the
      verifier's grid) and the fast E07 rule armed from 86..87.4 % of the limit instead of 85 %. P07c / P07d of N.9
      were exact only for a loop without jitter (they compared the 100 ms row times of the simulator, not the
      module's evaluations), and the third case of P07d depended on the phase of the clean stretch. Now: the edge
      simulator has an optional observer after every update(); an evaluation trace repeats the module's evaluation
      clock (RpmV2::EVAL_MS on its millisecond clock) next to the run and fails the row when the module changes its
      state at a loop pass the trace does not call an evaluation. P07c: E07 at the 2nd consecutive non-VALID
      evaluation with a loop jitter of 0 / 0.3 / 1 / 2.5 ms and two phases, and the boundary pair - last VALID
      0.852 x the limit: fast rule; 0.848 x: loss run - at limits 160k / 100k / 60k. P07d: E07 at the first LOST /
      NO_SIGNAL evaluation whose time is more than 1500 ms after the first one of the run while the evaluation
      before it is not (the 17th with exact 100 ms evaluations, the 16th with a jittering loop; a cable break is
      cut 1.81..2.00 s after the last pulse); the restart after ONE VALID evaluation over ten phases of the clean
      stretch (exactly one VALID evaluation in 17 of 20 runs). `mutate.sh`: L08 (fast rule from 86 %), L09 (from
      84 %), L10 (evaluation every 101 ms), L11 (loss run 1.599 s), L12 (trip at >= 1.5 s), and L13 (the fast count is
      kept over non-VALID evaluations that do not count): 200 mutants; L01..L12 are killed (lead check; the complete run of the script: N.13). L13 survives and is listed as
      accepted: its count is never lower than before, so E07 comes at the same evaluation or earlier, never later,
      and it differs only in a sequence no row has (a non-VALID evaluation without arriving edges between two with
      edges) - the word "consecutive" of the fast rule is therefore not pinned for that sequence.
      Totals: `policy_tests` 105 PASS / 0 FAIL / 20 INFO.
   c. Numbers that come from one grid are now named as such in the header comment and the README, with the less
      favourable value of the wider measurement: state after a pair (P18av: second pulse at 68 % of the period; with
      the second pulse at 80 % and limit 152k the state did not last; held E06 at 0.50..0.58 x the limit; E06 up to
      95 ms after the crossing at +150k RPM/s); pair + 20 % loss up to 4.2 s (P18ar: 3.7 s); noise that ended +
      40 % loss: 0.8..2.1 % of the runs late or uncut (P18as: 0.6 %); noise that starts with the throttle (N.7): with
      100 us pulses in 30 % of the periods the reading is not OK only 0.47 s (W07 0.56 s) before the crossing at
      +50k RPM/s and 1.75 s at +20k RPM/s; at +100k RPM/s 0.25..1.19 s (W07 0.33..1.27 s) - the runs with the
      shortest warning were cut by E06 afterwards, no run without an E06 had less than 0.65 s. The list of
      evaluations with an E06 value of 0 names the ppr-2 first occurrence below 85 % of the limit.
   d. Who checked what: N.9 was verified independently (above). The follow-up of this section was checked by the
      lead only (clean clone: complete `run.sh`, both compiles, the mutants of the E07 rules). Variants the lead tried
      outside the script: `>=`, +50 ms and -50 ms on the loss run fail P07d; 85.3 %, 87.4 % and 84.7 % on the fast rule
      fail P07c; 85.1 % and 84.9 % pass (they lie inside the boundary pair 0.852 / 0.848). A later independent
      verification of this follow-up, if one ran, is recorded in N.13.

N.13 End state of 20/12: the complete runs at the last code commit, who verified what, and the owner's decision to
     merge and release (newest: wins over the status lines above where they differ):
   a. The four check suites, run together in a clean clone at `77fdba6` (the last commit that touches the firmware,
      the dashboard, the server or their documentation; the only later change outside this folder is `98bf85a`,
      b below): dashboard harness 1009 checks in 37 scenarios, 0 failed; server check (`--slow`) 469
      passed, 0 failed (1 skipped: the test host has no IPv6); `tests/host/run.sh` passed (EGT 30 tests,
      `rpm_tests` 49 PASS / 0 FAIL / 1 INFO, `policy_tests` 105 PASS / 0 FAIL / 20 INFO, sequence simulation
      118 / 118 in both builds); both compiles with core 3.3.11 without warnings (1,229,200 B; bench build with
      ArduinoOTA 1,282,416 B); the complete `tests/host/rpm/mutate.sh`: still running when this entry was written (200 mutants; the result is added below when it is in). The 19 mutants around the two E07 rules were run separately before: 18 killed, L13 accepted (N.12).
   b. The state `main` gets from the automatic version bump was checked before the merge (clone of the branch tip +
      `scripts/bump-version.js`, 8.0 -> 8.1). First result: dashboard harness 1009 / 0, server check 469 / 0, default
      compile without warnings and with the same image size - but 5 of the 118 simulation scenarios of the host tests
      failed: they named `VER=8.0` (8 places in `tests/host/sim/`). The CI of the merge itself would still have passed
      (it runs the host tests before it bumps the version); every later push to `main` would have failed at the host
      tests. Fixed in `98bf85a`: the scenarios compare every printed VER= field with the version the sketch
      defines (ECU_FW_VERSION), and a static_assert keeps its form X.Y. Lead check in a clean clone: the complete
      `tests/host/run.sh` passes at 8.0 and, after the bump, at 8.1; four firmware variants fail as they must (the
      boot line, the telemetry line or showcfg printing a fixed version; a version that is not of the form X.Y).
      The dashboard harness uses the version strings of its own simulated ECU and server ("8.0"), not the real one.
   c. Independent verification. The last one that produced a report is `reverify-v7-rpm.md` (N.12). A verification
      of the follow-up of N.12 (`e8e619d`, `77fdba6`) and of the texts rewritten on 20/12 was started with the order
      `orders/order-v8-final.md` and was stopped after about 7 minutes, before any report; it was not run again.
      Checked by the lead only, therefore: the follow-up of N.12 (tests, comments, README numbers), the README
      passages of 20/12, the four sentences of the server prompt (`d285ce0`), the dashboard check of `0d8420f`, the
      quick measurement of N.10, the 20/12 updates of the final report and of this hand-off (SPEC A25 / A26,
      section N), and the fix of the simulation scenarios (`98bf85a`, b above). The order can be run as it is
      against `88b7662`.
   d. Decision of the owner on 20/12: merge PR 44 into `main`, publish a release, delete the other branches. The
      order the final report had recommended (dry bench checklist first, merge afterwards) was therefore not kept.
      The safety recommendation is unchanged: this firmware has not run on real hardware, and the dry bench checklist
      (`PROJECT_CURRENT/Docs/BENCH_DRY_RUN_CHECKLIST.md`) has to be done before it is used with fuel. The merge keeps
      the commits of the branch (no squash), so the commits named in these documents stay in the history of `main`. Every push to `main`
      runs the CI: host tests, version bump (8.0 -> 8.1 for this merge), build of `firmware.bin`, then the deploy
      of the server on the owner's runner; without ADMIN_TOKEN (repository secret or `.env`) the firmware upload
      and the AI analysis of the server answer 503.
   e. The firmware that was on `main` before the merge (8.0) does not install another image by itself: after a boot
      with WiFi it asks the stored OTA address once and flashes only after `ota confirm` or one short press of the
      button within 30 s of the notice; otherwise the offer is cancelled. Its built-in default address answers 404.
   f. Open decisions of the owner, unchanged (final report section 5; N.7): what to do about E06 not cutting under
      lasting noise before the engine is qualified; `ppr`; OTA or USB only; refusing energising commands while the
      stop-button pin is LOW; this folder (it can be removed from `main` by a separate commit - the dashboard
      harness and the server check live in it); flash headroom; the rule of round 4 at ppr 1.
