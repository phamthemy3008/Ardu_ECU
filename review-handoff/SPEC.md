# ECU fix specification (lead reviewer) — binding for every implementing agent

Repo: `/home/user/Ardu_ECU` (branch `claude/focused-goldberg-me13z8`). ESP32 NodeMCU-32S ECU for a model jet turbine
(Enjet E86: idle ≈ 42,000 RPM, max 152,000 RPM, EGT > 700 °C). The owner asked for the review findings to be FIXED in
code. Findings + evidence: `SCR/review/*.md` (finder reports) and `*.verify.md`
(adversarial verifier reports — where they disagree with a finder, the VERIFIER wins). Quick browser:
`python3 SCR/work/lead/digest.py` (list) / `... <dim> summary|table|full <ids|all>`.
Owner facts: `SCR/review/owner_facts.md`.

Abbreviations: FW = `PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino`, WEB = `PROJECT_CURRENT/Tools/index.html`,
SCR = the working directory of the fixing session (not part of the repository). `SCR/fix/` corresponds to this
folder (`review-handoff/`); other `SCR/...` paths (earlier review reports, experiments, toolchain) are not included.

## 0. Ground rules (MUST)
0.1 Edit files in the working tree only. NEVER run `git commit`, `git push`, `git stash`, `git checkout <file>`,
    `git restore`, `git reset`, `git clean`, branch switches or rebases. Other agents are editing OTHER files of the same
    working tree at the same time: touch only the files your task owns; read-only for everything else.
0.2 Do not bump any version number (owner rule: versions are bumped by CI on release only). Firmware stays "8.0".
0.3 Never write the owner's public host name, e-mail or any secret into a repository file or an outbound request.
    Do not contact the owner's live server. Tests use `https://ecu.example` / localhost only.
0.4 CLAUDE.md rule: ESC PWM is raw LEDC via `escAttach()`/`escWriteUs()`. Never ESP32Servo.
0.5 No new firmware library dependencies. No new npm runtime dependencies unless the spec names them.
0.6 Keep the existing style of each file (firmware: compact C++, short comments; dashboard: Vietnamese UI text).
    Protocol tokens are ASCII English exactly as written in §1. New user-facing dashboard text is Vietnamese.
    Comments: say what/why briefly; no essays, no references to this review, agents or "the spec".
0.7 Smallest change that fully fixes the defect. Do not refactor unrelated code, do not rename existing commands,
    telemetry keys or DOM ids unless the spec says so. Do not remove a user feature unless the spec says so.
0.8 Every stage must leave the firmware COMPILING and the dashboard LOADING. Verify before you finish (§7).
0.9 Write your stage notes to `SCR/fix/notes/<stage>.md` as you go (not only at the end): what changed (function
    names), decisions, DEVIATIONS from this spec with the reason, verification evidence (commands + results),
    OPEN issues for later stages. If a spec item is wrong or impossible, implement the safest alternative and record it
    under DEVIATIONS — never silently skip.
0.10 This hardware cannot be tested here. Be conservative: when in doubt choose the behaviour that turns fuel OFF,
    and never fabricate a sensor value.

## 1. Interface contract v2 (firmware ↔ dashboard) — exact strings

### 1.1 RX framing (PC → ECU), 115200 baud
- One command per line (`\n`; `\r` ignored). Printable ASCII only. Max 255 chars; a longer line is discarded whole
  with `-> [RX OVERFLOW DROPPED]`. Partial line older than 250 ms without new bytes is discarded.
  `Serial.setRxBufferSize(1024)` before `Serial.begin`.
- Optional CRC suffix `<cmd>#HH`: CRC-8 poly 0x07 init 0 over the bytes of `<cmd>` exactly as sent (existing `crc8`),
  HH hex (either case).
- "Checksum mode" is active for 5000 ms after the last line with a VALID CRC (replaces the never-cleared
  `webChecksumMode`).
- STOP commands = `estop`, `coolstop`, `alloff`, `stop`, `off`, `shutdown`, `pump off`, `ign off`, `valve1 off`,
  `valve2 off`, `starter off`, `esccal cancel`, `esccal off` (compare after trim + lowercase).
- Acceptance: valid CRC → accept. CRC present but wrong → drop (`-> [RX NOISE DROPPED]: <line>`) UNLESS the text before
  `#` is a STOP command → accept. No CRC: accept if checksum mode is not active OR it is a STOP command, else drop.
- Echo for accepted lines stays `-> [RX OK]: <cmd>` (CRC) / `-> [RX Received]: <cmd>` (plain), except: `hb` is never
  echoed; in `set wifi ...` the password is echoed as `****`.
- Keyword matching is case-insensitive, but the ARGUMENTS of `set wifi` and `set ota url|host` keep their case.
- Numbers are parsed strictly (whole token must be a finite number; "nan"/"inf"/trailing garbage → `ERR:REFUSED|RANGE|<cmd>`).

### 1.2 Commands (existing ones keep name and reply unless listed)
New:
- `hb` — heartbeat from the dashboard (every 500 ms). No reply. First `hb` arms the link watchdog.
- `ack` — clear the trip latch. Reply `EV:ACK|<code>` (`EV:ACK|NONE` if nothing latched). Refused while fuel is on.
- `getcfg` — reply one `CONFIG_DATA|...` line. Read-only, always allowed.
- `set linktimeout <0|1000..10000>` — link watchdog timeout ms (0 = off). Default 3000. Persisted (NVS key `linkto`).
- `ota confirm force` — as `ota confirm` but skips the engine-hot/EGT-invalid check (never skips the engine-live check).
Changed:
- `loadcfg` = explicit import of `/ECUCFG.TXT` from SD into RAM + NVS (never automatic at boot). `savecfg` = save NVS +
  export to SD (WiFi password is NOT written to SD). Both refused while engine live.
- `set wifi "<ssid>" <password>`: SSID may be double-quoted (needed when it contains spaces); without quotes the first
  space separates SSID and password (existing behaviour). Password = rest of line verbatim.
- `set rpmfilter <20..250>` = minimum qualified pulse width in µs (RPM v2 debouncer). Stored values outside the range
  are clamped on load. `set rpmcal on|off` → accepted, replies `RPM CAL: no-op (RPM v2)`.
- Removed: `rpmlearn`, `rpmlearn reset` (PWM→RPM learning is deleted) → `Unknown command. Type help`.
Refusals (reply `ERR:REFUSED|<REASON>|<cmd keyword>`, nothing else happens):
- `TRIP_LATCHED` (while a trip is latched): `pump <us>` with us > 1000, `valve1 on`, `valve2 on`, `ign on`, `esccal start`.
- `ESTOP_HOLD` (for 1500 ms after ANY estop/alloff, manual or automatic): same command set as TRIP_LATCHED.
- `EGT_INVALID` (EGT reading not valid): `pump <us>` > 1000, `valve1 on`, `valve2 on`.
- `ENGINE_LIVE` (see §2.1): `loadcfg`, `savecfg`, `rpmreset`, `rpmdetail on`, `set ppr`, `set rpmfilter`, `set rpmedge`,
  `esccal start`, `set wifi ...`, `wifi scan`, `ota check`, `ota confirm`, `set ota ...`, `set sdlog on|off`.
- `ENGINE_HOT` / `EGT_INVALID`: `ota confirm` without `force` when EGT is invalid or > 100 °C.
- `RANGE`: number out of range / not a number. `DISABLED`: feature compiled out (ArduinoOTA commands).
- Limit setters `set pegtmax|egtmax|maxrpm|linktimeout|startset|pumpset|startstep|pumpstep` are ALLOWED while live: applied
  in RAM immediately; the NVS write is deferred until the engine is no longer live (flash writes stall interrupts).
- The starter (`starter <us>`, `starter off`) is never refused by a latch/hold (it is the cooling fan).
Existing interlocks stay: `ERR:E01` (pump with both valves closed), `EV:A01`, `EV:A02`.

### 1.3 ECU → PC lines
Trips (automatic; each performs `emergencyStop()` semantics, latches, and is logged to SD):
- `ERR:E02|PEGT=<c>|EGT=<c>`            over-temperature (existing format)
- `ERR:E03|EGT_INVALID|FAULT=<text>`    EGT invalid ≥ 1000 ms while fuel on
- `ERR:E04|LINK_LOST|MS=<n>`            dashboard heartbeat lost
- `ERR:E05|SUPERVISOR|MS=<n>`           control loop stalled, outputs were forced safe by the supervisor
- `ERR:E06|RPM=<n>|LIMIT=<n>`           over-speed
- `ERR:E07|RPM_LOST|LAST=<n>`           RPM signal lost while running on fuel
Events:
- `EV:A03...` / `EV:A04` / `EV:A05` existing meanings. `EV:A06|COOL_DONE|EGT=<c>` or `EV:A06|COOL_TIMEOUT` when the
  automatic cooling purge ends.
- `EV:BOOT|RST=<POWERON|EXT|SW|PANIC|INT_WDT|TASK_WDT|WDT|DEEPSLEEP|BROWNOUT|SDIO|OTHER>|VER=<v>|PROTO=2` once at the end of setup().
- `EV:ACK|<code>`, `EV:LINK|ARMED`, `EV:LINK|DISARMED`.
- `EV:W07|RPM_UNVERIFIED` warning (max once per 5 s): fuel on > 3 s and RPM not VALID and never qualified.
- OTA: `EV:OTA_NEW_VER` (append `|UNVERIFIED` when the server gave no MD5), `EV:OTA_NO_NEW_VER`, `EV:OTA_CANCELED`,
  `EV:OTA_ERR|<reason>`.
