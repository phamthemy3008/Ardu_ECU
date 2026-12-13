# WORK ORDER r2-web  (round 2, dashboard: page + harness)

YOU OWN (may edit): `PROJECT_CURRENT/Tools/index.html` and `review-handoff/web/harness/**`. Nothing else
(no firmware, no server, no docs). State to start from: 8f08115 for both paths (unchanged since).
Source: the two independent verifications of the dashboard work: `fix/review2/reverify-web-a.md`,
`fix/review2/reverify-web-b.md`, structured results `fix/notes/reverify-web-a.result.json`,
`fix/notes/reverify-web-b.result.json`; their experiments: `fix/review2/work/reverify-web-a/`
(`exp/xb_dual_busy.js`, `integ/` = runs of the real page against the whole-firmware host simulation: i04, i_hot,
i_busy, i_link, i_bootsilence2; `mut/`), `fix/review2/work/reverify-web-b/` (`probes/p1_ai_pipe.js`,
`p2_real_lines.js`, `p3_adv_hot.js`, `p4_wifi_flag.js`, `mutate.py` with M10 / M16). Result of those verifications:
every item of the earlier orders holds, no high or medium defect, nothing that delays or loses a STOP, sends an
energising command the operator did not ask for, or shows a hot or running engine as safe. This round closes the low
points. SPEC addendum A19 = the decisions below. Firmware facts: ONLY from the committed sketch
(`git show a6bb8ea:PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino`).

## Items (LEAD DECISIONS; order = priority)

W2-1 (low; web-sec-2 was only partly fixed) - text sent to the assistant: a `set wifi` line is masked to the END of
  the line (`set wifi <ssid> ****`), for the page's own TX line and for the firmware's echo, whatever the network name
  contains (`|`, quotes, spaces). `set wifi off` / `set wifi disconnect` stay readable. Test: s34 with a network name
  containing `|` picked from the scan list (probe p1).

W2-2 (low) - the advanced command line asks for the same second step as the buttons:
  a. `ota confirm`: when the hot-engine warning is on -> second submit of the same text within 5 s (same rule and
     warning text as the update button).
  b. `ota confirm force`: ALWAYS a second submit, with a warning that `force` makes the ECU skip its temperature check
     (the buttons offer `force` only when the EGT is invalid).
  c. `loadcfg`: ALWAYS a second submit with the overwrite warning of the SD-import button.
  Nothing else changes on that line (block list, STOP words, history). Test: s35 (probe p3).

W2-3 (low) - Wi-Fi chip: the "could not connect" state is cleared by `WIFI: Disconnected` (after `set wifi off`) and by
  EV:BOOT. Test in the scenario that covers the time-out text (probe p4).

W2-4 (low) - both-controls step (`adjustDual`): no success toast for a step whose commands fell into an open BUSY
  episode. Keep a flag "BUSY episode open" (set by `ERR:REFUSED|BUSY`, cleared by `EV:RX_BUSY`); if it was set at any
  time between sending the step and the toast, show the busy text instead of "done". Test: new part in the scenario
  that covers the serial gate (experiment `xb_dual_busy.js`), with the fake's gate behaving like the firmware's (only
  the first dropped line of an episode is answered).

W2-5 (low) - ECU boot after connect: the firmware is silent for about 4.4 s after a reset (two start-up delays) before
  EV:BOOT and the first telemetry; the page raises the "no telemetry - ECU may still be RUNNING" banner with its
  reconnect button about 2.3 s after connect, and that button can reset the board again.
  DECISION: when lines that only a starting ECU prints have arrived since this connect (ROM / reset-reason line,
  `NVS:`, `SD:`, `ECU Manual V1 booted`, `Boot EGT=` - take the exact strings from the sketch at a6bb8ea) and no
  telemetry yet, the page shows a neutral "ECU is starting (about 5 s)" state instead of the link-lost banner and
  does not offer the reconnect button; this grace ends at the first telemetry / EV:BOOT or 7 s after the first such
  line, whichever comes first - then the normal rules apply unchanged (link-lost banner if still nothing).
  CONSTRAINTS: the grace never shows anything as safe or cold; the abnormal-boot rule (kept state active or hot,
  abnormal reset reason, first EGT above 100) is untouched and, if the kept state was active or hot, the starting
  text says so at once (the engine may be hot; the red banner with the cooling button follows at EV:BOOT);
  STOP keys, the heartbeat and the stop paths behave exactly as before during the grace; without such lines nothing
  changes (silence stays "ECU may still be running"). Tests: fake option `bootMs` (realistic 4400 ms incl. the boot
  lines) + one scenario: connect with a board that resets on open -> no link-lost banner and no reconnect button
  during the boot, EV:BOOT handling as today; same with a kept hot state -> starting text names it, red banner at
  EV:BOOT; boot lines but no telemetry for 7 s -> link-lost banner; silence without boot lines -> banner at the usual
  time (unchanged).

