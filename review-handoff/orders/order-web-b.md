# WORK ORDER web-b  (dashboard, part 2 of 2: OTA / WiFi, assistant payload, export, command line, layout)

YOU OWN (may edit): `PROJECT_CURRENT/Tools/index.html` (+ `PROJECT_CURRENT/Tools/vendor/` only if unavoidable) and the
dashboard harness `review-handoff/web/harness/**` in the repository (`SCR/fix/web/harness` is a link to it).
YOU MUST NOT EDIT: firmware, server, docs.
Part 1 (connection, stop paths, operator warnings) was finished just before you: read `fix/notes/X-web-a.md` first
and do not change its code paths except where one of your items requires it (say so in your notes).
The firmware side of the contract: SPEC addendum A14 and the firmware engineers' notes
`fix/notes/X-fw-main-a.md`, `fix/notes/X-fw-main-b.md`, `X-fw-rpm.md`, `X-fw-egt.md` (their behaviour_changes lists
are the source of truth for exact strings; where a note is missing, A14 and the binding text apply).

BINDING TEXT: `SCR/fix/review2/curated-final-web.md` - handle:
  1. section A (W-A1, W-A2, W-A3) and section B (W-B1 .. W-B4: OTA flow and texts, the fixed OTA token set with the
     generic fallback, percent-decoded scan results);
  2. section E: web-sec-2 (AI payload masking with the firmware's REAL lines), web-sec-3 (storage access),
     web-sec-4 (CSV events), web-sec-5 / web-control-4 (drop handler);
  3. section G (CONFIG_DATA accepted into the editable fields only when complete);
  4. section H: contract-9 (WiFi arguments not normalised), the MISSED notes (A03 texts), contract-5 (the
     "Lệnh nâng cao" command line - LOW priority, complete and tested or left out entirely);
  5. section C: regression MISSED-2 (header chips at 1366x768), regression-6 (cheap harness robustness only);
  6. every behaviour change in the firmware notes that has no dashboard counterpart yet (texts for new lines, the
     `status` additions, the E-STOP table wording in help / assistant texts) - list what you added.
Reports to read: `fix/review2/web-sec.md` / `.verify.md`, `fw-ota-wifi.verify.md`, `fw-proto.verify.md` (item 2 +
the dashboard scenario under `work/fw-proto-verify/web/`), `contract.md` / `.verify.md` (items 5, 9, missed 1, 4),
`regression.verify.md` (item 6, missed 2).

RULES and SUITES: as for part 1 (E-STOP never delayed, no blocking dialogs, nothing energised by the page itself,
Vietnamese texts, no host names / personal data; every harness scenario green; screenshots for new UI).
Notes file: `fix/notes/X-web-b.md`.