Telemetry every 500 ms — existing keys, order and separators (` | `) unchanged, new keys appended after `VER=`:
```
WEB_DATA|EGT=<c>C or ERR(<fault>) | dEGT= | PEGT= | RPM= | FRPM= | RRPM= | SIG=<OK|STALE|LOST|NONE> | RNOISE=<CLEAN|WARN|NOISY|NO_SIGNAL>
 | PUMP=<us>us | START=<us>us | IGN= | V1= | V2= | SD= | ALEARN=0/0 | PRAMP= | SRAMP= | OTA= | WIFI= | VER=<v>
 | PROTO=2 | TRIP=<NONE|E02..E07> | LINK=<OFF|IDLE|ARMED> | PURGE=<0|1> | LIVE=<0|1> | RQ=<0..100> | REDGE=<raw edges/s> | LOOP=<max loop ms>
```
(one physical line). `RPM=` is the validated RPM (held value while STALE, 0 for LOST/NONE — the dashboard must use `SIG`
to tell "0 RPM" from "no valid measurement"). `FRPM=` = smoothed validated RPM. `RRPM=` = raw edge-rate estimate
(unvalidated, diagnostic). `ALEARN=0/0` is kept only so an old dashboard does not break.
`CONFIG_DATA|START_SET= | PUMP_SET= | START_STEP= | PUMP_STEP= | PEGT_MAX= | EGT_MAX= | MAX_RPM= | WIFI_SSID= | OTA_URL=`
 ` | PPR= | RPM_FILTER= | RPM_EDGE=<RISING|FALLING> | LINK_TO= | PROTO=2` (existing keys first, same order; `|` inside
 SSID/URL printed as `?`).
Firmware version: exactly one `#define ECU_FW_VERSION "8.0"` in FW, used for `VER=` and `EV:BOOT`.

### 1.4 SD CSV log
Header `ms,type,egtC,dEgtCps,rpm,fRpm,rRpm,pumpUs,starterUs,ign,valve1,valve2,event,sig,trip` (two columns appended;
`rpm`/`fRpm` empty when not VALID/STALE). Trips, refusals of fuel commands, boot reason and ACK are logged as EVENT rows.

### 1.5 HTTP API (server.js ↔ dashboard ↔ ECU)
- Admin auth: `Authorization: Bearer <ADMIN_TOKEN>` (env `ADMIN_TOKEN`, min 16 chars). Missing env → admin endpoints
  answer `503 {"error":"admin_token_not_configured"}`. Wrong/missing token → `401 {"error":"unauthorized"}`.
  Checked BEFORE any body is parsed. Constant-time compare.
- `GET /api/auth/check` (admin) → `200 {"ok":true}`.
- `POST /api/firmware/upload-bin` (admin; raw body `application/octet-stream`, ≤ 1,310,720 bytes) →
  `200 {"success":true,"message":...,"size":n,"md5":"<hex>"}`; invalid image → `400 {"error":"invalid_image","detail":...}`;
  too large → 413.
- `POST /api/analyze-logs` (admin; JSON as today) → as today (`{analysis, modelUsed}`).
- `GET /firmware.bin` (= `/api/firmware/download-bin`), public: serves the newest of the operator upload and the CI-built
  file; headers `x-MD5: <md5 hex>`, `Cache-Control: no-store`, `Content-Type: application/octet-stream`,
  `Content-Length`. If the request header `x-ESP32-sketch-md5` equals the file MD5 → `304` (no body). HEAD supported.
- `GET /api/firmware/info`, `/api/version`, `/api/firmware/download`, `/api/stl/list`, `/api/stl/download/:filename`,
  `/api/health`: response shapes unchanged (info gains `md5` and `source: "upload"|"ci"`).
- Unknown `/api/*` → `404 {"error":"not_found"}`. Unknown paths with a file extension → 404. Other GETs → index.html.

## 2. Firmware behaviour

### 2.1 Definitions
- `fuelOn()` = `pumpUs > ESC_SAFE_US || pumpTargetUs > ESC_SAFE_US || valve1Cmd || valve2Cmd`.
- `engineLive()` = `fuelOn() || ignCmd || startUs > ESC_SAFE_US || startTargetUs > ESC_SAFE_US || escCalActive`.
- Trip latch: `tripCode` (0 = none). Set by E02..E07. Cleared only by `ack` (when `!fuelOn()`) or reboot.
- E-stop hold: `estopHoldUntilMs = now + 1500` on every `emergencyStop()`/`allOff()`.

### 2.2 Boot and hard safety (stage F1)
- First statements of `setup()`: drive IGN, VALVE_1, VALVE_2 LOW as GPIO outputs; take both ESC pins back as GPIO LOW,
  then `escAttach()` + 1000 µs on both — all BEFORE Serial/SD/NVS/WiFi work (a software reset does not reset LEDC/GPIO).
- `set_arduino_panic_handler()` hook that forces valves/IGN/ESC pins low with register writes (sketch in
  `SCR/review/fw-safety.md` and a compiling copy in `SCR/work/fw-safety/fixcheck/`), plus
  `esp_register_shutdown_handler()` doing the same for `esp_restart()` paths.
- Brown-out detector: stop disabling it. `#define ECU_DISABLE_BROWNOUT 0` (default 0 = detector enabled); the old register
  write only under `#if ECU_DISABLE_BROWNOUT`.
- Print `EV:BOOT|RST=...` (from `esp_reset_reason()`), log it to SD.
- Supervisor: `esp_timer` periodic 50 ms (esp_timer task, CPU0). If `millis() - loopBeatMs > 800` AND (fuelOn or ignCmd):
  valves LOW, IGN LOW, pump ESC 1000 µs, set `supTrip` (starter untouched). `loop()` sets `loopBeatMs` first thing; when it
  sees `supTrip` it runs `emergencyStop()`, latches E05 and prints `ERR:E05|SUPERVISOR|MS=<stall>`. `applyOutputs()` must
  not re-energise anything while `supTrip` is pending. Start the supervisor at the end of setup().
- Task WDT backstop: loop task subscribed (`enableLoopWDT()`), timeout 8 s, panic on timeout (→ panic hook → reboot).
  Long blocking operations (OTA download/flash, WiFi scan, HTTP check) must not trip it and are refused while engine live.
- `applyOutputs()`: caches at file scope; GPIO outputs written unconditionally every call; ESC duty written on change.
- `emergencyStop()` (all causes): fuel + igniter off immediately (no ramp), valves closed, hold timer set.
  Cooling purge decision is FAIL-CLOSED: purge when `!egt.ok || egt.c > 80` (the old code skipped the purge on an EGT
  fault). If the starter is already running leave its setting; else starter target 1300 µs (existing value).
  `purgeActive = true`. Auto-stop (new): when EGT valid and < 80 °C continuously for 5 s → starter off, `EV:A06|COOL_DONE`;
  hard limit 120 s (60 s if EGT invalid the whole time) → starter off, `EV:A06|COOL_TIMEOUT`. Any operator `starter ...`
  command or `alloff` cancels the automatic purge (operator takes over).
- Button (GPIO22): debounced (30 ms) PRESS = `emergencyStop()` immediately (not on release); held ≥ 3 s = `allOff()`.
  The button never confirms an OTA.
- NaN-safe numeric parsing helpers used by ALL setters and loaders (`isfinite` + range).

### 2.3 EGT (module `EgtGuard.h` + stage F2)
- Own 32-bit bit-banged MAX31855 read (pins CLK18/CS5/DO19 as today); drop the Adafruit library include.
- Frame validation: reject 0x00000000 and 0xFFFFFFFF; reserved bits D17 and D3 must be 0; fault bit D16 must equal
  (D2|D1|D0); a frame with a fault bit is a FAULT frame (fault text OPEN / SHORT_GND / SHORT_VCC as today);
  cold junction outside −40..125 °C or thermocouple outside −50..1350 °C → INVALID frame.
- Glitch gate = median of the last 3 good frames (rejects an isolated bad-but-plausible frame with one sample of lag;
  must NOT lock out a real fast ramp — a monotonic ramp of several hundred °C/s has to pass). After a gap of > 600 ms
  without a good frame the filter restarts and needs 2 good frames agreeing within 100 °C before `ok` becomes true.
- `egt.ok` = a filtered value newer than 600 ms exists. `egt.c` = filtered value. Gradient = least-squares slope over
  the last ≤ 5 filtered samples within 1 s (≥ 3 samples, else 0). `cProjected3s = c + 3*gradient`.
  Delete the "clamp dEGT to ±8 when pump off" hack (it fabricates data).
- E02: with `fuelOn()`, trip when `c > egtMaxLimit` on 2 consecutive samples, or (`c > 100` and `cProjected3s > pegtLimit`)
  on 2 consecutive samples. Evaluated on EVERY accepted sample including the first after a gap (old code skipped it and
  compared the previous sample).
- E03: `fuelOn() && !egt.ok` continuously ≥ 1000 ms → trip.
- Host unit tests in `tests/host/egt/` (frame decode table, glitch rejection incl. 2047.75 °C and the step glitches seen
  in `LogFileFromSD/ECU222.CSV`, fast real ramp passes, gap/restart, gradient noise gain vs the old 2-point derivative).

### 2.4 RPM (module `RpmV2.h` + stage F3)
- Replace the whole pipeline (450 µs retriggerable filter, dynamic ceilings, rate limiter, PWM-model substitution,
  learning table, rest guard) by the design proven in `SCR/work/fw-rpm/rpmv2.h` (12/12 regression scenarios, firmware
  0/12): CHANGE-edge run-length debouncer in the ISR, timestamp ring, integer-period consistency, validity states.
