# Final review - curated findings for the FIRMWARE owner group (lead decisions are binding)

Scope of this group: `PROJECT_CURRENT/Firmware/ECU_ManualV1/{ECU_ManualV1.ino,RpmV2.h,EgtGuard.h}` and `tests/host/**`.
Source reports (read the full text of every item you handle - evidence, experiments and the verifier's fix guidance are
there): `fix/review2/<dimension>.md` (finder) and `fix/review2/<dimension>.verify.md` (independent verifier), experiments
under `fix/review2/work/<dimension>/`. Items are listed per dimension with the id used in those reports.
Where a LEAD DECISION differs from the reviewers' suggestion, the lead decision wins.
Every protocol string you add or change (EV:/ERR: tokens, refusal reasons, telemetry values, command syntax) must be
listed under `behaviour_changes` in your result: the dashboard and server owners implement the counterpart afterwards.
New tokens need a sim scenario. Never make a fix that can energise an output or delay a stop.

---------------------------------------------------------------------------------------------------------------------
## A. WiFi / OTA  (reports: fw-ota-wifi.md, fw-ota-wifi.verify.md)  - 6 confirmed, 1 partial, 2 missed items

### fw-ota-wifi-1 (medium, CONFIRMED) - unverifiable file offered as "new firmware", default URL offers an old build
LEAD DECISION:
1. Default OTA URL becomes EMPTY (`otaUrl = ""`). The old default with the typo (`.../Adru_ECU/...`) AND the corrected
   raw-repository default (`raw.githubusercontent.com/.../Ardu_ECU/main/.../firmware.bin`) found in NVS or in an imported
   config are migrated to "" (one notice line, written back once like the other repairs). Reason: that host sends
   neither `x-MD5` nor 304, so the ECU can never tell whether the file differs from the running image; a verified
   source is the operator's own server (it answers with x-MD5 / 304).
2. Empty URL: the automatic boot check is skipped with ONE informational line (no EV:OTA_ERR, no window);
   `ota check` / `ota confirm` answer `EV:OTA_ERR|NO_URL` (keep the existing token if there is one).
3. AUTOMATIC check: an answer 200 WITHOUT `x-MD5` never opens a pending window: report `EV:OTA_ERR|NO_MD5`.
   MANUAL `ota check`: 200 without x-MD5 keeps the existing `EV:OTA_NEW_VER|UNVERIFIED` + 30 s window (the operator
   asked explicitly; the dashboard owner changes the text to "may be an OLDER build").
4. `firmware.bin` in the repository is not yours (CI rebuilds it on the default branch) - do not touch it.

### fw-ota-wifi-2 (low, CONFIRMED) + MISSED-2 (low) - confirm is not bound to the checked file; loadcfg changes the URL while pending
LEAD DECISION: accept the verifier's guidance completely: store the MD5 of a verified NEW_VER and pass it to
`setMD5sum` at confirm; a confirm-time answer without x-MD5 after a VERIFIED check is refused; print the flashed MD5 in
the success line; cancel the pending window whenever `otaUrl` changes by ANY path (set ota url/host, loadcfg, config
repair) with the existing cancel line/event.

### fw-ota-wifi-3 (low, CONFIRMED) - download stall reported as flash-write error
LEAD DECISION: accept. Map the Update error codes to truthful tokens (stream time-out -> the existing network token,
no space -> too big, magic byte -> not firmware, FLASH only for write/erase/read/activate).
Add the stream-error model to the HTTPUpdate shim so the path is covered.
TOKEN SET (fixed by the lead so that the dashboard owner can work in parallel - use exactly these after
`EV:OTA_ERR|`): existing `NO_WIFI`, `NO_URL`, `BAD_URL`, `HTTP_<code>`, `REDIRECT`, `NOT_FIRMWARE`, `NO_SIZE`,
`TOO_BIG`, `NETWORK`, `BAD_MD5` (downloaded data does not match the checksum), `FLASH` (write / erase / read /
activate); NEW `NO_MD5` (the server sent no checksum: automatic check, or confirm after a verified check) and
`CHANGED` (at confirm the server offers a file with a different checksum than the one that was checked - run
`ota check` again). If the code has a token that is not in this list, keep it and report it in behaviour_changes.

