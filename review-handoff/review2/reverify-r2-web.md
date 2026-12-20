# Independent verification - dashboard round 2 (r2-web, d44718f)

Scope: `git -C /home/user/Ardu_ECU diff a2e18de d44718f` = PROJECT_CURRENT/Tools/index.html + review-handoff/web/harness/**
(13 files). Work order fix/orders/order-r2-web.md (W2-1..W2-11, SPEC A19). Firmware facts from the committed sketch at
d44718f (ECU_ManualV1.ino = eab9704, RpmV2.h = a2e18de). Repository untouched: everything ran on an export
(`git archive d44718f` -> work/reverify-r2-web/repo, `git archive a2e18de` -> work/reverify-r2-web/old = the page before
this round). Work dir: fix/review2/work/reverify-r2-web/ (NOTES.md, probes/, node/, tools/vmut.py, mutout/, out/; mutant trees are rebuilt by vmut.py).

## Verdicts

| id | verdict | evidence |
|----|---------|----------|
| W2-1 | FIXED (AI payload) - but FIX_INTRODUCED_DEFECT in the console masking, see N1 | p1 new 4/0, old 3/1; node fuzz `node/redact_fuzz.js` over every firmware line format that carries the name (TX line, TX + `[LỖI GHI]`, `-> [RX OK]` / `-> [RX STALE DROPPED]` echo via the firmware's rxEcho, `WIFI: Connecting to '..'...`, showcfg `wifi ssid=.. \| ota url=`, CONFIG_DATA `WIFI_SSID=.. \| OTA_URL=`) x 14 adversarial names (`\|`, ` \| ota url=`, ` \| OTA_URL=`, `OTA_URL=`, `off`, `disconnect`, `'...`, `wifi X`, `set wifi X`, double spaces) x 9 passwords (63 chars, `\|`, `=`, `[..]`, quotes, `[LỖI GHI]`) x 3 spellings: 0 leaks in the AI payload (old page: 146). `set wifi off` / `DISCONNECT` / `ERR:REFUSED\|..\|set wifi` stay readable. The new `maskSecrets` (console) no longer masks `set wifi "<name>"<password>` (no blank after the quote), which the firmware accepts as name + password -> password on the console (probe q1). |
| W2-2 | FIXED | p3 new 2/0, old 1/1; s35 second-step block. Firmware parser (handleCommand: trim + toLowerCase, exact `==` on `ota confirm`, `set ota confirm`, `ota confirm force`, `set ota confirm force`, `loadcfg`; no blank collapsing): every line the firmware executes as one of these maps to the page's `lc` (normCmd collapses blanks, lower case), so no accepted spelling skips the step; tabs / non-ASCII are refused by the page before; extra blanks or trailing text get the step or are unknown to the firmware. Key `adv:`+lc: a changed line re-arms (s35 kills my V40). Stop words never reach the checks (three anchored regexes / `=== 'loadcfg'` before the STOP branch). Mutants V40, V41 killed. |
| W2-3 | FIXED | p4 new 3/0, old 1/2; firmware prints `WIFI: Disconnected & saved.` (set wifi off). My V63 (any `WIFI:` line except the time-out clears) survives - harmless test gap. |
| W2-4 | FIXED for the "Đã TĂNG/GIẢM" toast; residual N2 (starter-only branch) | xb new 3/0, old 2/1; s31 (1b) A/B/EV:BOOT parts. Firmware: `processSerialRx` prints `EV:RX_BUSY` whenever `rxBusyEpisode` and room >= 1536 (UART drains without a host), so an episode always closes unless the line is lost; a lost line only leaves `busyOpen` set -> later steps say "có thể CHƯA được thực hiện" (conservative, never a false success); cleared by EV:BOOT and connect. Mutants V21, V22 killed; V20 (busyOpen kept over a reconnect) survives - test gap, conservative effect. |
| W2-5 | FIXED (with test gaps, see T1) | s37 22/0 new; page a2e18de 15/7 (re-run). BOOT_LINE_RE checked against every print of the sketch: `ets ` / `rst:0x` only from the ROM; `NVS: No saved config` / `NVS: Config loaded` only in loadConfigFromNvs(), called only from setup() (line 2612); runtime `NVS: Saved ...` does not match; `ECU Manual V1 booted` / `Boot EGT=` only in setup() (2630/2631); every echo carries the `-> [RX ..]: ` prefix; help / showcfg / status have no such line; `SD:` / `SD LOG:` correctly left out (set sdlog on, savecfg, loadcfg print them at runtime). connectWifi() between `Boot EGT=` and EV:BOOT is non-blocking. Probe q2: E-STOP click during the starting banner writes `estop` after 0.3-0.5 ms (390x844 and 1366x768), header STOP buttons not covered; boot loop (ROM lines every 1.5 s) -> link-lost banner 7.4 s after the first line. Probe q3: reconnect to a RUNNING ECU with stale start-up lines delivered at the open: telemetry flowing -> the state never shows (ends at the first frame); telemetry stalled -> starting banner (orange, "Trạng thái cuối trước khi reset: ĐANG HOẠT ĐỘNG ... CÓ THỂ CÒN NÓNG") until 7.6 s instead of the link-lost banner at ~2.3 s (residual of the 7 s design; needs stale adapter data AND a running ECU that sends nothing; STOP unaffected). STOP / heartbeat / stop paths not edited (diff read). Mutants V1, V3, V7, V8, V10 killed; V2, V9 equivalent; V5, V6, V11 survive (T1). |
| W2-6 | FIXED | lib.js stopResponse / alloff / hb / LINK / CONFIG_DATA / VER compared with emergencyStop(), thermalReason()/thermalHistory(), allOffReport(), linkHeartbeat, sendWebConfig() of the sketch: same thermal rule (EGT valid ? > 80 : fuel/igniter since boot or valid EGT >= 80 seen; POWERON assumed), running starter kept and raised to 1300 only when thermal, PURGE only when thermal (cause CMD), A05 + WARNING line when thermal, CONFIG_DATA `\| ` separators / %.1f / %.0f / RPM_FILTER=40, VER 8.0; tripFuelOn() = fake's everOn rule. Changed assertions: s02/s08 `8.1`->`8.0` (same strength), s32 1b pins LINK=ARMED for the pre-import frame + one new LINK=OFF check (stronger), s34 AMBIG title regex -> exact text (stronger), s36 adds the height check (stronger), s33 time-out set-up now emits WIFI=OFF with the line as the firmware does (no CONNECTING frame after it; not weaker). Left differences: trip() without EV:A03/A04 (checks that use trip() are presence checks on banner / toast texts; an extra A03 toast would not flip them), PEGT=ERR vs the firmware's `PEGT=-` (page reads PEGT only when the EGT is valid: same result), OTA window never expires (all confirm steps happen within ~2 s). No scenario passes only because of them that I could find. 80-100 C band part in s31 (3) checks the firmware's thresholds. |
| W2-7 | FIXED | engineer's M10 / M16 / S36 runs (33/33) not repeated; read the three checks: s34 partial PROTO=2 CONFIG_DATA, s33 direct useThisServerOta() while LIVE=1, s36 height < 1.5 x one-line clone (in addition to the old rects check). |
| W2-8 | FIXED | s33 loopback table + box + toast; my V60 killed. URL still sent (no refused command). Nits: `localhost.` (trailing dot) and `0.0.0.0` not recognised. |
| W2-9 | FIXED (test gaps) | s31: A01 at 380 C starter off -> pointer to the cooling button, starter running -> short note. V61 (purge ignored) and V62 (A05 short hint) survive - nit-level test gaps. |
| W2-10 | FIXED (test gaps) | Firmware: `ESP.restart()` only after `HTTP OTA: SUCCESS` (line 1238) -> RST=SW is always an operator-confirmed OTA (or ArduinoOTA bench upload), so an OTA marker can never name a brown-out / panic / WDT / power reset; USB marker: consumed or dropped by the FIRST EV:BOOT (any RST), dropped by an operator connect; the page pulses EN after every touched flash, so the post-flash EV:BOOT consumes it. Residual: POWERON cannot be told apart from a supply drop during the post-flash boot (inherent; banner / beep / cooling button unchanged). Demo never consumes (sim guard). s33 / s19 checks pass; my V30-V35, V37 (expiry, drops on REFUSED / OTA_ERR / CANCELED / NO_NEW_VER, button marker, cause in the "EGT after boot" branch) survive - untested sub-rules (nit item, low). V36 killed. |
| W2-11 | FIXED | Text = order text verbatim (help + title + "Kiểm tra PPR, cảm biến và mạch RPM."). Against RpmV2.h a2e18de header and l.736-750: AMBIG / pair candidate never VALID ("số RPM không hợp lệ" true); ppr 2 pair value counts for E06 from the first occurrence (l.732 `if (ppr_ == 2u) pairV = ep.v`); ppr 1: first occurrence keeps the reference, E06 on the higher single train, the pair takes every role once established (second occurrence within 700 ms) = "khi xung đôi kéo dài". Without a VALID reference the pair counts at once at ppr 1 too - the text understates, never overstates, the protection. |

## New defects / residuals

N1 (low, introduced by this round) - console masking regression. `maskSecrets()` was changed to
`c.replace(/^(set wifi ("[^"]*"|\S+)) +\S.*$/i, '$1 ****')`; it needs a blank after the name. The firmware's parser
(handleCommand l.2333-2341) takes `set wifi "Net"pw9secretA` as name `Net`, password `pw9secretA`, and its own echo masks
it (`-> [RX OK]: set wifi "Net" ****`). The page's TX line now shows it in clear: probe q1 on d44718f
`TX -> set wifi "Net"pw9secretA` (console, console copy / download); page a2e18de: `TX -> set wifi "Net" ****`. Only the
advanced command line can produce this spelling (the Wi-Fi dialog always puts a blank). The AI payload stays masked
(aiRedact masks to the end of the line). Side effect: `set wifi "My Net"pw` shows as `TX -> set wifi "My ****`. Fix: mirror
rxEcho - name token = a closed quoted run, else a lone `"` (unterminated), else the first run without blanks; mask when
anything non-blank follows it (or the quote is unterminated). Sketch, checked in node (work/reverify-r2-web/node/
mask_fix_sketch.js): `const m = /^(set wifi +)("[^"]*"|"|[^\s"]\S*)([\s\S]*)$/i.exec(c); if (!m) return c; return
(/\S/.test(m[3]) || m[2] === '"') ? m[1] + m[2] + ' ****' : c;` -> `"Net"pw` -> `"Net" ****`, `"My Net"pw` -> `"My Net"
****`, `Plain pw` -> `Plain ****`, `Plain` / `"My Net"` / `off` unchanged, `off pw` -> `off ****`. Add the q1 case to
s35 / s33.

N2 (low, residual of W2-4, pre-existing) - adjustDual's starter-only branch (start sequence: IGN on, starter and pump at
1000) shows `⚡ ĐỒNG BỘ: chỉ tăng Đề (1010µs) ...` at once, also while a BUSY episode is open and the `starter 1010` line is
dropped by the ECU (probe q4: `st0.start = 1000, busyOpen = true` -> `st1.start = 1000`, toast "chỉ tăng Đề (1010µs)").
Not energising (a dropped starter raise), the operator sees START unchanged. Fix: in that branch, when `link.busyOpen`,
say "cổng serial ECU đang bận - lệnh Đề có thể CHƯA được thực hiện" instead.

T1 (low, test gaps for W2-5 - acceptance b "one mutant per changed condition"): my mutants survive s37:
- V5: `bootLineAt` set by every start-up line (not the first) -> a boot-looping ECU keeps the "ECU ĐANG KHỞI ĐỘNG" banner for
  ever, no link-lost banner. s37 22/0 with it; my probe q2 (ROM lines every 1.5 s, no EV:BOOT) kills it (`lostAt: null`).
- V6: no `hideLinkLost()` in the starting state (link-lost banner raised before the first start-up line stays next to it).
- V11: `NVS: ` matched broadly (includes the runtime `NVS: Saved ...` of savecfg / set) -> false start of the state.
Suggested: s37 part 4 also emits `NVS: Saved safety & setup config to ESP32 Flash NVS.`; a boot-loop part; a part where the
link-lost banner is shown (silence > 2 s) and start-up lines then arrive.
Also W2-4 V20 (busyOpen not reset by connect) survives (conservative effect).

R1 (info, accepted design) - q3: stale start-up lines + running ECU + no telemetry -> 7 s starting banner instead of the
link-lost banner at ~2 s, text says "trước khi reset". Requires adapter-buffered boot lines and a running ECU that sends no
telemetry; STOP keys / buttons unaffected.

R2 (doc) - the engineer's behaviour_changes list is inaccurate in places (corrected list below): W2-4 "before" was the
success toast "Đã TĂNG/GIẢM", not a "not confirmed" toast; the typed `ota confirm` (hot warning on) and `set ota confirm
force` also get the second step; the console now shows `TX -> set wifi off` and an open-network `set wifi <name>` unmasked;
the starting banner hides the reconnect button and turns orange with the kept state; the button is "Dùng máy chủ này".

## Mutation checks (mine, tools/vmut.py, outputs mutout/)

29 mutants on d44718f index.html, run against the scenario that owns the item: killed 13 (V1, V3, V7, V8, V10, V21, V22,
V36, V40, V41, V50, V51, V60), equivalent 2 (V2 disconnect-only reset: connect resets again; V9 sim flag: demo has no
port), survived 14: V5, V6, V11 (W2-5), V20 (W2-4), V30-V35, V37 (W2-10), V61, V62 (W2-9), V63 (W2-3).
V5 is killed by probe q2. The engineer's 33 mutants were not repeated.

## Behaviour changes an operator can see (for the docs / assistant prompt)

1. After connecting to an ECU that is starting (ROM `ets`/`rst:0x`, `NVS: No saved config`/`NVS: Config loaded`,
   `ECU Manual V1 booted`, `Boot EGT=` seen, no telemetry yet): banner "⏳ ECU ĐANG KHỞI ĐỘNG (khoảng 5 s) ... Nút DỪNG vẫn
   gửi lệnh." instead of the red link-lost banner, no "Kết nối lại" button; ends at the first telemetry, at EV:BOOT or 7 s
   after the first such line (then the link-lost rules as before).
2. Same state with a kept running / hot state: orange banner that adds "Trạng thái cuối trước khi reset: ... — động cơ CÓ
   THỂ CÒN NÓNG; cảnh báo và nút thổi làm mát hiện khi ECU khởi động xong."
3. Advanced command line: `ota confirm` / `set ota confirm` while the hot-engine warning is shown, and `ota confirm force` /
   `set ota confirm force` / `loadcfg` always: first Enter only warns (text stays), the same line within 5 s sends it.
4. Both-controls step (`]`/`[`): when the commands fell into an ECU serial-busy episode, "⚡🌊 ĐỒNG BỘ: cổng serial ECU đang
   bận - lệnh Đề / Bơm có thể CHƯA được thực hiện..." instead of "Đã TĂNG/GIẢM ...".
5. Wi-Fi chip: "KHÔNG KẾT NỐI ĐƯỢC" (time-out) returns to "TẮT" after `WIFI: Disconnected` (set wifi off) and after an ECU
   restart.
6. "Dùng máy chủ này" on a page opened from localhost / 127.x / ::1: red note in the no-URL box and a warning toast that
   the ECU cannot reach that address (the URL is still sent).
7. EV:A01 / EV:A02 toasts: the pointer to the cooling button only when the hot warning will be shown (starter off, no
   igniter, no purge); otherwise "Máy còn nóng (EGT ..)." only.
8. Red restart banner after a USB flash / erase from this page or a confirmed OTA update (within 3 min, matching reset
   reason POWERON/EXT resp. SW): cause "Nguyên nhân: khởi động lại theo yêu cầu (<what> lúc <time>)." and no "Kiểm tra
   nguồn / nhiễu" sentence; banner, beep and cooling button unchanged.
9. RNOISE=AMBIG help entry and chip tooltip: new text (E06 on the pair value: ppr 2 from the first occurrence, ppr 1 when
   the doubled pulses persist).
10. AI request: `set wifi` lines masked to the end of the line, `wifi ssid=` / `WIFI_SSID=` masked up to the next field
    (names with `|`, `=`, blanks); `set wifi off|disconnect` readable.
11. Console: `TX -> set wifi off` and `TX -> set wifi <open network>` no longer end in `****` (and, defect N1,
    `set wifi "<name>"<password>` is shown in clear).

## Acceptance a (old page fails, new passes) - re-run by me

Harness of d44718f, page of a2e18de (`ECU_REPO=work/reverify-r2-web/old`) vs d44718f: p1 3/1 -> 4/0 (W2-1), p3 1/1 -> 2/0
(W2-2), p4 1/2 -> 3/0 (W2-3), xb 2/1 -> 3/0 (W2-4), s37 15/7 -> 22/0 (W2-5). Outputs out/*.old.txt / *.new.txt.

## Safety summary

No STOP path, heartbeat or energising path is edited (diff read hunk by hunk: issueStop / stopEmergencyPurge / Space
handlers / hb / sendCmd lanes untouched; connectSerial / disconnectSerial only reset the new link fields and drop a USB
marker; handleLine gets one regex test; adjustDual only picks its toast; submitAdvCmd adds a return BEFORE the field is
cleared, only for the three update/config spellings, after the block list and never for a stop word). Measured during
the starting banner: Space -> estop 0 ms (s37), E-STOP click -> write 0.3-0.5 ms (q2), header STOP buttons not covered
(q2, 390x844 / 1366x768); the unanswered estop still raises the stop alarm (s37 part 3). Nothing shows a hot or running
engine as safe: the starting text has no safe / cold wording (s37 check) and names the kept running / hot state.

## Suites

- Dashboard harness, complete run, alone (`pgrep` empty before), on the export of d44718f:
  `ECU_BOOT_APP0=<core 3.3.11 boot_app0.bin> nice -n -5 node run_all.js`, 01:12:31-01:24:50 UTC, 1-min load 0.40-2.09:
  **TOTAL 985 pass, 0 fail in 37 scenarios, ALL PASS, exit 0** (work/reverify-r2-web/full.txt, full.load). Matches the
  lead's 985 / 37.
- Single runs: s37 22/0 (d44718f), 15/7 (page a2e18de); probes p1 4/0, p3 2/0, p4 3/0, xb 3/0; q1 4/1 (N1), q2 5/0,
  q3 observation, q4 0/1 (N2).
- Mutants: 29 of mine (13 killed, 2 equivalent, 14 survived - see above).
- Host tests (`tests/host/run.sh` on the export): 3 suites passed (egt, rpm, sim; sim 118/118 scenarios), 71 s.
- Server check (`review-handoff/server/check.sh`, localhost, CHECK_WORK in my dir, npm cache copied): 445 passed, 0 failed.
- Firmware compile: not run - this round changes no firmware (`git diff a2e18de d44718f -- PROJECT_CURRENT/Firmware`
  empty); the sketch / RpmV2.h at d44718f are those of a2e18de that the RPM verifier compiles.