- REQUIRED changes from the verifier (`SCR/review/fw-rpm.verify.md`): (a) the 10 ms fast over-speed path is armed only
  while the state is VALID and the last validated RPM ≥ 85 % of `maxRpmLimit` (it false-tripped under 3.4–4.1 k random
  edges/s when not VALID); (b) no loss-of-signal trip before the engine has qualified (see E07); (c) the minimum pulse
  width must respect `absMinWidthUs ≤ 0.30 × 60e6/(maxRpmLimit × 1.15 × ppr)` — clamp and say so.
- The measured RPM is NEVER replaced by a model, a previous value older than the STALE hold, or a ceiling.
- States → `SIG`: VALID→`OK`, STALE→`STALE` (hold ≤ 300 ms), LOST_NOISY→`LOST`, NO_SIGNAL→`NONE`.
- E06: with `fuelOn()`, VALID RPM > `maxRpmLimit` on 2 consecutive 100 ms evaluations, or the fast path. Must be
  reachable for every legal `maxRpmLimit` (5000..250000) and both ppr values.
- E07: engine "qualified" = VALID RPM ≥ 30000 for ≥ 2 s with fuel on (cleared when fuel goes off). When qualified and
  the state is LOST/NONE continuously > 1500 ms with fuel on → trip. Not qualified → only `EV:W07`.
- ISR and everything it touches must be IRAM/DRAM-safe (`IRAM_ATTR`, no flash-resident tables, no float in the ISR).
- `rpmdetail` keeps working as a diagnostic print (raw edges/s, qualified pulses/s, short-run rejects, median period,
  quality, state). `rpmreset` clears statistics without breaking validity logic.
- Pure logic in `PROJECT_CURRENT/Firmware/ECU_ManualV1/RpmV2.h` (no Arduino includes; timestamps passed in) so the SAME
  file is compiled on the host: tests in `tests/host/rpm/` port the 12 regression scenarios + the 3 verifier scenarios
  (`SCR/work/fw-rpm/verify/`) and add: fast-path-not-armed-under-noise, E06 reachability sweep, micros() wrap.

### 2.5 Commands, config, link (stage F4)
- §1.1/§1.2 exactly. Link watchdog: fed by `hb` and by every CRC-valid line; armed by the first `hb`; on timeout
  (`linkTimeoutMs`, default 3000, 0 = off): if `fuelOn() || ignCmd || startUs > ESC_SAFE_US` → `emergencyStop()` + latch
  E04; in every case disarm (`EV:LINK|DISARMED`) until the next `hb`.
- Config: NVS is authoritative. Boot loads NVS only (no automatic SD import). One `validateConfig()` used after NVS load,
  SD import and every setter: floats finite + in range (pegtmax/egtmax 300..1200, maxrpm 5000..250000), ppr 1|2,
  rpmfilter per §2.4, edge RISING|FALLING, startset/pumpset 1000..2000, steps 1..100, linktimeout. Invalid value →
  default + a printed notice. SD keys `pump=`/`start=` are ignored (a file must never set an output). `wifipass` is never
  written to SD. `WiFi.persistent(false)`.
- `esccal start`: make it actually hold 2000 µs on both ESCs for ≤ 5 s then 1000 µs (today the ramp code pulls it back at
  once). Guards: refused when live/latched/hold; valves closed and IGN off for the duration; any STOP command cancels;
  while active every other output command is refused. Print a clear warning line when it starts.
- After any blocking operation (> 300 ms) discard buffered RX lines except STOP commands (`-> [RX STALE DROPPED]`).

### 2.6 WiFi / OTA (stage F5)
- ArduinoOTA compiled out by default: `#define ECU_ENABLE_ARDUINO_OTA 0`. If set to 1: password mandatory
  (`#error` when empty), `ArduinoOTA.handle()` only polled while `!engineLive()`, no `allOff()` from the Core-0 callback
  (set a flag, the loop acts), progress divide-by-zero fixed.
- HTTP OTA: check only on `ota check` or once after boot when WiFi first connects AND `!engineLive()` (skip otherwise;
  never from a running engine). HTTPS verified with the built-in CA bundle
  (`extern const uint8_t rootca_crt_bundle_start[] asm("_binary_x509_crt_bundle_start");` +
  `setCACertBundle`) — no `setInsecure()`. `http://` allowed with a printed warning. Fix the lifetime bug (client object
  must outlive the HTTPClient). Check = request with header `x-ESP32-sketch-md5: <ESP.getSketchMD5()>`; `304` → no update;
  `200` + `x-MD5` equal to own MD5 → no update; `200` + different `x-MD5` → `EV:OTA_NEW_VER`; `200` without `x-MD5` →
  `EV:OTA_NEW_VER|UNVERIFIED`; anything else → `EV:OTA_NO_NEW_VER` / `EV:OTA_ERR|...`. Redirects are not "new firmware".
  Timeouts: connect ≤ 3 s, TLS handshake ≤ 8 s, read ≤ 5 s.
- `ota confirm`: refused when live; refused when EGT invalid or > 100 °C unless `force`; outputs made safe; flash with
  HTTPUpdate (MD5 from `x-MD5` is enforced by the library). The 30 s pending window stays.
- Fix the default OTA URL typo (`Adru_ECU` → `Ardu_ECU`). `otaUrl` buffer and the RX line limit must allow a 190-char URL.
- Flash budget: final image must leave ≥ 20 kB free in the 1,310,720-byte app slot (now 1,207,910). If the full CA
  bundle does not fit, embed a small PEM set (ISRG Root X1/X2, GTS Root R1/R4, DigiCert Global Root G2, Baltimore is
  retired — choose current roots) and record the choice.

### 2.7 Telemetry / SD (stage F6)
- §1.3/§1.4 exactly. Log file index kept in NVS (key `logidx`) with a short forward probe instead of the 1000-file scan;
  count dropped queue lines (`sdstatus` prints it). Remove dead RPM-learning code and unused globals left by earlier
  stages. `printHelp()` and `showcfg` updated.

## 3. Dashboard (WEB) — stages W1..W3
W1 control path:
- No blocking dialogs anywhere (`alert/confirm/prompt` freeze the page → heartbeat stops → ECU trips E04). Replace by
  in-page toasts/modals.
- Space = E-stop in capture phase for every focus target except text-entry fields (text/number/password/search/url/
  email inputs, textarea, contenteditable); ignore key auto-repeat; sliders/buttons must not swallow it.
- E-stop is write-first and never queued behind other writes; retry every 300 ms up to 5× until `EV:A03`/`EV:A04`/
  `-> [RX OK]: estop` is seen, then a persistent in-page alarm "KHÔNG NHẬN ĐƯỢC XÁC NHẬN DỪNG KHẨN CẤP".
  All overlays (link-lost, OTA, modals) must leave the E-stop controls clickable.
- Heartbeat `hb` every 500 ms driven by a Web Worker tick (background-tab timers are throttled), only after a WEB_DATA
  line with `PROTO=2` was seen. Old firmware (no PROTO) → visible notice, no `hb`/`getcfg`/`ack`.
- On connect: `setSignals({dataTerminalReady:false, requestToSend:false})` best effort; send `getcfg` (PROTO≥2);
  NEVER auto-send `loadcfg` or limit setters — the ECU is the source of truth and the UI shows what `CONFIG_DATA` says.
- Demo mode cannot coexist with a real port (connecting ends the demo; demo commands are never written; clear DEMO badge).
- Read loop: try/catch, recover from non-fatal read errors, on fatal error show the link-lost banner.
- New protocol: `TRIP=` banner with an ACK button (`ack`), `SIG` STALE/LOST/NONE shown as "no valid RPM" (never as a
  plain 0), `LINK=`, `PURGE=`, `LIVE=`, codes E03..E07, `EV:A06`, `EV:BOOT` (abnormal reset reason → red banner; if EGT is
  hot offer the cooling button), `ERR:REFUSED|...` shown in Vietnamese. While `LIVE=1` disable config/OTA/flash/WiFi
  actions. `beforeunload` guard while connected and live.
W2 security / robustness:
- No ECU- or network-derived string through `innerHTML` (SSID list, console lines, version/info fields, AI markdown):
  use text nodes/`textContent` or escape. Console bounded (keep last ~2000 lines, O(1) append).
- Vendor chart.js and esptool-js into `PROJECT_CURRENT/Tools/vendor/` (tarballs already in `SCR/work/web-sec/dl/`),
  load esptool-js correctly (the current tag never exposes the API: flashing "succeeds" without flashing). The flasher
  must report real errors, verify the image magic 0xE9, refuse while `LIVE=1`, and never claim success on failure.
  Remove the raw-stream "fallback".
- Admin token: in-page prompt, kept in `sessionStorage`, sent as Bearer to upload/analyze; 401/503 explained.
W3 Smart Assistant and misc: fix the advice rules per `SCR/review/web-logic.md` + `.verify.md` (never advise more fuel
  when EGT is high, RPM is low/invalid or a trip is latched; add hysteresis/dwell), full-session CSV export.
Keep every string/pattern that `scripts/bump-version.js` rewrites (`Web UI vX.Y`).

## 4. Server / CI / scripts
(The server / CI requirements are omitted from this copy; the code on the branch is the reference.)

## 5. Docs
Correct the bring-up README and guides where they contradict the netlist/findings, add the RPM front-end rework +
bench procedure and a dry-run checklist for the new protections. Do not describe how to attack the live server.

## 6. Out of scope (documented for the owner, not implemented)
Firmware signing/secure boot; moving serial I/O into a Web Worker; RPM-gated purge engagement; closed-loop start
sequencing; hardware changes.