### fw-ota-wifi-4 (low, CONFIRMED) - http:// URL: a dead connection can freeze the loop ~25 min during confirm
LEAD DECISION: keep http:// allowed (LAN server on the bench) but BOUND the stall as the verifier describes (short
stream time-out set after the headers, e.g. in the update start callback) so that a dead plain connection ends in
about 2 minutes at most; no cross-task abort (the verifier explains the hazard). Add a sim case with a stalled stream.
State the measured/derived worst case in your notes.

### fw-ota-wifi-5 (low, CONFIRMED, pre-existing) - bootloader rollback never used
LEAD DECISION: NOT FIXED in this change-set. Reason: the behaviour cannot be exercised in the host simulation or on
hardware here, and a wrong mark/rollback sequence would silently boot an OLDER image (worse than a boot loop that keeps
all outputs safe). It goes into the documentation as a known limitation (test an image over USB before publishing it
for OTA). Do not implement `verifyRollbackLater`.

### fw-ota-wifi-6 (low, CONFIRMED, pre-existing) - `wifi scan` prints raw SSIDs into the protocol stream
LEAD DECISION: accept with percent-encoding (the verifier's preferred variant): in the scan output every byte of an SSID
that is `%`, `|`, `,`, below 0x20 or above 0x7e is printed as `%XX` (upper-case hex). The dashboard owner decodes it.
List the exact rule in behaviour_changes. Sim case with SSIDs containing `\n`, `|`, `,`, `%`.

### fw-ota-wifi-7 (low, PARTIAL) - late WiFi events after the 20 s connect time-out
LEAD DECISION: accept the verifier's guidance: `WiFi.setAutoReconnect(false)` before the time-out disconnect and back to
true in `connectWifi()`; print the connected line on every transition to connected; the automatic OTA check is gated
as in MISSED-1 below. Tests as listed by the verifier.

### MISSED-1 (medium) - automatic boot OTA check blocks loop() on a hot engine after an abnormal reset
LEAD DECISION: accept. The automatic check runs only when ALL hold: engine not live, EGT valid and <= 100 C, and the
reset reason is power-on or a software restart (not brown-out, panic, watchdog). Otherwise ONE line
(`HTTP OTA: automatic check skipped (...) - send ota check when cold`) and the check is marked done (never deferred).
The MANUAL `ota check` gets the same hot / EGT-invalid gate as `ota confirm` (same refusal reason tokens, same `force`
variant) because it blocks the loop while the operator may need the cooling purge.

---------------------------------------------------------------------------------------------------------------------
## B. EGT chain  (reports: fw-egt.md, fw-egt.verify.md)  - 4 confirmed, 1 missed item

### fw-egt-1 (medium, CONFIRMED) - over-temperature hidden while restart samples never get confirmed
LEAD DECISION: implement the VERIFIER's fix2 (NOT the reviewer's fix1, which the verifier measured to cause extra E03
trips): E03 also trips when, with fuel on (the A12 helper `tripFuelOn()`), no CONFIRMED sample has been accepted for
>= 1800 ms. Keep the E03 line format; if the line carries a cause/detail field, give this rule its own text. Gates:
the log replay stays at 0 false E02 / 0 false E03 with the 2 legitimate E03 of ECU019; the verifier's patterns
(FFFFFHLHLHH ...) all trip; a unit test pins the rule; report the false-trip measurements (random-fault model of the
unit tests, OPEN bursts of 5-6 reads) before/after in your notes.

### fw-egt-2 (low, CONFIRMED) - cold-junction blind zone after a gap gives a false E02 on a cold board
LEAD DECISION: the verifier's minimal fix (remove the `!gapSeen_ &&` term so the TC-step check stays active for the
first frame after a gap when |CJ| < 3 C) + a unit test pinning the post-gap behaviour. Report the recovery-time
numbers the verifier lists.

