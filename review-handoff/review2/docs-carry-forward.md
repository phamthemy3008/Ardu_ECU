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