## 7. Verification tools
- Firmware compile (core 3.3.11, same as CI): `SCR/toolchain/compile_fw.sh <sketch_dir> <build_dir>` — ALWAYS pass your
  own build dir under `SCR/fix/build/<name>` (parallel compiles into one dir corrupt each other). Size line at the end.
  Budget: ≤ 1,290,000 bytes.
- Full-firmware host simulation: `SCR/work/fw-safety/sim/` (README there). Working copy for the fixed firmware:
  `SCR/fix/sim/` (extend shims/scenarios there; build `g++ -std=gnu++17 -O1 -w -I shim -o harness harness.cpp`).
- RPM regression: `SCR/work/fw-rpm/` (README, `python3 -I run_all.py`), verifier scenarios in `verify/`.
- Dashboard: headless Chromium + fake Web Serial harness `SCR/work/web-sec/harness/` and `SCR/work/web-logic/`
  (Playwright at `/opt/node-tools/node_modules/playwright`, `chromium.launch()` needs no options).
- Server: `SCR/work/server-ci/` (curl-based checks against a local instance on a random port).

## 8. Addenda (added by the lead after the first stages had started — binding for every stage that starts later)
A1 (firmware) One E-stop = exactly one EV line: `EV:A03|EGT=<c>` / `EV:A03|START=<us>` when a cooling purge runs (or
   the starter is kept running), `EV:A04` when no purge is needed. The `estop`/`coolstop` command handler must not print
   an additional bare `EV:A03` (today the dashboard announces a purge that is not happening).
A2 (firmware) The WEB_DATA / CONFIG_DATA lines are built in one buffer and written with a single `Serial.write` (Core-0
   prints otherwise split them); `Serial.setTxBufferSize(1024)` before `Serial.begin`. `WIFI=CONNECTING` must end after
   20 s without association (`WIFI=OFF`, one `WIFI: connect timeout` line).
A3 (firmware, SD) EVENT rows have priority over DATA rows (enqueue a DATA row only when ≥ 8 queue slots are free);
   count dropped rows; after repeated write failures retry a re-mount every 10 s instead of disabling logging until
   reboot; `SD=` in telemetry must reflect the real state.
A4 (firmware) Build id: `EV:BOOT|RST=..|VER=..|PROTO=2|BUILD=<first 8 hex chars of ESP.getSketchMD5()>` and
   `CONFIG_DATA ... | PROTO=2 | BUILD=<8 hex>` (MD5 computed once at boot, after the outputs are safe). Dashboard: show
   BUILD next to VER and compare with the `md5` of `GET /api/firmware/info` ("ECU đang chạy đúng bản trên server" / khác).
A5 (firmware) Start interlock against fuel + ignition into a stationary engine: "rotation" = `startUs > ESC_SAFE_US`
   or (RPM state VALID and rpm > 1000). Without rotation refuse (`ERR:REFUSED|NO_ROTATION|<cmd>`): `ign on` while the
   pump target is > 1000 and a valve is open; `pump <us>` > 1000 while the pump target is ≤ 1000 (i.e. STARTING the
   pump) and the igniter is on. Changing the pump value of an already running pump is never refused by this rule, and
   priming with the igniter off is unaffected. (The SD logs show the owner's sequence is starter → valve → igniter →
   pump, so the rule is transparent for the normal start.)
A6 (firmware) The task WDT must watch only the loop task (`idle_core_mask = 0`): a busy-waiting SD card in the Core-0
   SD task must not reboot a running engine.
A7 (dashboard) E-STOP and ALL-OFF controls are always visible (sticky bar; verified at 1366×768 and on a phone-size
   viewport) and stay above every modal/banner. Vietnamese text for `ERR:REFUSED|NO_ROTATION`. BUILD display per A4.
   `EV:A04` text: "Đã dừng — máy nguội, không cần thổi làm mát".
A8 (server) `UPLOAD_DIR` env (default `./uploads`) selects where operator uploads are stored, so they can live outside
   the deploy checkout.
A9 (firmware OTA) The OTA check and the OTA update never follow HTTP redirects (`HTTPC_DISABLE_FOLLOW_REDIRECTS`).
   A 30x answer → `EV:OTA_ERR|REDIRECT` (typical cause: an authentication wall in front of the URL); a 200 answer whose
   Content-Type starts with `text/` → `EV:OTA_ERR|NOT_FIRMWARE`. Neither is ever reported as new firmware.
A10 (context) The public host may sit behind an access-login wall instead of path blocking. Consequences: (1) the ECU cannot log in, so a bypass rule is needed for
   `/firmware.bin` on that wall — nothing to implement except A9 and a clear dashboard/serial message for
   `EV:OTA_ERR|REDIRECT` ("URL OTA đang bị chặn bởi trang đăng nhập — cần rule bypass cho /firmware.bin");
   (2) server: `ADMIN_TOKEN` stays mandatory for the admin endpoints (a login cookie alone is CSRF-able, a Bearer header
   is not) and the server never trusts headers added by that wall for authorisation; (3) dashboard: an API fetch that fails or is
   redirected because the login session expired must give a clear non-blocking message and must NEVER reload or navigate
   the page by itself (a reload drops the serial link to a possibly running engine).

A11 (firmware RPM; lead decisions 2026-12-06 after the adversarial review of RpmV2.h - they refine section 2.4 and A5 and
   win where they differ). Full policy P1..P9: `SCR/fix/review2/curated-mod-rpm.md`. Contract-visible parts:
   (a) `RNOISE=` gains two values, full set `CLEAN|WARN|NOISY|NO_SIGNAL|AMBIG|UNTRUSTED`. `AMBIG` = the pulse train is
       ambiguous (a second pulse per period that the relative debounce floor would remove and that is not comparator
       chatter): reported as not valid (`SIG=LOST`, `RPM=0`). `UNTRUSTED` = a VALID measurement that was not acquired from
       low speed or does not behave like a rotor (no decay with fuel and starter off): `SIG=OK`, value shown, but it is no
       proof of rotation.
   (b) New warning `EV:W08|RPM_UNTRUSTED|RPM=<n>` (at most once per 30 s with fuel off, once per 5 s with fuel on).
   (c) A5 "rotation" becomes: `startUs > ESC_SAFE_US` or (RPM state VALID and TRUSTED and rpm > 1000).
   (d) E06 (`ERR:E06|RPM=<n>|LIMIT=<n>`, format unchanged) counts every VALID value, trusted or not, and with fuel on is
       additionally evaluated on the highest self-consistent candidate while the train is AMBIG.
   (e) E07 (`ERR:E07|RPM_LOST|LAST=<n>`, format unchanged): qualification needs a TRUSTED VALID >= 30000 for 2 s with fuel
       on. Additional fast rule: qualified engine, fuel on, last VALID >= 0.85 x maxRpmLimit, valid measurement lost while
       edges continue -> trip after 2 consecutive non-VALID evaluations (<= about 400 ms) instead of 1500 ms.
   (f) `EV:W07` is not suppressed by an UNTRUSTED or AMBIG signal.
   (g) SD CSV `rpm`/`fRpm` columns are empty unless the state is VALID or STALE; `CONFIG_DATA RPM_FILTER=` reports the
       EFFECTIVE (clamped) value; a trip condition (any code, RPM module latches included) that arises while a DIFFERENT trip is
       already latched is logged once per code per latch episode (SD EVENT row + one console line `EV:TRIP2|<code>`),
       without re-running the trip side effects and without changing `TRIP=` (the first trip wins).
   (h) An interrupt-storm guard may mask the RPM interrupt for the rest of an evaluation window above 60,000 edges/s
       (state LOST_NOISY for that window).
   Dashboard (stage W3): `RNOISE=AMBIG` -> "Tín hiệu RPM mập mờ (xung đôi) - chưa dùng được", `RNOISE=UNTRUSTED` ->
   "RPM chưa đáng tin (không tăng lên từ tốc độ thấp / không giảm khi dừng)"; `EV:W08` -> non-blocking warning with the
   same meaning; `EV:TRIP2|<code>` -> one console/log line "Thêm lỗi <code> trong lúc đã ngắt" (no new banner state).
A12 (firmware; lead decision) During ESC calibration (`esccal`, valves forced closed, refused while the engine is live)
   the trip evaluators E03, E06 (both paths), E07 and the warnings W07/W08 treat fuel as OFF: for them
   "fuel on" = `fuelOn() && !escCalActive` (one helper, used everywhere). E02 stays active during `esccal`.
A13 (firmware EGT; lead decisions after the adversarial review of EgtGuard.h - they refine section 2.3 and win where
   they differ). Details D1..D7: `SCR/fix/review2/curated-mod-egt.md`. (a) E03 also trips when, with fuel on, the EGT is
   invalid for more than about half of the time over a span of about 3 s (flapping sensor), not only after 1000 ms of
   continuous invalidity; isolated invalid frames as in the recorded logs never trip. (b) The absolute over-temperature
   decision of E02 uses "2 of the last 3 accepted samples above `egtMaxLimit`" (alternating low readings must not defeat
   it); the projection rule keeps "2 consecutive" unless the log replay shows the 2-of-3 rule is also free of false
   trips. (c) `egt.ok` means: the newest ACCEPTED frame is younger than 600 ms; after a gap the first output is not fed
   unfiltered into the gradient and does not count alone towards E02; a gradient that cannot be computed is visible to
   the caller (telemetry `dEGT=`/`PEGT=` keep their formats; print `PEGT=` equal to `EGT` when no gradient exists).
   (d) The E02 report shows the sample that caused the trip. Reply formats of E02/E03 are unchanged.