### fw-egt-3 (medium after verification) + fw-egt MISSED (medium) + regression-3 (low, CONFIRMED) - what E-STOP does with the starter
Three verified observations about `emergencyStop()`: (1) with the thermocouple unplugged an E-STOP on an engine that
never ran STARTS the starter for 60 s; (2) a starter that is running keeps its commanded speed for 5 s (cold) or 60 s
(EGT invalid) and is then switched off by the purge logic; (3) the owner's real sessions (2 of 17, see regression.md)
use `estop` after a failed light-off to cut fuel and ignition while the starter KEEPS cranking for the retry - the
firmware before this change-set left the starter alone, the dashboard toast for `EV:A03|START=` says so, and now the
retry is refused NO_ROTATION because the starter was stopped after 5 s.
LEAD DECISION (replaces the purge decision of SPEC 2.2; becomes SPEC addendum A14 - read it there, it is binding):
  Definitions.  hot := EGT valid and above the existing purge threshold.
                mayBeHot := fuel or igniter has been energised at any time since boot (RAM flag set where outputs
                            are energised) OR the reset reason of this boot is not power-on (brown-out, panic,
                            watchdog, software restart: history unknown) OR a valid EGT sample >= 80 C was seen since boot.
                thermal reason := hot OR (EGT invalid AND mayBeHot).
                operator cause := `estop` command or short press of the hardware button. Every other caller
                            (trips E02..E07 incl. link loss, supervisor follow-up, internal callers) is an automatic cause.
  Fuel and igniter are cut first in every case, exactly as today. Then:
   1. thermal reason                                    -> purge as today (any cause; lines, limits and the auto-stop
                                                           at COOL_DONE / COOL_TIMEOUT unchanged) with ONE change
                                                           (contract MISSED-3): a starter that is running BELOW the
                                                           purge speed (target < PURGE_STARTER_US, e.g. 1010 us inside
                                                           the ESC dead band) is raised to PURGE_STARTER_US - a purge
                                                           must move air. A faster setting is left as it is. The line
                                                           stays `EV:A03|START=<us>` and shows the value used.
   2. no thermal reason, starter NOT running            -> nothing is started; EV:A04 (any cause).   [fixes (1)]
   3. no thermal reason, starter running, operator cause-> the starter is LEFT RUNNING at its setting: no purge state,
                                                           no auto-stop; the line stays `EV:A03|START=<us>`.  [fixes (3)]
   4. no thermal reason, starter running, automatic cause-> today's behaviour (purge state armed, the starter is
                                                           switched off by COOL_DONE after 5 s / by the time-out): an
                                                           unattended starter must not run on.
  `alloff` (and the 3 s button hold) remain the way to stop everything including the starter - unchanged.
  Sim scenarios (one per row and cause): TC unplugged + nothing ever energised + button press -> no starter motion,
  EV:A04; starter 1600 + cold valid EGT + `estop` -> starter still at 1600 after 30 s, a following `ign on`/pump
  sequence is accepted (no NO_ROTATION); the same with TC unplugged since a power-on boot; the same but the stop comes
  from a trip (use link loss E04) -> starter off after the bounded time; TC fails mid-run then E-STOP -> purge;
  boot with a non-power-on reset reason + invalid EGT + estop -> purge; hot valid EGT -> purge as before.
  Fix the source comment at the purge decision. List the change under behaviour_changes.

### fw-egt-4 (low, CONFIRMED) - unit tests do not pin several EGT rules
LEAD DECISION: add the tests the verifier lists (INVALID-word flapping, fault text after INVALID frames, cold-CJ real
step then tracking, candidate TC agreement, sparse-frame gradient window) plus the tests for fw-egt-1 and fw-egt-2.
Re-run the reviewers' mutation script (fix/review2/work/fw-egt/mut/mut.py, on copies) and report killed/total.

---------------------------------------------------------------------------------------------------------------------
## C. Regression review  (reports: regression.md, regression.verify.md)  - firmware/test items only

