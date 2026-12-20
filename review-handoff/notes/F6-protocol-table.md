# F6 - command -> conditions -> reply table (derived from the code, ECU_ManualV1.ino after F6) and diff against SPEC

Derived with `grep -n 'cmd == \|cmdArg(cmd\|startsWith(' ECU_ManualV1.ino` over handleCommand() (lines ~1890-2270) and
reading every branch. "live" = engineLive() (starter, pump, valve or igniter on). Refusal reply format is always
`ERR:REFUSED|<REASON>|<keyword>` + SD EVENT row `REFUSED <REASON> <keyword>` (refuse()).
Framing (processSerialRx, F4, unchanged by F6): `-> [RX OK]: ` (valid CRC) / `-> [RX Received]: ` (plain) echo,
`-> [RX NOISE DROPPED]: `, `-> [RX STALE DROPPED]: `, `-> [RX OVERFLOW DROPPED]`; `hb` never echoed; password `****`.
Every STOP command (estop coolstop alloff stop off shutdown pump off ign off valve1 off valve2 off starter off esccal
cancel esccal off) first ends a running ESC calibration (`ESC CAL cancelled.`).

| command (aliases) | conditions | reply / effect | SD row | SPEC |
|---|---|---|---|---|
| help | TX ring has room for 1.6 kB | full command list (one write); else `help: serial output busy - send help again.` | - | 2.7 updated help: OK (busy line = F6 addition, F3-H13) |
| status | always | one line `EGT=..|dEGT=..|RPM..SD=..|TRIP=|LINK=|PURGE=|LIVE=|WIFI=|BUILD=` (one write) | - | not in contract (console); extended |
| showcfg (cfg) | always | setup block: limits, link time-out, set points/steps/ramps, ppr, rpmfilter (effective), rpmedge, wifi ssid (`|`->`?`), ota url, ESC periods, `SD= | BUILD= | VER=8.0 | NVS up to date|write pending (engine live)` | - | 2.7 OK |
| getcfg | always | `CONFIG_DATA|... | LINK_TO=.. | PROTO=2 | BUILD=<8 hex>` (one write) | - | 1.2/1.3 + A4 OK |
| rpmdetail | always | one RPM_DETAIL line | - | F3 |
| rpmdetail on / off | on: not live (ENGINE_LIVE) | `RPM detail ON.` / `RPM detail OFF.` | - | 1.2 OK |
| rpmreset | not live | `RPM stats reset.` | - | 1.2 OK |
| set rpmfilter <20..250> | not live; RANGE | `rpmFilterUs=<n>` (+ clamp notice) + CONFIG_DATA | - | 1.2 OK |
| set rpmedge rising/falling | not live; other word -> `ERROR: set rpmedge rising|falling` | `rpmEdge=..` + CONFIG_DATA | - | 1.2 OK (word error text kept from before) |
| set ppr 1/2 | not live; RANGE | `OK` + CONFIG_DATA | - | 1.2 OK |
| set startset/pumpset <1000..2000>, set startstep/pumpstep <1..100>, set linktimeout <0/1000..10000>, set pegtmax/egtmax <300..1200>, set maxrpm <5000..250000> | RANGE (strict parse); allowed live (NVS write deferred) | `<name>=<v>` + CONFIG_DATA | - | 1.2 OK |
| set rpmcal on/off | always | `RPM CAL: no-op (RPM v2)` | - | 1.2 OK |
| set pumpramp/starterramp on/off | refused during esccal (ENGINE_LIVE) | `PUMP RAMP ON|OFF` / `STARTER RAMP ON|OFF` + WEB_DATA | - | existing |
| sdstatus | always | `===== SD LOG STATUS =====`, `state=<NOT_STARTED|OK|RETRY|FAILED (re-mount every 10 s)> | logging=ON|OFF | file=.. | SD=..`, `writeFails= | remounts= | dropped= | queueFree=n/32`, hint line when not started, pins line | - | 2.7 (dropped count) OK |
| sdtest | always | `SD test mark logged.` or `SD test: not logged (SD log off, not running or queue full).` | `SD_TEST_MARK` | existing (truthful now) |
| set sdlog on | not live | `SD log ON`; starts the logger if none runs (no card at boot) | `SD_LOG_ON` (or BOOT SD_LOG_READY) | 1.2 OK |
| set sdlog off | not live | `SD log OFF`, telemetry `SD=OFF` | `SD_LOG_OFF` | 1.2 OK |
| set wifi <ssid> <pw> / set wifi "<ssid>" <pw> | not live; RANGE (empty SSID, >32/63 chars, unterminated quote) | `WIFI: Connecting to '<ssid>'...` + WEB_DATA; after 20 s without association `WIFI: connect timeout`, WIFI=OFF | - | 1.2 + A2 OK |
| set wifi off (disconnect) | not live | `WIFI: Disconnected & saved.` + WEB_DATA | - | existing |
| wifi status | always | `WIFI: CONNECTED | IP=.. | RSSI=.. dBm` / `WIFI: CONNECTING...` / `WIFI: DISCONNECTED` | - | existing |
| wifi scan (scan wifi) | not live | `WIFI: Starting async scan...`, later `WIFISCAN: ...` / `WIFISCAN: NONE` | - | 1.2 OK |
| ota check (set ota check, check ota) | not live | `HTTP OTA: Manual check requested by user...` + one EV:OTA_* | OTA rows (F5) | 2.6 OK |
| ota confirm [force] (set ota confirm [force]) | not live; without force: EGT_INVALID / ENGINE_HOT (> 100 C) | `HTTP OTA: No update pending to confirm.` or update | `ALL_OFF|CAUSE=OTA|..` + OTA rows | 1.2/2.6 OK |
| ota cancel (set ota cancel) | always | `HTTP OTA: CANCELED by user.` + `EV:OTA_CANCELED` / `HTTP OTA: No update pending.` | - | 2.6 OK |
| set ota on/off | default build: `ERR:REFUSED|DISABLED|set ota`; bench build: on refused live, needs WiFi | `OTA: Enabled (..)` / `OTA: Disabled.` | - | 1.2 OK |
| set ota url <url> / set ota host <url> | not live; RANGE (>= 192 chars) | `HTTP OTA: Host URL set to -> <url>` + CONFIG_DATA (cancels a pending update with EV:OTA_CANCELED) | - | 2.6 OK |
| starter <1000..2000> / starter off | RANGE; refused during esccal (ENGINE_LIVE); never by latch/hold; cancels the purge | `STARTER=<us>` / `STARTER OFF` | `STARTER <us>` / `STARTER OFF` | 1.2 OK (esccal refusal from F4) |
| pump <1000..2000> / pump off | RANGE; esccal (ENGINE_LIVE); > 1000: TRIP_LATCHED, ESTOP_HOLD; raising: EGT_INVALID; no valve: `ERR:E01`; starting it with the igniter on and no rotation: NO_ROTATION | `PUMP=<us>` (+ `EV:A01` when 1000 closes the valves) / `EV:A01` or `PUMP OFF` | `PUMP <us>` / `PUMP OFF`; `ERR:E01|PUMP_NO_VALVE` (F6) | 1.2 + A5 OK; SPEC: EGT_INVALID for any pump > 1000 - firmware allows LOWERING a running pump (F2/F4 decision, fail-safe direction) |
| ign on | esccal; TRIP_LATCHED; ESTOP_HOLD; fuel flowing (pump > 1000 + valve) without rotation: NO_ROTATION | `IGN ON` | `IGN ON` | A5/A11c OK |
| ign off | always | `IGN OFF` | `IGN OFF` | - |
| valve1/valve2 on | esccal; TRIP_LATCHED; ESTOP_HOLD; EGT_INVALID | `VALVE1 ON` / `VALVE2 ON` | `VALVE1 ON` / `VALVE2 ON` | 1.2 OK |
| valve1/valve2 off | always | `EV:A02` (last valve closed while pumping: pump off) or `VALVE1 OFF` / `VALVE2 OFF` + WEB_DATA | `VALVE1 OFF` / `VALVE2 OFF` | existing |
| esccal start | TRIP_LATCHED, ESTOP_HOLD, not live | calibration warning + phases | - | 1.2 OK |
| esccal cancel / off | - | `ESC CAL cancelled.` (active) / `ESC CAL: not active.` | - | existing |
| estop / coolstop | always | exactly one of `EV:A03|START=<us>`, `EV:A03|EGT=<c>`, `EV:A03|EGT=ERR`, `EV:A04` | `<that EV>|CAUSE=CMD|PUMP=|IGN=|V1=|V2=` (values before the cut) | A1 OK; fw-conn-5 |
| alloff / stop / off / shutdown | always | `EV:A05` | `ALL_OFF|CAUSE=CMD|PUMP=|START=|IGN=|V1=|V2=` | existing + fw-conn-5 |
| ack | refused while fuel on (ENGINE_LIVE) | `EV:ACK|E0n` / `EV:ACK|NONE` + WEB_DATA | same text | 1.2 OK |
| savecfg / loadcfg | not live | F4 texts (`Config reloaded.` + CONFIG_DATA + WEB_DATA / `Config reload failed!`) | - | 1.2 OK |
| hb | - | no reply, arms the link watchdog (`EV:LINK|ARMED`) | `EV:LINK|ARMED/DISARMED` | 1.2 OK |
| anything else (rpmlearn, ...) | - | `Unknown command. Type help` | - | 1.2 OK |