A14 (firmware; lead decisions after the FINAL adversarial review - they refine sections 1-2 and A1..A13 and win where
   they differ). Full decisions, tests and acceptance numbers: `SCR/fix/review2/curated-final-fw.md` (sections A..G);
   dashboard / server counterparts: `curated-final-web.md`, `curated-final-server.md`. Contract-visible parts:
   (a) E-STOP purge decision (replaces the purge decision of section 2.2). Definitions: hot := EGT valid and above the
       purge threshold; mayBeHot := fuel or igniter energised at any time since boot, OR the reset reason of this boot is
       not power-on, OR a valid EGT sample >= 80 C seen since boot; thermal reason := hot OR (EGT invalid AND mayBeHot);
       operator cause := `estop` command or a short press of the hardware button (every trip, link loss and internal
       caller is an automatic cause). Fuel and igniter are cut first in every case. Then:
         1. thermal reason                                       -> cooling purge exactly as before (`EV:A03|EGT=<c>`);
         2. no thermal reason, starter not running               -> nothing is started (`EV:A04`);
         3. no thermal reason, starter running, operator cause   -> the starter is LEFT RUNNING at its setting, no purge
                                                                    state, no automatic stop (`EV:A03|START=<us>`, PURGE=0);
         4. no thermal reason, starter running, automatic cause  -> bounded: purge state armed, the starter is switched
                                                                    off by COOL_DONE / COOL_TIMEOUT (`EV:A03|START=<us>`,
                                                                    PURGE=1).
       `alloff` (aliases `stop`, `off`, `shutdown`) and the 3 s button hold stop everything incl. the starter and never
       purge - unchanged; `help` says so.
   (b) Serial output never blocks the control loop. While the TX ring has less free room than a reserve (every reserve
       constant <= 1900 bytes), a non-STOP line is NOT executed: the first such line of an episode is answered
       `ERR:REFUSED|BUSY|<first word>`, and when room returns one line `EV:RX_BUSY|DROPPED=<n>` reports all lines of the
       episode that were not executed. STOP lines are always executed (outputs first, their echo / status output only
       when there is room); `hb` is always processed; ERR: / EV: lines are never dropped (non-essential output leaves
       room for them); one reply = one write. (A2's TX buffer size is 4096.)
   (c) The hardware button is also sampled in the supervisor tick: two consecutive LOW samples while fuel or igniter is
       on cut fuel and ignition at once; the loop then reports ONE normal E-STOP with cause BUTTON.
   (d) E03 gains a third rule: with fuel on (A12 helper), no CONFIRMED EGT sample accepted for >= 1800 ms. Format
       unchanged.
   (e) E04 that arises while another trip is latched (`EV:TRIP2|E04`) arms the purge timer when the starter is running
       without an active purge (the one side effect a TRIP2 may have): an unattended starter is switched off by the
       existing COOL_DONE / COOL_TIMEOUT logic.
   (f) HTTP OTA. Default URL is empty; the earlier repository defaults are migrated to empty. Empty URL: the automatic
       check is skipped with one informational line, `ota check` / `ota confirm` answer `EV:OTA_ERR|NO_URL`. Automatic
       check: runs only when the engine is not live, EGT is valid and <= 100 C and the reset reason is power-on or a
       software restart; an answer 200 without `x-MD5` gives `EV:OTA_ERR|NO_MD5` and no confirm window. Manual
       `ota check`: same hot / EGT-invalid refusal (and `force`) as `ota confirm`; 200 without `x-MD5` keeps
       `EV:OTA_NEW_VER|UNVERIFIED`. A verified check stores the MD5: `ota confirm` flashes only a file with that MD5
       and prints it; any change of the URL cancels a pending window. Update errors are reported with truthful tokens
       (network / too big / not firmware / flash). A dead plain-http connection ends within about 2 minutes.
       Bootloader rollback is NOT implemented (documented limitation).
   (g) `wifi scan`: every SSID byte that is `%`, `|`, `,`, below 0x20 or above 0x7e is printed as `%XX` (upper-case
       hex); the result line is one write. WiFi connect time-out: automatic reconnects are switched off before the
       time-out disconnect and on again in the next connect.
   (h) RPM (refines A11 d): while the measurement is not VALID, a train of alternating intervals whose pair sums are
       self-consistent yields a candidate `2 x 60e6 / (pairSum x ppr)`; it is used for E06 (window and fast path) and as
       the step reference, is reported as `RNOISE=AMBIG` and never becomes VALID. With ppr 1 the chatter window follows
       the absolute filter floor. A STALE measurement may re-lock on a window median inside the plausible-step envelope
       of the last VALID value (the step check after re-lock is kept).
   (i) SD log: after a re-mount the logger continues in its file only if that file is this boot's (exists and is at
       least as long as what this boot wrote), otherwise a new file with header; when every name is taken a separator
       and the header are written before appending; refusal rows are rate-limited (first per reason + keyword per
       second, then a count row); the last 4 queue slots are reserved for trip / E-STOP / ACK / BOOT rows.
   (j) New refusal reasons: `BUSY` (see b) and, in the bench build with ArduinoOTA only, `OTA_BUSY` (energising commands
       while an upload runs).
   (k) RX framing: when a line contained a control byte and the text after the last control byte is a STOP command, that
       STOP is executed (once), whatever happened to the text before it.
   (l) Every handler that de-energises an output applies the outputs before it logs or prints.

A15 (firmware; lead decisions of ROUND 2, after the independent re-verification of the A14 work - they refine A14 and
win where they differ; details and acceptance tests: `fix/orders/order-r2-fw-rpm.md`, `fix/orders/order-r2-fw-main.md`):
 a. RPM pair candidate (refines A14 h): a pair value that contradicts a live reference set by VALID evaluations
    (ratio 1.6..2.5, not a plausible step) is first a single OCCURRENCE: reference kept, evaluation ambiguous, E06
    (window and fast path) does not act on it. A second occurrence within PAIR_HOLD_MS ESTABLISHES the pair hypothesis
    (reference raised, STEP x 2, E06 on the pair value, as A14 h) for as long as occurrences recur within PAIR_HOLD_MS.
    It is RELEASED when none occurred for PAIR_HOLD_MS and a self-consistent single train agrees with the kept
    reference. A 0.5 x reading after VALID without any pair occurrence (every 2nd pulse lost) is unchanged: STEP,
    E06 on 2 x. Priority: over-speed protection and "no wrong VALID" before "no false trip".
    At ppr 2 a steady rising-edge bounce at 15-30 % of the period reads 2 x (never VALID): accepted, pinned by a test.
 b. E-stop button in the supervisor tick (refines A14 c): the supervisor may cut on the button only while
    updateButton() has not run for more than BTN_DEBOUNCE_MS + 10 ms; a tick counts as LOW only when several reads
    spread over about 150-200 us are all LOW; two consecutive LOW ticks; the report is made once and the raw level is
    never copied into the debounced state (press / release / 3 s hold stay with the loop debounce).
 c. E-STOP purge table (refines A14 a): for the trip cause E03 the EGT counts as invalid in the purge decision
    (report `EV:A03|EGT=ERR`, or `EV:A03|START=<us>` with a running starter). ESC calibration does not set the
    "fuel or igniter energised since boot" history (only tripFuelOn() or the igniter does).
 d. OTA URL migration (refines A14 f): only the earlier default file (repository file host, repository name in either
    spelling, exact firmware path) is cleared, once per device (one-shot NVS key) and in imported files; a URL set by
    the operator is kept across boots. `ota check` with an empty URL answers NO_URL whether or not WiFi is up.
 e. Stop-line rescue (wording of A14 k aligned with the code): the rescue of a STOP word after a control byte is
    skipped when the whole stripped line is itself a STOP command (that command runs).
 f. Floods of different stop commands: bounded (longest loop pass <= 60 ms, outputs off after the first line) and
    accepted for abnormal input; pinned by a test.

A16 (firmware; lead decisions of ROUND 3, after the independent re-verification of the A15 work - they win over A15
where they differ; details and acceptance tests: `fix/orders/order-r3-fw-main.md`):
 a. E-stop button in the supervisor tick (REPLACES A15 b): the supervisor's button path never depends on the loop.
    Cut condition: two consecutive LOW samples 50 ms apart with fuel or igniter on, whatever the loop does (no gate on
    the loop's button service, no arm flag, no veto). A sample is LOW only when 4 reads at irregular offsets (about
    0 / 60 / 99 / 177 us) are all LOW, so that a spike train in step with a PWM frequency cannot cover all four.
    Reason: the A15 b hand-over between the two detectors lost real presses of 100-150 ms in rare loop timings
    (proved by the re-verification of 4d50432); stop reliability has priority over immunity against false stops.
    One physical press = one report: "the same press" = no release seen by the loop or by a supervisor sample since the
    supervisor's cut; then the loop debounce does not report again and times the 3 s hold from the cut. The raw level
    is never copied into the debounced state.
    ACCEPTED residual: interference that holds the input LOW for longer than one sample (about 0.2 ms) at two
    consecutive ticks stops the engine (one E-STOP report, no ALL-OFF); hardware remedy: RC filter on the button input.
 b. Config import (refines A15 d): `loadcfg` clears the earlier default update URL only when the imported file itself
    contains an `otaurl` line with that value.
 c. Reports of the supervisor's button cut (lead change on top of the round-3 work, `fix/notes/X-r3-lead.md`): every
    cut of something energised is reported by the loop as a normal E-STOP - once per physical press, and once more for
    each cut of something that was energised again while the button stays pressed (also when the tick falls inside a
    loop pass and `applyOutputs()` has already switched the commands off). Only a cut flag that comes back with nothing
    energised since the report (two-core race on the same press) is not reported again.
 d. One report per press at any loop timing (lead change of ROUND 4, `fix/notes/X-r4-lead.md`; replaces the 200 ms
    window of the round-3 guard): the loop does not report a supervisor button cut when this press is already
    reported (debounced level LOW, or the supervisor-press mark set) AND nothing was energised since that report
    (no forced switch-off pending from `applyOutputs()`, no fuel, no igniter command). Every other supervisor button
    cut is reported as in c.
    ACCEPTED residual: under a held, already reported button, a cut of something energised again is not reported
    when the operator's own off command is handled in the same loop pass before `applyOutputs()` (state = the
    operator's own off; the next energise attempt is cut and reported).
 e. Order of the two cores at a cut (lead change of ROUND 4): the supervisor raises its flag (`supTrip` /
    `supBtnCut`) BEFORE it writes the outputs; `applyOutputs()` looks at the flags again AFTER its own writes and
    writes valve 1, valve 2, igniter off and the pump ESC to the safe value again. The cut outputs therefore end
    off whichever core wrote last. No critical section (the LEDC write may take a lock).
    ACCEPTED: a cut output can carry a pulse of about a microsecond when the loop's write and the cut cross.

