# WORK ORDER web-a  (dashboard, part 1 of 2: connection, stop paths, operator warnings)

YOU OWN (may edit): `PROJECT_CURRENT/Tools/index.html` (+ `PROJECT_CURRENT/Tools/vendor/` only if unavoidable) and the
dashboard harness `review-handoff/web/harness/**` in the repository (scenarios, fake port, fake ECU;
`SCR/fix/web/harness` is a link to that folder).
YOU MUST NOT EDIT: firmware, server, docs. A second engineer (part 2: OTA / WiFi texts, AI payload, CSV export,
command line, layout) works on the same file AFTER you - leave those areas alone.
The firmware is being changed in parallel; the contract is fixed: SPEC addendum A14 (`fix/SPEC.md` section 8) and the
exact strings named in the binding text. Do not wait for firmware notes. The fake ECU of the harness must be
extended to behave as A14 says wherever one of your items needs it.

BINDING TEXT: `SCR/fix/review2/curated-final-web.md` - handle, in this order:
  1. section C regression-1 + section E web-sec-1 (items 1-4) + section H contract-1 / contract-2
     (signal order on all platforms, 200 ms settle, kept state, 2-click reconnect, abnormal-boot rule) - TOP PRIORITY;
  2. section D: the hot-engine warning (fw-boot-safety-2 / -3), the `OTA_BUSY` text, `ERR:REFUSED|BUSY` and
     `EV:RX_BUSY|DROPPED=<n>` handling + the proof that the page's own queue never triggers it;
  3. section F completely (web-control-1, -2, -3, MISSED-1, MISSED-2, MISSED-3);
  4. section H: contract-3 (2-click flash / OTA / config import while hot), contract-6 (dual-sync key, NO_ROTATION
     text, assistant rule), contract-8 (ACK tooltip / toast);
  5. section C: regression-4 (W07 rate limit + chip), regression MISSED-1 (E06 banner hint from RNOISE / SIG).
NOT yours (part 2): sections A, B, G; section E items web-sec-2, -3, -4, -5; section H items contract-5, contract-9
and the MISSED notes; section C items regression MISSED-2 and regression-6.
Reports to read for your items: `fix/review2/web-sec.md` / `.verify.md`, `web-control.md` / `.verify.md`,
`regression.md` / `.verify.md` (items 1, 4, missed 1), `contract.md` / `.verify.md` (items 1, 2, 3, 6, 8),
`fw-boot-safety.verify.md` (items 2, 3); the reviewers' scenarios under `fix/review2/work/web-*/`,
`work/contract*/web/` (copy what you reuse into the harness).

RULES: E-STOP stays one key / one click and is never delayed or blocked by anything you add; no blocking dialogs
(alert / confirm / prompt) anywhere; the page never sends a command by itself that energises anything; every new
text is Vietnamese; no host names or personal data in the file.
SUITES: every harness scenario (`node run_all.js` in the harness directory) - all green, plus your new scenarios;
screenshots at 1366x768 and at a phone-size viewport for every new banner / button (the sticky stop bar must stay
visible and clickable).
Notes file: `fix/notes/X-web-a.md`.
