# Verification of review round 2, dimension fw-proto (serial protocol and configuration)

Verifier work directory: SCR/fix/review2/work/fw-proto-verify/
- `repo/` is a copy of the firmware and the sim, plus the reviewer's `scenarios_review.inc` and my experiments `v_merge_gap` and `v_refuse_flood`.
- `fixrepo/` is the same copy with the reviewer's prototype fix applied.
- `build/harness` and `build/harness_fix` are the two binaries.
- `web/v_ssid_inject.js` is a dashboard harness scenario.
- `objs/` holds the core 3.3.11 objects I disassembled: `uart.c.obj` and `ringbuf.c.obj`.

Tree: HEAD c293472, working tree clean, firmware .ino sha256 4f570a23.. (the same tree as the reviewer's). The repository was not modified.

## Verdicts

| id | verdict | severity (reviewer -> mine) |
|---|---|---|
| fw-proto-1 | CONFIRMED | high -> **medium** |
| fw-proto-2 | CONFIRMED, plus an escalation I demonstrated | low -> **medium** |
| fw-proto-3 | CONFIRMED (narrow) | low -> low |
| fw-proto-4 | CONFIRMED, pre-existing (not a regression) | low -> low |

### fw-proto-1: serial burst blocks loop() (lead question a)

**Reproduced** with my own build of the reviewer's experiments (`BURST=.. ./build/harness exp rv_burst`). Every number in the report repeats to 0.1 ms:

| burst | worst loop pass | result |
|---|---|---|
| 25 x showcfg | 930.8 ms | ERR:E05 at 962 ms |
| 20 x showcfg | 676.9 ms | no trip |
| 300 x x | 885.2 ms | E05 |
| 170 x cfg, purge state | 8233.9 ms | task-WDT panic at 8000 ms, all pads 0 (purge lost) |
| 144 x showcfg + OVERSPEED/OSJUMP | 6977 ms | no ERR:E06 at all; supervisor fuel cut at 803.7 ms; reported as E05 |
| 143 x showcfg + estop | 6929.5 ms | the estop's EV line comes at 6929.5 ms |
| 576 x x + button, purge state | 2010 ms | button handled at 2043.7 ms |

Additional measurement of a realistic trigger: a pasted script of identical limit setters on fuel (each one prints its echo, a reply and a CONFIG_DATA line).

| setters | worst loop pass |
|---|---|
| 8 | 0.1 ms |
| 12 | 44.9 ms |
| 16 | 182 ms |
| 20 | 346 ms |

These are sim figures; real hardware blocks longer (see below).

**Core facts, checked against the 3.3.11 sources and objects:**
- `HardwareSerial::write` calls `uartWriteBuf`, which holds `UART_MUTEX` around `uart_write_bytes` (esp32-hal-uart.c:1771-1779).
- `uart_tx_all` (disassembled from libesp_driver_uart.a) works like this for every write call:
  - It takes `tx_mux` with portMAX_DELAY.
  - It enqueues a **12-byte event item** with portMAX_DELAY.
  - It then loops: chunk = min(xRingbufferGetCurFreeSize, rest), followed by xRingbufferSend(portMAX_DELAY).
  - When the current free size is 0 it **busy-polls** xRingbufferGetCurFreeSize. The loop task spins on CPU1 rather than sleeping.
- Every ring item has an 8-byte header and is 4-byte aligned. One write therefore occupies about 20 + 8 + align4(n) ring bytes.
- That multiplies the ring usage of the many-small-print replies by 2 to 4:
  - `rxEcho` is 3 writes (prefix, text, "\r\n").
  - `refuse` is 5 writes.
  - `showCfg` is about 26 writes.
- So the reviewer's "the sim is a lower bound" is correct. My estimate: the 'x' burst holds only about 1 kB of data in the 4 kB ring on real hardware, which adds about 0.27-0.3 s of blocking.

**What `availableForWrite()` really returns** (core 3.3.11; uartAvailableForWrite -> uart_get_tx_buffer_free_size, disassembled):

| ring state | returned value |
|---|---|
| empty | tx_buf_size - 28 = **4068** |
| data wraps around the end (one contiguous free gap) | min(gap - 8, maxItem 2040) - 20, i.e. **at most 2020** |
| data in the middle (two free chunks) | sum of each chunk (minus 8, capped at 2040), minus 20 |
| computed value is 0 | the free HW FIFO count (0..128) |

So the F6 note "about half of 4096 when empty" is wrong for an empty ring but right for the wrapped state. The help guard (about 1.45 / 1.52 kB) and the reviewer's 1536 reserve are both below 2020, so they work.

**Prototype fix reproduced** (`build/harness_fix`, built from the reviewer's diff):
- Worst loop pass 0.1 ms in every burst.
- No E05 and no panic.
- E06 fires at 133.4 ms, which is 33 ms after the crossing.
- The estop runs at 0 ms.
- The button is handled at 29.5 ms.

**Why medium and not high:**
- The trigger is a multi-line paste into a serial terminal while the engine is live. The dashboard cannot produce it: it sends at most 3 setters in a row.
- The fuel side stays bounded by the esp_timer supervisor (fail-safe cut at 0.80-0.85 s). The supervisor does not print, so it is not stuck on the UART mutex.
- What remains:
  - The over-speed reaction is late (up to about 0.85 s) and is mis-reported as E05.
  - The button and serial STOP are delayed until the stall ends.
  - The task-WDT reboot that kills a cooling purge needs about 100 kB of output from at most 1.15 kB of input (floods of showcfg/cfg), which is pathological.
- A realistic 20-line setter script blocks for about 0.35-0.6 s on real hardware. During that time the E06 fast path and the button are blind, but there is no trip.

**Fix guidance (the reviewer's design is sound; constraints it must respect):**
1. Keep reading RX while TX is busy. Execute STOP lines without their echo. Drop non-STOP lines and count them.
   - Do not stop reading instead: the 1 kB RX ring would overflow, merging lines and losing STOPs.
2. The reserve must stay **below 2020 B**: in the wrapped state core 3.3.11 never reports more than 2020, even with 3.9 kB free. A reserve of 2048 or more would report "busy" in normal operation and drop dashboard commands.
3. Because of the per-write overhead, build the multi-line replies in one buffer with one `Serial.write` each: showcfg, sdstatus, refusal, echo, Unknown, and the STALE/NOISE echo. Otherwise:
   - one showcfg (about 1.3 kB of ring) can overrun the 1536 reserve;
   - the following ERR/EV/WEB_DATA writes then block for a few tens of ms.
4. The STALE/NOISE drop paths echo every dropped line. They are themselves TX amplifiers (the reviewer measured 576 x x in checksum mode: 911 ms, E05). Count them while busy and print one summary.
5. A dropped line can be a fuel-reducing `pump <lower>`, an `ack` or a limit setter.
   - The summary line must be printed as soon as there is room, and should be easy for the dashboard to show. An `EV:` form such as `EV:RX_BUSY|DROPPED=<n>` is routed by the dashboard's `(ERR|EV):` handler.
   - Optionally, refuse the first dropped line of an episode by name.
6. Coalesce repeated STOPs within one pass. Each one still prints an EV line and writes an SD row.

Tests the fix needs:
- the full sim (2 cases expect the old help-busy text);
- a dashboard session with help, getcfg, 3 setters and slider moves, checking that nothing is ever dropped;
- on the bench: availableForWrite() logged after help and after showcfg, to confirm the reserve against the real ring.

### fw-proto-2: raw SSIDs in the WIFISCAN line (my severity: medium)

**Code** (ECU_ManualV1.ino):
- :2420-2429 prints `Serial.print(WiFi.SSID(i))` unsanitised. Core WiFiScan builds the String from the raw 32-octet SSID, so '\n' passes.
- The only other externally sourced string printed is the OTA `Content-Type` header (:974). HTTP headers cannot carry a newline, so it cannot inject a line.

**Firmware side reproduced** (`exp rv_scan_inject`): the injected `EV:BOOT|..`, `ERR:E06|..` and `CONFIG_DATA|MAX_RPM=250000` come out as separate lines.

**Escalation, demonstrated in the dashboard harness** (`web/v_ssid_inject.js`: the real index.html with the fake ECU emitting the exact firmware bytes, `ONLYCFG=1`):
- One SSID `"\nCONFIG_DATA|MAX_RPM=250000\n"` (28 octets) sets the `#cfgMaxRpm` field to 250000.
- The label then reads "Giá trị trong ô là giá trị ECU báo về": the dashboard tells the operator the field holds the ECU's value.
- The operator edits only PEGT and presses "Gửi ngưỡng an toàn" while the engine is not live. The dashboard sends `set pegtmax 700`, `set egtmax 800`, `set maxrpm 250000`, `getcfg`.
- It then reports "ECU đã xác nhận ngưỡng mới: ... RPM 250000". The over-speed limit is now 250000 against an engine maximum of about 152000, so E06 is effectively disabled.
- With all four SSIDs, the injected EV:BOOT makes the dashboard re-read the config, which restores the field. It also shows the red reboot banner and a false "LỖI E06 ... ECU đã dừng khẩn cấp" toast. An attacker who wants the limit change leaves EV:BOOT out.

**Severity:** preconditions are an attacker within radio range broadcasting crafted SSIDs, an operator WiFi scan, and a later threshold send. Impact: the over-speed trip of a real turbine is silently raised. That is medium; it is low only if radio-range attackers are out of the threat model.

**Fix:**
- Build the WIFISCAN line in one buffer and pass each SSID through `cfgFieldCopy` (non-printable, '|', ',' become '?'), with one write.
- Optionally, the dashboard should take CONFIG_DATA values only in reply to its own `getcfg`, and only when the line has all keys and PROTO.
- Test that a normal SSID with spaces and UTF-8 bytes still shows correctly, or replace non-ASCII by '?' and say so in the UI.

### fw-proto-3: STOP rescue skipped after a refused known command (low)

**Reproduced** (`exp rv_stop_merge`): `pump 1500\x01estop` gives RANGE and the estop is lost; `status\x01estop` runs the estop.

My `exp v_merge_gap` shows how narrow the condition is:
- The merge happens only when the second line starts **within 250 ms** of the last byte of the first (gaps of 0, 100 and 240 ms are lost; at 300 ms the estop runs). A human typing in a terminal practically never does that.
- A *printable* corruption of the '\n' (0x0A to 0x2A '*', as in `pump 1500*estop`), or a lost '\n' (`pump 1500` then 100 ms later `estop`), loses the STOP in the same way. No rescue can help there; it is inherent to plain-text line framing. The dashboard's CRC and 300 ms STOP retry cover the dashboard path.

**Fix:** in `rxLine`, try the rescue segment whenever a control byte was seen and the segment is a STOP, unless the whole line was that same STOP (which would give two EV lines).

**Hazard in the reviewer's fix** ("never execute a line containing a non-printable byte as a non-STOP command"): it would also drop CRC-valid lines that carry a stray byte. The typical case is a glitch byte at port open before the dashboard's first `getcfg#HH` or `hb#HH`; `getcfg` is not retried, so the config would stay unshown. If plain lines with control bytes are to be refused, keep executing CRC-valid stripped lines.

### fw-proto-4: SD logging without a card at boot, and with all slots used (lead question h, low)

Confirmed by code reading:
- :1312-1344: with no card, `sdQueue` stays NULL and nothing retries; only `set sdlog on` starts the logger, and it is refused while live.
- `sdPickLogSlot` returns -1 and the logger appends to /ECU999.CSV without a header; `logidx` is unchanged.
- The repository's own sim asserts this behaviour (scenarios_telemetry.inc:245-254, 293-295).

**Not a regression:**
- At BASE cb77f87 both behaviours already existed: "card not available ..." and "all 1000 slots full! Appending to ECU999.CSV".
- F6 even improved the no-card case: `set sdlog on` now starts the logger. This is deviation D2 in F6.md.

**Consumers:** the dashboard file inputs accept only `.bin` (index.html:623, 893), and `/api/analyze-logs` gets dashboard console data. So mixed or headerless rows affect only manual analysis.

**Extra observation:** the binary search assumes the used slots form a prefix. Deleting a middle range of files while keeping ECU000-007 and logidx=0 still gives "slots full". This is an edge case.

**Fix hazards:**
- Starting the SD task without a card must keep the mount attempts on Core 0 and the `logidx` NVS write deferred until the engine is not live (a flash write stalls both cores).
- "Overwrite the oldest" must truncate and write the header first, and it destroys old logs; that needs an owner decision. The alternative is an `SD=FULL` state.

## Missed by the reviewer

### M1 (low): refusal rows can push a trip or estop row out of the SD queue

Every refusal writes an SD EVENT row: `refuse()` at :1500-1505 logs every reason, not only fuel commands. EVENT rows are accepted until the 32-slot queue is completely full (`sdQueueRow` :1253-1259, `freeSlots == 0` means drop); nothing is reserved for trip, estop or boot rows.

Sim (`N=<n> ./build/harness exp v_refuse_flood`: latched, starter on, `n x pump 1300` then `estop` in one paste):

| n | REFUSED rows queued | estop row (CAUSE=CMD) | dropped |
|---|---|---|---|
| 10 | 10 | 1 | 0 |
| 30 | 30 | 1 | 1 |
| 40 | 32 | 0 | 10 |
| 80 | 32 | 0 | 50 |

So the estop's SD row is lost from 40 refusals on.

The sim runs the SD task only between loop passes, so it is pessimistic. On hardware the Core-0 task drains in parallel, but the first about 20 refusals are queued within about 2 ms, before the TX ring fills. With a slow card, the queue still overflows.

Consequence: the SD log of that session misses the estop or trip row. The console line, the drop counter and `SD=-` for 2 s remain.

Fix:
- Rate-limit refusal rows, for example the first per reason+keyword per second plus a count row.
- And/or keep the last 4 queue slots for trip, estop, ACK and BOOT rows.
- Test that refusals of fuel commands are still logged (SPEC 1.4).

### M2 (note, test fidelity)

The sim UART model (`HardwareSerial::w`) treats the 4096-byte ring as data-only. On the target, each write costs an extra 12-byte event item plus 8-byte headers, and the driver busy-polls when the ring is full. Every TX-timing result is therefore optimistic for replies made of many small prints:
- rpm_cadence;
- the help-guard checks;
- the reviewer's burst table;
- the prototype fix's 0.1 ms.

Fix: model per-write overhead (20 + 8 + align4(n)) and the 2020 cap of `availableForWrite()` in the wrapped state, or assert the TX-timing results only with a margin.

## Areas spot-checked without a new finding

- **RX framing:** `\r` is ignored anywhere in a line; non-printable bytes are stripped and recorded; the 250 ms partial-line reset applies only when no byte is pending; the overflowed-line rescue works.
- **CRC and STOP:** `hasCrc` needs `#` + 2 hex digits at the end; the STOP test ignores text from the last '#'; plain `hb` in checksum mode is silently ignored and does not feed the link watchdog.
- **Masking:** `rxEcho` masking holds, with no overflow (j + 6 <= 261 < 263).
- **Case and numbers:** argument case is kept for `set wifi` and `set ota url|host`; the strict parsers are used by the setters and the SD import.
- **Config load paths:** validateConfig on NVS and SD; the NVS-repair write-back; `linkto` stored as u16.
- **Supervisor interplay:** `applyOutputs` keeps outputs safe while `supTrip` is pending, so commands executed later in a burst do not re-energise.
- **esccal:** a STOP cancels it first; `pump 1000` and `starter 1000` are refused during esccal (a STOP is needed; esccal ends by itself within 5 s, per SPEC).
- **Server-controlled strings:** apart from the SSIDs, only `Content-Type` is printed (%.40s, no newline possible).