A17 (firmware, RPM module; lead decisions of ROUND 3 after the independent re-verification of the A15 a work - they
refine A15 a and win where they differ; details and acceptance tests: `fix/orders/order-r3-fw-rpm.md`):
 a. Basis: at ppr 1 the pair value is 2 x the true speed (over-read, fail-safe); at ppr 2 it is the true speed when
    the pulses are real and an evenly spaced single train can be an under-read by half. The pair value is therefore
    needed for over-speed protection at ppr 2 only.
 b. A pair candidate 1.8..2.2 x a live reference set by VALID evaluations is an occurrence whatever the age of that
    reference (a doubling is not a plausible step because the reference is old).
 c. ppr 2 only, E06 only: the over-speed check uses the pair value from the FIRST occurrence (window path counts an
    over-limit pair value; the fast path is armed at >= 85 % of the limit), and a second over-limit occurrence within
    1500 ms trips E06 even when the hypothesis expired in between. Reference, state and E07 logic stay as in A15 a.
    ACCEPTED: at ppr 2 a structured burst on a healthy, evenly spaced train above half the limit can trip E06
    (never a wrong VALID, never E07). At ppr 1 the first occurrence never feeds E06.
 d. While a pair is established, a single-train measurement 1.6..2.5 x the kept reference is another occurrence
    (never VALID); only a measurement that agrees with the kept reference ends the hypothesis.

A18 (firmware, sketch; lead decisions of ROUND 5 after the independent re-verification of the A16 work; details:
`fix/orders/order-r5-fw-main.md`):
 a. The debounce's own report of a press covers a switch-off that the supervisor's cut forced earlier in the same
    loop pass: `buttonEstop()` clears the forced mark before it reports (one E-STOP report for the press, hold and
    purge decision not restarted). A cut of something energised again AFTER that report is still reported (A16 d).
 b. ACCEPTED residual (no code change): when the timer task is preempted between its fuel check and its flag store
    while the loop handles the pending stall trip, ERR:E05 can be printed twice for one stall, or E05 can follow a
    button report after a stall of more than 800 ms. The second emergency stop finds everything off.
 c. Precision of A16 e: for the pump ESC the crossing of the loop's write and the cut can let at most one 50 Hz
    frame carry the pulse width from before the cut; the safe value is always the last one written.
 d. Test pins added for: the stall flag raised before the output writes (stall branch on its own), and the guard of
    the supervisor's report using the commanded outputs incl. ESC calibration.

A19 (dashboard; lead decisions of ROUND 2 after the independent re-verification of the dashboard work; details and
acceptance: `fix/orders/order-r2-web.md`):
 a. Text for the assistant: a `set wifi` line is masked to the end of the line, whatever the network name contains.
 b. Advanced command line: `ota confirm` asks for a second submit while the hot-engine warning is on;
    `ota confirm force` and `loadcfg` always ask for a second submit (same warnings as the buttons).
 c. Wi-Fi chip: the "could not connect" state ends with `WIFI: Disconnected` and with EV:BOOT.
 d. Both-controls step: no success toast when its commands fell into an open BUSY episode.
 e. ECU start after connect: when lines of a starting ECU arrived and no telemetry yet, the page shows a neutral
    "ECU is starting" state without the reconnect button, for at most 7 s from the first such line; it never shows
    safe or cold, names a kept active / hot state at once, and leaves STOP paths, heartbeat and the abnormal-boot
    rule unchanged. Silence without such lines stays "ECU may still be running".
 f. The fake ECU of the harness follows the firmware for the purge threshold (80 C, EGT-invalid history), the
    operator stop while cranking cold, `hb` with link time-out 0, CONFIG_DATA format and EV:BOOT VER.
 g. Nits: loopback origin is not offered as update server; hot hint points to the cooling button only when it is
    shown; the abnormal-boot banner names a reboot the operator asked for; AMBIG text per A15 a / A17.

A20 (firmware, RPM module; lead decisions of ROUND 4 after the independent re-verification of the A17 work; details
and acceptance: `fix/orders/order-r4-fw-rpm.md`):
 a. ppr 1 only: a candidate 1.8..2.2 x a live reference set by VALID evaluations contradicts it whatever the age of
    the reference (the 250 ms age cap of A17 stays for ppr 2 only). Purpose: a noise lead-in at idle speed no longer
    locks the reading.
 b. ACCEPTED, no code change, documented: (1) ppr 2, half-speed reading (second pulse invisible), the second pulse
    shows for less than 800 ms in total (pair, then evenly spaced) and vanishes: the reading returns to half speed, no
    E06 from that episode; (2) ppr 2, pair followed by an evenly spaced train for ever: never VALID, E07 after 1.5 s,
    E06 keeps working; (3) ppr 2, first-occurrence arming of the fast path: a rare over-read under dense burst noise
    below half the limit; (4) ppr 2 keeps the age cap: a noise lead-in at 0.20..0.25 x limit can end in E07
    (over-speed protection has priority over this false trip).
 c. Test pins for the rules of A17 that had none (episode span carried by every occurrence, E06 value of a doubled
    train at ppr 1, ambiguity of an occurrence while a pair is established, short pair plus mid-period train without
    E07, idle speeds of the noise lead-in test).

A21 (dashboard; lead decisions of ROUND 3 after the independent re-verification of the A19 work; details and
acceptance: `fix/orders/order-r3-web.md`):
 a. Console, console copy and download: a `set wifi` line never shows a character of the password, parsed as the
    firmware parses it (also without a blank after a quoted name). `set wifi off` / `disconnect` and a name without
    password stay readable.
 b. Both-controls step, starter-only branch: no "starter raised" toast when the command fell into an open BUSY
    episode.
 c. Test pins for the start-up state (grace counted from the first line, link-lost banner hidden, runtime NVS line),
    the BUSY episode over a reconnect, and the sub-rules of the round-2 nits; loopback check also for `localhost.`
    and `0.0.0.0`.
 d. ACCEPTED: the start-up state can delay the link-lost banner up to 7 s when start-up lines were seen and
    telemetry never comes (A19 e).

## A22. RPM module after the verification of 85a7fe9 (13/12, lead decision; newer than A20)

a. The ppr-1 rule of A20 a stays as it is. Its cost is ACCEPTED and documented: a real step of 1.8..2.2 x across a
   signal gap or while a pair is established is not believed until the reference expires (RELOCK_MS); the reading
   stays not VALID (E07 when qualified, qualification delayed); the E06 value follows the higher candidate; with
   random pulse loss after an established pair the E06 value can be 0 for up to about 1 s. Measured by the
   verifier: no real E06 lost in 60,000 differential runs; E06 later in 61 of 12,064 crossings (2 by more than
   100 ms), earlier in 6; false E06 3718 -> 3546; E07 with the signal present 163 removed, 36 new (31 of them in
   runs where the earlier header never qualified because its reading was locked). Reason for keeping the rule: the
   earlier trips of the older header in those runs came from a reading locked at 2 x, i.e. from a wrong reading; the
   rule removes the idle lock (E07 627 / 601 of 960 -> 0) and a net 172 false E06.
   Owner option (final report): take the one line out again - idle noise then locks the reading at ppr 1 as before.
b. No functional change of RpmV2.h in round 5: comments (the limit of a, corrected rationale of contradicts()),
   a pin for the mutant "ppr-1 doubled train refreshes the reference time" (removed from the accepted list), INFO
   rows for the limit of a. Order: fix/orders/order-r5-fw-rpm.md.