W2-6 (low, test fidelity) - the fake ECU follows the firmware where it differs today (report web-a, "fake-ECU
  fidelity"): purge when EGT > 80 or when the EGT is invalid after fuel or igniter was on; operator stop while the
  starter cranks a cold engine keeps PURGE=0 and the starter running; `hb` with link time-out 0 does not arm
  (LINK=OFF, no EV:LINK|ARMED); CONFIG_DATA with the firmware's separators and values; EV:BOOT VER as the firmware.
  Add one scenario part for the 80-100 C band (hot warning / cooling button / purge shown as the firmware behaves).
  Every existing assertion that changes because the fake was wrong is listed with old and new value.

W2-7 (low, test gaps of web-b) - s34: a CONFIG_DATA line with PROTO=2 that lacks keys is rejected (mutant M10);
  s33: `useThisServerOta()` called directly while LIVE=1 sends nothing (M16); s36: the one-line check compares each
  chip's height with one line height (it cannot fail today).

W2-8 (nit) - `Dùng máy chủ này`: not offered (or offered with a clear warning - choose what the scenarios can cover
  with less change) when the page is served from a loopback host (localhost, 127.0.0.0/8, ::1): the ECU cannot reach
  such a URL.

W2-9 (nit) - hot hint in the EV:A01 / A02 toasts: the part that points to the cooling button of the warning is added
  only when that warning will be shown (starter off, no purge); otherwise the short "engine still hot" note.

W2-10 (nit) - abnormal-boot banner after a reboot the operator asked for (USB flash, `ota confirm`): the cause text
  names that reboot instead of signal lines / supply / reset button. Banner and cooling button unchanged.

W2-11 (nit) - RNOISE help and chip title for AMBIG: "AMBIG: tín hiệu RPM mập mờ (xung đôi hoặc nhiễu ngắn) - số RPM
  không hợp lệ; bảo vệ quá tốc E06 vẫn tính theo giá trị cặp xung (cài đặt 2 xung/vòng: ngay từ lần xuất hiện đầu;
  1 xung/vòng: khi xung đôi kéo dài)." (SPEC A15 a, A17). Keep it within the layout (s36).

## Acceptance

 a. Every item has a harness check that FAILS on the page / harness of 8f08115 (show it for W2-1..W2-5 by running the
    new scenario parts against the old page) and passes now; the verifiers' probes p1, p3, p4 and xb_dual_busy give
    the corrected result.
 b. Mutation checks of your own for W2-1..W2-5 (one mutant per changed condition): all killed; M10 and M16 killed.
 c. Complete harness run `nice -n -5 node run_all.js` (alone; about 11 minutes): 0 fail; report pass count and the
    number of scenarios (899 / 36 before). No existing assertion weakened; changed assertions listed (W2-6).
 d. STOP paths: s-scenarios for Space / Shift+Space / stop buttons / link loss unchanged and green; say explicitly that
    no STOP path, heartbeat or energising path was edited (or list the exact lines if one had to be touched).
 e. Texts are Vietnamese like the rest of the page; no new dependency; page still works from file:// and from the
    server; harness README updated for the new fake options.
 f. List under behaviour_changes every operator-visible change (texts, second submit on the command line, starting
    state) - the assistant prompt of the server and the docs are updated from that list by the lead.

SHARED MACHINE (4 CPUs): the complete harness run at `nice -n -5`, never two at once (`pgrep -f run_all.js` first);
everything else at normal priority, at most 2 jobs. No git write commands, no version bump.
Notes file: `fix/notes/X-r2-web.md` (status log first, keep it current).