### regression-2 (medium, CONFIRMED) - RPM concurrency test C01 fails ~1-2 % of runs (and A02 depends on wall-clock time)
LEAD DECISION: accept the verifier's guidance for C01 (bound the producer's lead on the consumer's published time, the
wait must also end on the done/stop flag; keep the free-running variant only under ThreadSanitizer as a race check
without the VALID-ratio assertion). Make A02 (tests/host/rpm/rpm_tests.cpp, measures update() in wall-clock time)
independent of host load (CPU time of the thread, or a count-based bound). Acceptance: 2000 consecutive runs of the
concurrency test and 200 runs of rpm_tests with 0 failures, unloaded AND with all cores loaded (run `stress`-like busy
loops in parallel); paste the counts. Search tests/host/** for any other wall-clock dependent assertion and fix it too.

### regression-3 -> handled in section B (fw-egt-3 decision table).

### regression-5 (low, CONFIRMED) - SD re-mount / full card appends rows to a file that is not this boot's
LEAD DECISION: accept in the simplest form that passes the tests: after a re-mount the logger continues in its file
only if the file exists AND its size is at least what this boot has written to it; otherwise it takes a fresh slot
and writes the header there. When every log name is taken, write a separator line and the current header before
appending. All of it inside the SD task (never in loop()). Sim cases: card swapped for one that holds a same-named
old file -> a new file with header; the same card re-inserted -> appends to its own file without a second header;
all names taken -> separator + header.

### regression MISSED-1 (medium) - interference recorded in the owner's logs can trip E06
The verifier replayed the raw edge-rate column of the owner's logs: a stable interference tone of 150-200k
RPM-equivalent is present in 6 of 17 fuelled sessions and would trip E06 in 4 of them if its pulses pass the filter.
LEAD DECISION: the protection is NOT relaxed and no bypass is added (owner decision, reported to the owner). Firmware
side only: add ONE sim scenario that feeds a recorded interference pattern (take the verifier's experiment) and pins
the current behaviour (never a VALID trusted value from the tone at rest, W08 at rest, E06 with fuel when the tone is
above the limit), and make sure the E06 line and the SD row carry what the operator needs to recognise the cause (the
RPM value and whether the value was trusted) - if they already do, say so; do not change the line format otherwise.

---------------------------------------------------------------------------------------------------------------------
## D. Boot / hard safety  (reports: fw-boot-safety.md, fw-boot-safety.verify.md)  - 4 confirmed, 1 partial, 4 missed

### fw-boot-safety-1 (HIGH, CONFIRMED) - serial TX back-pressure stalls loop() for seconds  ** TOP PRIORITY **
A burst of short commands (paste, script, polling) fills the TX ring; every reply then waits inside Serial.write:
false E05, over-speed cut only by the supervisor, STOP and the button not serviced, task-WDT reboot that kills a
running purge. The verifier reproduced every number and extended it to STOP lines (100 x `pump off` still stalls).
LEAD DECISION: the rule is "loop() never waits for the serial port while it runs". Implement the verifier's guidance
completely (read fw-boot-safety.verify.md, item 1, to the end), in particular:
 - `hb` is handled before any gate (else the fix creates false E04 trips);
 - a non-STOP line is executed only when `Serial.availableForWrite()` leaves a reserve after its largest possible
   reply; otherwise the line is NOT executed and is counted. Reporting (decided by the lead, replaces the
   `-> [RX BUSY DROPPED] n` text of the reports): the FIRST dropped line of an episode is answered with the normal
   refusal `ERR:REFUSED|BUSY|<first word of the line>`; when room returns ONE line `EV:RX_BUSY|DROPPED=<n>` (n = all
   lines of the episode that were not executed, incl. the first). Both go through the reserved ERR:/EV: room;
 - STOP lines ALWAYS execute, outputs first; their echo comes after the action and their reply/status output is
   skipped or shortened when there is no room;
 - ERR: / EV: / EV:BOOT lines are never dropped: non-essential output (echo, replies, WEB_DATA, status, CONFIG_DATA,
   help, detail output) must leave a reserve for them - state the reserve and why it is enough;
 - bound the RX work per loop pass.
 ADDITIONS FROM THE SECOND REVIEW OF THE SAME DEFECT (fw-proto-1, fw-proto.verify.md 'Fix guidance' 1-6 - read it):
 - keep READING the RX ring while TX is busy (never stop reading: the 1 kB RX ring would overflow, merge lines and
   lose STOPs);
 - every reserve constant must be <= 1900 bytes (static_assert): in the state where the queued data wraps around the
   end of the ring the driver never reports more than 2020 free bytes, even with 3.9 kB free; a larger reserve would
   report "busy" in normal operation and drop dashboard commands;
 - one reply = ONE Serial.write of one buffer: showcfg, sdstatus, refusal lines, the RX echo, the Unknown-command line
   and the STALE / NOISE echoes are built in a buffer first (each separate print costs about 28 extra ring bytes and one
   driver mutex round trip). No dynamic allocation in these paths (static or stack buffers);
 - the STALE / NOISE drop paths echo every dropped line and are TX amplifiers themselves: while TX is busy they are
   only counted, with one summary when room returns;
 - identical consecutive STOP lines inside one pass are coalesced (one action, one EV line, one SD row) - the action
   itself is never skipped;
 - the dashboard's own sequences must NEVER lose a line: sim scenario with the realistic model: boot + getcfg + help,
   3 limit setters + getcfg, 4 setters + savecfg, getcfg + showcfg + status + pump, slider moves at the dashboard's
   maximum send rate, telemetry running -> DROPPED stays 0 and no `ERR:REFUSED|BUSY`.
 First put the realistic TX-ring model of the verifier into the repository sim (see fw-boot-safety-5); all acceptance
 runs use it. ACCEPTANCE (sim scenarios in the repo): with the engine running, bursts `cfg` x250, `showcfg` x120,
 `help` x200, `x` x300, `pump off` x100, `valve2 off` x100 and a mixed paste: no ERR:E05, no task-WDT reset, the longest
 time loop() spends inside one serial write <= 2 ms, RPM service gap <= 10 ms, E06 after a limit crossing during the
 burst within the existing bound (<= 60 ms), `estop` in the middle of the burst acted on within one loop pass after
 its line is complete, the hardware button honoured within its debounce time, a running purge survives the burst,
 `hb` never starved (no E04). Report the measured numbers before/after.
 Diagnostic for the bench (cheap, mandatory): the plain `status` reply gains `txmin=<n>` (the lowest
 `Serial.availableForWrite()` seen at the gate since boot) and `rxdrop=<n>` (lines not executed since boot); list
 the exact text under behaviour_changes.

### fw-boot-safety-5 (low, PARTIAL) - the sim's UART model is optimistic
LEAD DECISION: accept the verifier's guidance: add the per-write overhead model - event item, item header, alignment -
from fix/review2/work/fw-boot-safety-verify/harness_v.cpp.copy to tests/host/sim. Free-space value: the two
verifications disassembled the same driver function and agree on the formula (empty ring: size - 28; otherwise the
sum of the contiguous free chunks - ONE chunk when the queued data wraps around the end, two when it lies in the
middle - each `(chunk - 8) & ~3` capped at 2040, minus 20; 0 -> free hardware FIFO bytes). They differ only in the
summary ("not capped" is true for the empty and two-chunk states, "at most 2020" for the wrapped state). Model the
formula with real ring positions. In addition provide a switch that caps the value at 2020 whenever the ring is not
empty (worst case, also covers an older driver formula); the acceptance scenarios of item 1 and the dashboard-sequence
scenario must pass in BOTH modes. Every existing scenario must pass with the new model; adjust the help guard only as
far as still needed after the general gate. Bench item for the documentation (not yours): log availableForWrite()
after help and after showcfg on the real board.

### fw-boot-safety-4 (low, CONFIRMED) - `valve1 off` / `valve2 off` print before they switch the pin
LEAD DECISION: accept (applyOutputs() directly after the command variables change, then log and print - in EVERY
handler that de-energises something; echo of STOP lines after the action). Sim: with a full TX ring the pad goes LOW
before anything is printed.

### fw-boot-safety MISSED-1 (medium) - the hardware E-stop button is only sampled in loop()
LEAD DECISION: accept the verifier's first variant: sample the button in the existing supervisor tick; two consecutive
LOW samples while fuel or igniter is on cut valves / igniter / pump exactly like the stall cut and set a flag; loop()
runs the normal E-STOP with cause BUTTON (one report, no double handling) when it resumes; `applyOutputs()` honours
the flag like the supervisor trip. Keep: a button held at boot is not a press; long press = alloff unchanged; the
loop-side debounce unchanged. Sim: press of 100 ms / 300 ms during an injected stall of 700 ms -> fuel off within
<= 150 ms of the press, exactly one E-STOP report; EMI-like 1 ms glitches -> no cut; held at boot -> ignored.

### fw-boot-safety-2 and -3 (medium, CONFIRMED) - long press / ALL-OFF / stop / off / shutdown / pump off end a hot run without purge
LEAD DECISION: NO firmware change (the long press and `alloff` must always stop everything incl. the starter -
personnel safety first; alias semantics unchanged). The dashboard owner adds the hot-engine warning with the cool
button from telemetry. Nothing to do in this group except: make sure `help` says in one line that `stop/off/shutdown/
alloff` do NOT purge and `estop` does.

### fw-boot-safety MISSED-2 (low) - E-STOP keeps a running starter at its cranking throttle while the hot purge runs
LEAD DECISION: not changed (owner decision, reported to the owner); covered by the A14 table of section B.

### fw-boot-safety MISSED-3 (low) - link loss while a trip is latched does not bound a manually started starter
LEAD DECISION: accept, restricted to link loss: when E04 arises while another trip is latched (EV:TRIP2|E04) and the
starter is running without an active purge, arm the purge timer so that the starter is switched off by the existing
COOL_DONE / COOL_TIMEOUT logic. Still exactly one TRIP2 line; an operator `starter` command still takes over.
(This is the one side effect allowed for TRIP2 - goes into SPEC addendum A14.)

### fw-boot-safety MISSED-4 (low) - bench build: energising commands accepted while an ArduinoOTA upload runs
LEAD DECISION: accept (`ERR:REFUSED|OTA_BUSY|<cmd>` under `#if ECU_ENABLE_ARDUINO_OTA`; list the new reason token).

---------------------------------------------------------------------------------------------------------------------
## E. RPM chain  (reports: fw-rpm.md, fw-rpm.verify.md)  - 6 confirmed, 3 missed items   [module group: RpmV2.h + tests/host/rpm]

### fw-rpm-1 (HIGH, CONFIRMED) + fw-rpm MISSED-1 (HIGH) - asymmetric two-pulse trains: no over-speed protection / 0.5x VALID
(1) Two pulses per revolution with unequal spacing (>= ~9 deg off 180 deg): no candidate at all -> state LOST_NOISY,
RNOISE=NOISY, E06 value 0, never qualified: NO over-speed protection at any speed with fuel on. (2) ppr 2 with unequal
spacing where one gap is shorter than the relative floor: AMBIG with the 0.5x candidate -> E06 at twice the limit
(never), later a silent 0.5x VALID with SIG=OK. An AMR pickup produces exactly this kind of signal.  ** TOP PRIORITY **
LEAD DECISION: implement the VERIFIER's guidance (fw-rpm.verify.md, items fw-rpm-1 and MISSED-1; read both to the end):
a pair-sum candidate on train (a) while the state is not VALID (alternating even/odd intervals, at least 8 consecutive
pair sums self-consistent within +-15 %), value v = 2*60e6/(pairSum*ppr) (true speed at ppr 2, 2x at ppr 1 = accepted
conservative behaviour), used for the E06 window path, for the fast path (on pair medians) AND as the step reference;
reported as RNOISE=AMBIG, never VALID. NOT the raw pulse rate as a last resort (the verifier explains why).
Hazards to prove absent with FAIL-able tests: no pair candidate from noise or interference tones at rest (no false E06
without a real train; the recorded-interference cases of the regression review stay as they are), accepted item 1
unchanged, chatter (fw-rpm-2) not turned into a pair candidate, H7 (every 2nd pulse lost) still AMBIG with E06 on 2x.
Mandatory tests: the verifier's v1/v5/v7 grids (pB 0.35-0.65, narrow B, floors 20/40, ppr 1 and 2, ramps through the
limit): E06 at <= 1.05 x limit in every row, no VALID row below 0.75 x truth; add them to mutate.sh targets.

### fw-rpm-2 (low after verification, CONFIRMED) - single-crossing chatter above ~112k RPM becomes AMBIG -> false E07
LEAD DECISION: the verifier's variant: ppr 1 only, near window = max(12 % of T, 2*minUs_ + 10 us) capped at 20 % of T;
mid exclusion 30-70 % kept; ppr-2 hug window NOT widened. Re-run P01-P03 and the reviewers' S4-S6; P02c / P02d must
stay AMBIG. New FAIL-able tests as listed by the verifier.

### fw-rpm MISSED-2 (medium) - random pulse loss during a normal acceleration still gives a false E07 (mod-rpm-5 partly fixed)
LEAD DECISION: accept the suggested re-lock rule (STALE -> re-lock accepts the window median when it lies inside the
plausible-step envelope of the last VALID and at least 50 % of the intervals are singles of it), with the step check
kept AFTER any re-lock so that a half-rate train is still AMBIG with E06 on 2x. Tests: 30 % random loss during ramps
of 10k / 25k / 50k RPM/s on a qualified engine -> no E07; H7 unchanged; the dropout cases of fw-rpm-3 not worse.

### fw-rpm-3 (low, CONFIRMED) - short dropout followed by a much lower speed never re-acquires
LEAD DECISION: code NOT changed (the verifier shows the obvious fix creates a 0.5x VALID); documented as a known
limitation (fail-safe direction). Add the case as an INFO test that records the behaviour.

### fw-rpm-4 (medium, CONFIRMED) + MISSED-3 (low) - mutants with proven harm survive; classifier boundaries not pinned
LEAD DECISION: add the FAIL-able tests both reports list (ppr-2 B at 15-25 % / 75-85 % and at 30-34 % / 66-70 %: never
CHATTER, never VALID below 0.75 x truth, E06 at or below the limit; dropout re-lock Y02; fast-path guards; 25 % jump in
the re-lock window); add the reviewers' mutants to mutate.sh; a kill that rests only on a timing test or a time-out is
INCONCLUSIVE and is re-run serially; tests/host/rpm/run.sh stays under 120 s. Report killed / survived with reasons.

### fw-rpm-6 (low, CONFIRMED) + regression-2 - timing dependent checks in tests/host/rpm
See section C (regression-2) - same work: A02 on an operation-count budget (microseconds as INFO), C01 lock-step
variant for the value checks + free run only as a race check, suite time-outs reported separately.

### fw-rpm-5 (low, CONFIRMED) - broadband noise costs VALID rows at idle
LEAD DECISION: no code change; keep the case as a regression baseline and re-check it after the fw-rpm-2 window change
(must not get worse; report the numbers).

---------------------------------------------------------------------------------------------------------------------
## F. Serial protocol / configuration  (reports: fw-proto.md, fw-proto.verify.md)  - 4 confirmed, 2 missed   [main group]

### fw-proto-1 (medium after verification, CONFIRMED) - pasted burst blocks loop() in serial writes
Same defect as fw-boot-safety-1: handled in section D, item 1 (the additions of this report are listed there).

### fw-proto-2 (medium after verification, CONFIRMED) - `wifi scan` prints raw SSIDs
Same defect as fw-ota-wifi-6: handled in section A (percent-encoding, NOT the '?' replacement proposed here), plus:
the whole WIFISCAN line is built in one buffer and sent with one write; cap the number of entries / the line length
so that the line always fits the reserve rule of section D. The verifier's experiment (rv_scan_inject, SSIDs that
contain complete protocol lines) becomes a sim scenario: no injected line may appear in the output.

### fw-proto-3 (low, CONFIRMED) - STOP rescue skipped when the merged text is a known command that was refused
LEAD DECISION: the VERIFIER's variant: in `rxLine`, whenever a control byte was seen and the segment after the last
control byte is a STOP, run that STOP - unless the whole stripped line was that same STOP (no double EV line). Do NOT
adopt "never execute a line that contained a control byte" (it would drop CRC-valid lines with a stray glitch byte,
e.g. the first `getcfg#HH` after port open). Sim: `pump 1500<0x01>estop` -> estop runs; `status<0x01>estop` unchanged;
`estop<0x01>estop` -> one EV line; a CRC-valid line with a leading glitch byte still executes.

### fw-proto-4 (low, CONFIRMED, pre-existing) - SD: card inserted after boot is not used; all 1000 names used
LEAD DECISION: no automatic late start of the logger in this change-set (documented: `SD=-` in telemetry, insert the
card and send `set sdlog on` before starting the engine; the dashboard shows the state). The all-names-used case is
covered by regression-5 in section C (separator + header before appending). Nothing else to change here; keep the
existing boot line.

### fw-proto MISSED-1 (low) - refusal rows can push a trip / estop row out of the SD queue
LEAD DECISION: accept both measures: (1) refusal EVENT rows are rate-limited (first row per reason + keyword per
second, then one count row), refusals of fuel / ignition commands are still logged (SPEC 1.4); (2) the last 4 slots of
the SD queue are reserved for trip, E-STOP, ACK and BOOT rows. Sim: the verifier's v_refuse_flood with n = 10 / 40 / 80
-> the estop row (CAUSE=CMD) is always written; the count row shows what was folded.

### fw-proto MISSED-2 (note) - the sim UART model is optimistic
Handled in section D (fw-boot-safety-5).

---------------------------------------------------------------------------------------------------------------------
## G. Contract review, firmware side  (reports: contract.md, contract.verify.md)  - 9 findings, 4 missed   [main group]

### contract-7 (low, CONFIRMED) - raw SSIDs in the scan line -> section A (fw-ota-wifi-6), nothing more.

### contract MISSED-3 (low) - "purge" reported while the running starter sits inside the ESC dead band
LEAD DECISION: accept - it is row 1 of the E-STOP table in section B (raise a running starter that is below
PURGE_STARTER_US to PURGE_STARTER_US when there is a thermal reason). Sim: EGT 400 C valid, starter 1010, `estop` ->
starter target 1300, `EV:A03|START=1300`, PURGE=1; starter 1600 -> stays 1600; the same with a trip as the cause.

### contract-3 (medium, CONFIRMED) = fw-boot-safety-2 - holding the hardware button >= 3 s cancels the purge of a hot engine
LEAD DECISION: behaviour NOT changed (the long press stays the hardware way to switch EVERYTHING off incl. the
starter; reported to the owner as an open decision). Two small text changes only:
 - the line printed at the short press says what a hold does, e.g.
   `-> [BUTTON]: EMERGENCY STOP (fuel/ign off, purge if hot). Hold 3 s = ALL OFF incl. starter, NO purge.`
 - when ALL-OFF (any cause: command, alias, long press) happens while there is a thermal reason (definition of
   section B), ONE extra plain line follows EV:A05:
   `-> WARNING: engine may be hot (EGT=<c or ERR>) and nothing is cooling it - send estop to start the cooling purge.`
   (plain informational line; printed only when the TX reserve of section D allows; EV:A05 itself unchanged).

### contract-6 (low, CONFIRMED) - dual-sync key: first press refused NO_ROTATION, second press accepted at starter 1020 us
LEAD DECISION: no firmware change in this change-set (the start interlock keeps "starter command above 1000 us counts
as rotation", SPEC A5 / A11 c; a minimum starter value for the interlock would change the owner's start procedure and
is reported to the owner as an open decision). Dashboard side: curated-final-web.md.

### contract-1, -2, -4, -5, -8, -9 and MISSED-1, -2, -4: dashboard / server items (no firmware change).

(End of the firmware list.)