c. Possible later improvement, NOT done: at ppr 1, when a clean train stays self-consistent at the new rate for
   longer than PAIR_FACT_MS, hand the reference over instead of waiting RELOCK_MS (verifier's proposal). It needs
   its own differential verification; every change in this part has so far moved risk from one case to another.


## A23. RPM module after round 5 (13/12, lead decision; newer than A22) — end of the RPM work of this session

a. Round 5 is accepted as delivered: no functional change (the header without comments is identical to 85a7fe9);
   pin P18ah for the mutant "ppr-1 doubled train refreshes the reference time" (no longer on the accepted list);
   INFO rows P18ai, P18aj, P18ak; header comments with the ppr-1 limit and the corrected rationale of contradicts().
b. Measured on the new INFO rows, previous header (a2e18de) against the current code (85a7fe9), by the lead:
   - P18ai (an evenly spaced 2 x train right after noise that outlasted the reference: VALID at 2 x the true speed,
     reading locked): 3 of 96 runs on both. ACCEPTED limit, over-read (E06 at about half the limit, E07 when
     qualified). A candidate change (apply the doubling / up-step check to an ambiguous extension of a reference
     that is no longer VALID-derived) is NOT made: it needs its own differential verification.
   - P18aj (a pair for 1 s at idle, 1 s later +50k RPM/s to 1.1 x the limit, 10..30 % random pulse loss; 48 runs):
     E06 more than 100 ms late 19 -> 21, more than 1 s late 6 -> 7 (worst 2045 ms on both), no E06 within about 2 s
     3 -> 3. Without pulse loss E06 comes after 35..38 ms. ACCEPTED limit, documented with these numbers: overspeed
     protection needs a pulse train without random loss. A candidate change (a floor for the E06 value from the
     counted pulse rate while no self-consistent candidate exists) is NOT made: it trades late trips under loss
     against false trips under noise and needs its own design and verification round. Owner decision in the final
     report.
     Lead measurement afterwards (exp/est.cpp of the round-5 work directory, current code, 32 runs per cell):
     pulse loss alone, no pair before - E06 at most 63 / 126 / 126 / 409 ms late at 10 / 20 / 30 / 40 % loss, none
     missing; with the 1 s pair before - more than 100 ms late 2 / 14 / 19 / 9, more than 1 s late 0 / 2 / 10 / 6,
     no E06 0 / 1 / 8 / 23 of 32. The weak spot is therefore a reading that is NOT VALID when the loss sets in:
     re-acquisition needs 8 loss-free periods in a row, meanwhile there is usually no self-consistent candidate
     (E06 value 0), and E07 is not armed below the qualification speed. README: operator rule "fuel on and SIG
     other than OK: overspeed protection is not guaranteed" (commit cb51cf5).
   - P18ak (noise during an acceleration to 2.1 x at ppr 1, 180 runs): E07 114 -> 122; the E06 value of the rows
     that are not VALID after the noise is never 0 and never below 0.919 x the true speed on both; above 1.1 x in
     one run on both (the reading locks at 2 x). The one-sided statement is not pinned.
c. No further RPM round in this session. Documentation: README (ppr-1 paragraph) carries the numbers of b
   (commits 1ef4325, cb51cf5).


## A24. RPM module: measurements after the fact check of the final report (13/12, lead decision; newer than A23)

a. Correction of A23 b (last sentence of the lead measurement there): "the weak spot is a reading that is NOT VALID
   when the loss sets in" is too wide. Lead measurement (experiment estn.cpp, current code, 32 runs per cell;
   `SCR/lead_noise/summary.txt`, archived in work-experiments-rpm-r6.zip):
   - random-phase extra pulses for 1 s that END before the acceleration (one per period, one in half of the
     periods, three per period), then 10..40 % random pulse loss: as pulse loss alone. Acceleration 1 s after the
     end of the noise: E06 at most 41 / 92 / 131..366 / 691 ms late at 10 / 20 / 30 / 40 % loss, none missing.
     Acceleration 0 / 0.1 s after it: at most 177 ms up to 30 % loss; with 40 % loss one run of 32 at 1493 ms and
     two without E06 in the densest case.
   - a regular extra pulse (a pair) for 1 s: the long delays of P18aj. They do not depend on how long ago the pair
     ended (1 / 2 / 3 s measured: no E06 in 1 / 0 / 1 of 32 runs at 20 % loss, 8 / 10 / 9 at 30 %, 23 / 21 / 16 at
     40 %): after a pair that lasted longer than PAIR_FACT_MS the single train at constant speed stays ambiguous
     (reading not VALID, E06 on 2 x its value) for as long as it continues and each value is within 0.8..1.25 x
     the one before: at constant speed without end, and through a rise of +50k RPM/s from about 17,400 RPM or more
     (E06 then trips at about half the limit: 14 of 32 runs at +50k RPM/s, 32 of 32 at +20k RPM/s). Only a rise that
     is fast relative to the speed ends it (+50k RPM/s from 12k..15k). (Correction of the first wording "it becomes
     VALID again when the speed changes", found by the engineer of round 6.) On a clean train with a fast relative
     rise E06 comes after 38..40 ms.
b. NEW measured limit (no change of behaviour in any round of the new module; against the original firmware see e):
   noise that CONTINUES through the acceleration. One extra pulse
   at a random phase in a share of the periods, from idle (0.20 / 0.25 x limit, limit 60k / 100k, reading VALID
   before), +50k RPM/s to 1.1 x limit, NO pulse loss, engine not qualified (idle below 30,000 RPM): share 5 % - E06
   at most 68 ms late; 10 % - at most 382 ms; 20 % - at most 1327 ms (later than 1 s in 4 of 32); 30 % - no E06
   within 2 s in 21 of 32; 50 % and 75 % - none in 32 of 32; 100 % - none in 20 of 32 (in 5 more runs a false E06
   before the crossing would have stopped the engine). Cause: no self-consistent train and no pair candidate, so
   the E06 value is 0 (trace in the summary). The module then relies on E07, which needs a qualified engine: with a
   qualified engine (limit 120k / 160k, idle 36k / 40k, 50k and 150k RPM/s, shares 10..100 %) fuel was cut by E07
   or E06 no later than 1 s after the crossing in every run (16 per cell). Not qualified: only EV:W07
   (RPM_UNVERIFIED) every 5 s.
   This is the measured form of the accepted limit "noise that dominates the pickup signal can hide a real
   over-speed" (review_final_note (3)). It does not need a dominating tone: sporadic extra pulses in about a third
   of the periods are enough while the engine is not qualified.
c. Decisions:
   - No functional change in this session (as A23 c). Candidate remedies for the owner's decision, NOT made:
     (1) a trip when fuel is on and the reading has been unverified for longer than a set time (the W07 condition
     promoted to a trip): bounds the unprotected time, costs availability with a bad sensor; (2) a ceiling from the
     counted pulse rate for the E06 value while no self-consistent candidate exists (over-reads under noise: the
     safe side; under-reads under loss). Each needs its own design, changes in the sketch, the dashboard and the
     documents, and an independent verification.
   - Round 6, tests and comments only (order-r6-fw-rpm.md): correct the header comment (the "about 1 s" of the
     ppr-1 limit understates the measured result; state the persistence of the state after an established pair;
     state the limit of b in the protection paragraph), INFO rows for a and b, and a pin for the qualified case if
     it holds on the whole grid.
   - Documentation: README ppr-1 paragraph and operator rule (EV:W07 or SIG other than OK with fuel on = no
     over-speed protection), assistant prompt of the server (its ppr-1 sentence said "about 1 s").
d. The stop-button change of the fifth round of the sketch (eab9704) had only the lead's check. Independent
   verification started 13/12 (report: reverify-r5-fw-main.md).
e. Comparison with the RPM algorithm of the ORIGINAL firmware (lead, 13/12; `SCR/lead_noise/estold.cpp` = rpmISR() +
   updateRpm() of the default branch ported for "starter off, pump on"; same trains and seeds; a port by the lead,
   to be checked by the independent verification of this round). At the old default limit 160,000 the old check
   could never trip (candidates above 160,000 were discarded, the 450 us filter rejected every pulse above about
   133,000 RPM); with a lower limit (60k / 100k, 32 runs per line):
   - clean signal, +50k RPM/s from 12k..15k: old reading collapses to 0, no E06 in 16 of 32 (new: 0 of 32, 40 ms);
     +20k RPM/s: old 300 ms late, new 44 ms;
   - random pulse loss 10 / 20 / 30 / 40 %, +20k RPM/s: old at most 353 / 772 / 1913 ms and none in 0 / 0 / 14 / 32;
     new at most 45 / 76 / 165 / 472 ms, none missing;
   - pair for 1 s, then the same loss: old as loss alone (the old mask ignores the pair); new none in 0 / 0 / 1 / 15,
     at most 238 / 211 / 2291 / 2239 ms; without loss the new module trips at about half the limit (the continuing
     2 x ambiguity) in 32 of 32;
   - three random extra pulses per period, continuing: old no E06 in 32 of 32; new none in 0..1 of 32;
   - ONE random-phase extra pulse in a share of the periods, continuing, engine not qualified: at +20k RPM/s no E06
     after the crossing at share 20 / 30 / 50 / 75 %: old 0 / 2 / 16 / 20 of 32, new 0 / 17 / 32 / 28 of 32; at
     +50k RPM/s old 16 / 18 / 31 / 31 (16 of them the clean-signal collapse), new 0 / 21 / 32 / 32.
   Per limit (16 runs per line, `cmp_old_new3.out`; the sums above mix two limits): limit 60k, +20k RPM/s, share
   20 / 30 / 50 / 75 %: old no cut in 0 / 0 / 0 / 4 of 16 (trips 0.2..0.3 s late), new 0 / 10 / 16 / 13; limit
   100k, +20k RPM/s: old 0 / 2 / 16 / 16, new 0 / 7 / 16 / 14 (the old 450 us raw-edge filter rejects the real
   pulse after a noise edge there, so the old reading falls); limit 60k, +50k RPM/s: old no cut in 16 of 16 on the
   clean signal and in 16 / 16 / 15 / 15 at these shares (the collapse of the old reading), new 0 / 10 / 16 / 16;
   limit 100k, +50k RPM/s: old 0 / 2 / 16 / 16, new 0 / 11 / 16 / 16.
   So the statement "not a regression" holds for every measured case except one band: a continuing sparse
   random-phase extra pulse (about 30..75 % of the periods), an unqualified engine, a LOW limit (60k) and a gentle
   acceleration (+20k RPM/s) - there the old algorithm, which accepted such pulses into its median and so read high,
   cut in 16 / 16 / 12 of 16 runs where the new module has no E06 value in 10 / 16 / 13 of 16. This goes into the
   final report as the first open decision (c stays: no functional change without the owner; the remedy of
   c (1)/(2) is the recommended next step).
g. Outcome of d (wf verify r5-fw-main, 13/12): eab9704 is correct - R5-1, R5-2, R5-3 FIXED, R5-4 RIGHTLY_REJECTED,
   nothing open (explorer 18,100 + 39,100 schedules: no output on again, no duplicate or missing button report;
   21 mutants). One NEW finding, LOW and PRE-EXISTING (identical on a6bb8ea): one physical press can give two
   E-STOP reports when the press was reported by the supervisor and a supervisor sample falls in the release
   bounce (the debounce then accepts a second "press"): one more report line and SD row, the 1.5 s hold restarted,
   the purge decision taken again; no output can be energised. LEAD DECISION: accepted and documented as a residual
   of the A16 a class (README, final report); no code change (the level `supBtnHigh` must not be treated as a raw
   change in `updateButton()` - it would block the debounce while nothing is energised; a remedy would need a
   one-shot edge flag from the supervisor and a round of its own).
f. Round 6 (commit 527dabb, notes X-r6-fw-rpm.md): done as ordered - comment lines of RpmV2.h only (the header
   without comments is identical to bcb1068), rows P18al / P18am / P18an (information) and P18ao (check);
   policy_tests 102 PASS / 0 FAIL / 13 INFO; targeted mutation run 59 mutants: 46 killed, 0 survived, 13 accepted.
   The statement of b for a QUALIFIED engine is corrected: every run is cut by E07 or E06, but not within 1 s - at
   the latest 1476 ms after the crossing on the grid of P18am (16 of 1280 runs later than 1 s; 35 of 2560 and
   1515 ms on a wider grid), because VALID evaluations in between restart the 1.5 s of E07. Lead check in a clean
   clone: tests/host/run.sh 3 suites passed, both images unchanged in size (1,229,200 / 1,282,416 bytes, 0
   warnings). Complete mutate.sh at 1ef4325 (the header code is the same): 187 mutants, 174 killed, 0 survived, 13
   accepted.
h. The final independent verification planned in c (round 6, the lead's measurement tool, the port of the original
   algorithm, the wording of README / assistant prompt / final report) was NOT run: the owner asked on 13/12 to stop
   spending on further rounds. Its orders exist (orders/order-v6-measure.md, orders/order-v6-text.md). The final
   report says which statements have only the lead's check.

### A25 (20/12) - outcome of the independent verification of the last rounds; round 7 (comments and tests only)

a. Verified independently at `feb4640` (reports `fix/review2/reverify-r6-fw-rpm.md`, `reverify-v6-lead-measure.md`,
   `reverify-v6-text-a.md`, `reverify-v6-text-b.md`, `reverify-r3-web.md`): RPM rounds 5 and 6 are comment-only in
   the header and additions-only in the tests, the pins can fail; the lead's measurement tool reproduces to the line
   and the port of the original algorithm is faithful for the modelled case; dashboard round 3 holds (5 of 5). No
   code defect was found. Wrong or too optimistic were statements in the header comment, the README, the assistant
   prompt, the final report, addendum A24 and the pull-request description - see b.
b. Corrected facts (they replace the corresponding sentences of A24 a, A24 e and of carry-forward section M):
   1. Qualified engine under continuing noise: always cut by E07 or E06, but up to 1.86 s after the crossing
      (185,792 runs; later than 1.5 s mainly when the noise starts during a rise of 100k..150k RPM/s), not "at most
      about 1.5 s".
   2. Established pair + pulse loss: "up to about 2 s late or absent" was the length of the measurement window. With
      6..10 s: 20 % loss up to 3.7 s late; 30 % up to 6.2 s late, none within 6 s in 10 of 768; 40 % none within 6 s
      in 238 of 768 (within 10 s: 18 of the 23 "none" runs of the 32-run cell cut 3.2..10.1 s late, 5 never).
   3. Noise that ended before the loss: usually as pulse loss alone, but in rare runs several seconds late or
      absent (40 % loss: worst 5.75 s, none within 6 s in 4 of 3,456) - random-phase noise can itself establish a
      pair or stretch the reference.
   4. Continuing noise, not qualified, 30 % share: of the 21 of 32 runs with no E06 within 2 s, 16 cut 2.4..8.1 s
      late and 5 never (10 s window); at 50 % all 32 never.
   5. State after an established pair at +50k RPM/s: persists in every run from about 22,500 RPM, at 20,000 RPM in
      38 of 48 (lead: 6 of 8), at 17,000..17,400 RPM in 1 of 8; "17,400 RPM or more" was wrong.
   6. Old versus new: the statement "worse than the original in one band only (limit 60k, +20k RPM/s)" was wrong.
      Under a continuing sparse random-phase extra pulse while the engine is not qualified, the original algorithm
      (in its most favourable case: starter off for more than 2 s) cut in many runs where the new module does not,
      or much earlier: limits 40k..100k, accelerations 10k..30k RPM/s (and +50k at 80k..100k), from about 30 % of
      the periods (20 % when pulse loss is added, or for latency) up to 100 %. The row "dense noise: new cuts, old
      does not" was an artifact of the tool (noise pulses 4 % of the period fall below the 40 us minimum pulse width
      above 60,000 RPM): with a realistic width both are blind (no cut in 15..16 of 16). Unchanged: at the original
      default limit (160,000) the original can never trip; the new module is better under pulse loss, after a pair,
      under bursts and at fast accelerations from a low idle. With the starter on or in its 2 s transition the
      original is worse than in the modelled case.
   7. Operator rule: when the noise starts together with the throttle opening, at +50k RPM/s the reading is not OK
      only 0.7..1.5 s and `W07` 0.8..1.6 s before the crossing. The rule therefore is: with fuel on, if `SIG` is not
      `OK` or `EV:W07` appears DURING AN ACCELERATION, close the throttle or stop at once; at steady speed do not
      open the throttle and stop if it lasts longer than 1-2 s.