Automatic lines (not commands): `EV:BOOT|RST=..|VER=8.0|PROTO=2|BUILD=<8 hex>` (A4; SD row), button press = estop
(`CAUSE=BUTTON` row, `-> [BUTTON]: EMERGENCY STOP ...`), 3 s hold = `EV:A05` (`ALL_OFF|CAUSE=BUTTON` row), trips
`ERR:E02..E07|...` (SD row, preceded by the EV:A03/A04 row with `CAUSE=E0n`), `EV:TRIP2|E0n`, `EV:A06|COOL_DONE|..` /
`EV:A06|COOL_TIMEOUT`, `EV:W07|RPM_UNVERIFIED`, `EV:W08|RPM_UNTRUSTED|RPM=n`, `WIFI: connect timeout`,
`SD LOG: card write failed - logging paused, re-mount tried every 10 s.` / `SD LOG: card back - logging resumed in
<file> (dropped rows: n).` (SD rows `SD_LOG_FAIL|FAILS=n`, `SD_LOG_RESUMED|DROPPED=n`), WEB_DATA every 500 ms.

## Diff against SPEC (1.2, 1.3, 1.4, 2.7, A1..A4)
- 1.3 `EV:BOOT` and CONFIG_DATA: `|BUILD=<8 hex>` appended per A4 (A4 wins over 1.3).
- 1.3 RNOISE set: `AMBIG|UNTRUSTED` added per A11a.
- 1.3 WEB_DATA keys/order: unchanged (strict regex in tel_single_write, every state); one physical line, one write.
- 1.4 SD: header + `sig,trip` columns; trips, fuel-command refusals (incl. ERR:E01 now), boot reason and ACK logged.
- 2.7: logidx in NVS, short probe; dropped count in sdstatus; help/showcfg updated; no dead learning code / unused
  globals found (scripted check: every top-level name is used at least once besides its definition).
- Deviations: TX ring 4096 (A2 says 1024; F3 deviation kept, needed for the RPM service cadence); EGT_INVALID does not
  refuse LOWERING a running pump (earlier stages, fail-safe).
