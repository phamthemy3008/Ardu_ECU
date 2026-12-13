# WORK ORDER r3-web  (round 3, dashboard: page + harness)

YOU OWN (may edit): `PROJECT_CURRENT/Tools/index.html` and `review-handoff/web/harness/**`. Nothing else
(no firmware, no server, no docs). State to start from: `d44718f` for both paths (the branch tip `1bcac04` equals it
for your files).
Source: the independent verification of the round-2 work: `fix/review2/reverify-r2-web.md`, structured result
`fix/notes/reverify-r2-web.result.json`, its work directory `fix/review2/work/reverify-r2-web/`
(`probes/q1_mask_quote.js`, `q2_boot_stop.js`, `q3_stale_boot_lines.js`, `q4_dual_starter_only_busy.js`,
`tools/vmut.py` = the verifier's mutants V5..V63 with outputs in `mutout/`, `node/mask_fix_sketch.js`,
`node/redact_fuzz.js`). Result of that verification: 10 of 11 items hold; nothing delays or loses a STOP, sends an
energising command the operator did not ask for, or shows a hot or running engine as safe. This round is small: one
regression of round 2, one left-over toast, and test pins. SPEC addendum A21 = the decisions below. Firmware facts:
ONLY from the committed sketch (`git show 1bcac04:PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino`).

## Items (LEAD DECISIONS; order = priority)

W3-1 (low, REGRESSION of round 2; report "N1") - console masking of `set wifi` (`maskSecrets`, about l.1353): for
  every line that the firmware takes as `set wifi <name> <password>` the console, the console copy and the console
  download show no character of the password. Follow the firmware's own parse and echo (`handleCommand`, the
  `set wifi` branch, and its `[RX OK]` echo): the name is a closed quoted run, else a lone quote (unterminated), else
  the first run without blanks; whatever follows the name is the password, WITH OR WITHOUT a blank after a closing
  quote. `set wifi "Net"pw9secretA` must show as `set wifi "Net" ****` (round 2 shows the password; before round 2
  it was masked). `set wifi off`, `set wifi disconnect` and a name without password stay readable. The verifier's
  sketch (`node/mask_fix_sketch.js`) is a starting point - check it against the sketch's parse, do not copy blindly
  (upper case, several blanks, a quote inside an unquoted name, an unterminated quote, an empty name `""`).
  Check and report (change only if wrong): the same password is not kept anywhere else in readable form - command
  history of the advanced line, toasts, localStorage, the text for the assistant (`aiRedact`, already masked to the
  end of the line - keep that).
  Tests: s35 (or s33) table with at least the cases of `mask_fix_sketch.js` plus `q1`; a node fuzz that compares
  `maskSecrets` with a JS port of the firmware's parse (as `redact_fuzz.js` does for `aiRedact`): 0 lines with a
  password character left; keep the fuzz script in the harness directory and say how to run it.

W3-2 (low, existed before; report "N2") - both-controls step, the branch that raises only the starter
  (`adjustDual`, `starterOnly`, about l.3150): while a BUSY episode is open (or opens within the confirm window) the
  toast must not say "chỉ tăng Đề (N µs)". Use the same delayed check as the both-controls branch of round 2
  (`DUAL_CONFIRM_MS`, `refusedSince` / `busyOpenedAt`) or show the busy text at once - choose what the scenarios can
  cover; the text follows the round-2 wording ("ĐỒNG BỘ: cổng serial ECU đang bận - lệnh Đề có thể CHƯA được thực
  hiện ..."). No command is added, removed or repeated by this change. Test: a part in s31 from probe q4 (fails on
  d44718f).

W3-3 (low, test gaps; report "s37" and "V20") - pins, no page change expected:
  - s37: an ECU that keeps restarting (ROM lines about every 1.5 s, never EV:BOOT, never telemetry): the link-lost
    banner is up about 7 s after the FIRST start-up line (kills V5: grace counted from the last line);
  - s37: the link-lost banner is already up (silence longer than the link time-out) when start-up lines arrive: the
    link-lost banner is hidden and the start-up banner shown (kills V6);
  - s37 part 4: a runtime line `NVS: Saved safety & setup config to ESP32 Flash NVS.` during silence does NOT start
    the start-up state (kills V11);
  - s31: an open BUSY episode does not survive disconnect + connect (kills V20).
  If one of these pins shows that the page is wrong, fix the page and say so.

W3-4 (nit, test gaps of the round-2 nits; report "Untested sub-rules") - short checks in s33 / s31 / s19:
  - the "xác nhận cập nhật OTA" button, then `HTTP OTA: SUCCESS` and `EV:BOOT ... RST=SW`: the banner names the
    requested update as the cause (V34);
  - a refusal (`ERR:REFUSED`), `EV:OTA_ERR`, `EV:OTA_CANCELED` or `EV:OTA_NO_NEW_VER` after the request, then
    `RST=SW`: the general cause list (V31, V32, V33, V37);
  - a request older than 3 minutes: the general cause list (V30; shift the page clock, do not wait);
  - the cause text is also present in the "EGT after boot above 100" branch (V35);
  - hot hint: with a purge running the pointer to the cooling button is not shown (V61); the EV:A05 toast at 380 C
    points to the cooling button like A01 / A02 if the page intends that - read the code, pin what it does, and
    report if A05 was left out by mistake (V62);
  - the Wi-Fi chip sub-rule of V63.

W3-5 (nit) - loopback check of "Dùng máy chủ này": also `localhost.` (trailing dot) and `0.0.0.0`.

NOT TO CHANGE (accepted, report q3): the start-up state can delay the link-lost banner up to 7 s when start-up lines
were seen and telemetry never comes (design of round 2, SPEC A19 e). The banner never says safe or cold; STOP paths,
heartbeat and the abnormal-boot rule are untouched.

## Acceptance

 a. W3-1 and W3-2 each have a harness check that FAILS on the page of d44718f and passes now; probes q1 and q4 give
    the corrected result.
 b. The verifier's mutants V5, V6, V11, V20 and the W3-4 ones (V30..V35, V37, V61..V63) are killed by the new checks
    (`tools/vmut.py` shows how each is made; run them against your scenarios and list killed / not killed). One mutant
    of your own per changed condition of W3-1 and W3-2: all killed.
 c. Complete harness run `nice -n -5 node run_all.js` (alone; about 12 minutes): 0 fail; report pass count and the
    number of scenarios (985 / 37 before). No existing assertion weakened; list every changed assertion.
 d. STOP paths: say explicitly that no STOP path, heartbeat or energising path was edited (or list the exact lines if
    one had to be touched).
 e. Texts are Vietnamese like the rest of the page; no new dependency; page still works from file:// and from the
    server; harness README updated when a fake-ECU option or a script is added.
 f. List under behaviour_changes every operator-visible change - the assistant prompt of the server and the docs are
    updated from that list by the lead.

SHARED MACHINE (4 CPUs; an RPM engineer runs host tests and mutation runs at low priority at the same time): the
complete harness run at `nice -n -5`, never two at once (`pgrep -f run_all.js` first); single scenarios at normal
priority, at most 2 jobs. Harness environment as in the README (`ECU_BOOT_APP0` = boot_app0.bin of core 3.3.11 under
`toolchain/`). Do not put raw run logs into `fix/notes/` (they contain the harness's dummy token) - keep them under
`fix/work-r3-web/`. No git write commands, no version bump.
Notes file: `fix/notes/X-r3-web.md` (status log first, keep it current).