c. Round 7 (`fix/orders/order-r7-fw-rpm.md`): header comment corrected to b, presentation of P18al / P18am, new rows
   for b.1 (with a check: a qualified engine is cut within 2.5 s), b.2, b.3, b.7 and for dense noise with a fixed
   pulse width. No functional change. Functional options (how STALE evaluations count for E07; a trip or a throttle
   interlock while the reading is unverified) stay with the owner.
d. Dashboard: one check added to scenario s31 (start sequence, BUSY episode open at the step and closed before the
   message): passes on the page, fails on the mutant that reads the BUSY state when the message is shown.

### A26 (20/12) - second verification of round 7; follow-up by the lead (comments and tests only)

a. Verified independently at `7e12dfd` (report `fix/review2/reverify-v7-rpm.md`, order `fix/orders/order-v7-rpm.md`):
   round 7 is comment-only in the header (preprocessed text and object files identical), every number of the comment
   is the printed value of the row it names, the old rows are unchanged, the new rows measure what they print,
   L01..L07 are killed. No code defect. A qualified engine under continuing noise was cut in every one of 228,480
   further runs, latest 1874 ms after the crossing.
b. Corrected facts (they replace A25 b.1 and the numbers of A25 b.7 where they differ; details: carry-forward N.12):
   1. Qualified engine, noise present before the rise: "at most 1.5 s" holds on the grid of P18am only (limits
      80k / 100k). Limit 60k, rise 100k..200k RPM/s: up to 1.77 s (new row P18aw; 1759 ms on the verifier's grid,
      later than 1.5 s in 166 of 50,400 runs). The bound of every grid measured so far is 1.9 s.
   2. Noise that starts together with the throttle: with 100 us pulses in 30 % of the periods the reading is not OK
      only 0.47 s before the crossing at +50k RPM/s (`W07` 0.56 s), 1.75 s at +20k RPM/s; at +100k RPM/s
      0.25..1.19 s. The operator rule of A25 b.7 is unchanged.
   3. Numbers that come from one grid are named as such (state after a pair, pair + loss, ended noise): N.12 c.
c. Test coverage: two weaker variants of the E07 rules passed every row of round 7 (a loss run of 1.599 s; the fast
   rule armed from 86..87.4 % of the limit instead of 85 %), because P07c / P07d compared the 100 ms rows of the
   simulator, which are the module's evaluations only for a loop without jitter. Follow-up: an evaluation trace on
   the module's own evaluation clock, both rows rewritten on it with loop jitter and a boundary pair at 85 %, P18aq
   tightened to 2.0 s over three grids, six new mutants (L08..L13; 200 in total). L13 (the fast count kept over
   non-VALID evaluations that do not count) survives and is accepted with its reason: E07 then comes at the same
   evaluation or earlier, never later, in a sequence no row has.
d. The follow-up changes comment lines of `RpmV2.h` (same tokens), tests, `mutate.sh` and the two READMEs. It was
   done and checked by the lead only (clean clone: complete `run.sh`, both compiles, the mutants of the E07 rules).
   No functional change; the functional options stay with the owner (A25 c). A quick measurement for one of them
   (STALE evaluations count for the loss run, and the run ends only after two consecutive VALID evaluations), lead
   only and not verified, on the grids of P18am / P18ap: latest cut 705 / 1576 ms instead of 1476 / 1862 ms, at the
   price of stops by E07 before any over-speed in 242 / 254 of 256 runs at a 20 % / 30 % share instead of 49 / 181.
   Not measured on the grid of P18aw.
