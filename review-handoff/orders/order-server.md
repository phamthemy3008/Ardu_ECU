# WORK ORDER server  (server: assistant prompt, firmware download route check)

YOU OWN (may edit): `server.js` - ONLY the assistant's system prompt (`AI_SYSTEM_PROMPT`) and, if item 2 shows a
defect, the firmware download route; `.env.example` (a comment naming the OTA URL path, if missing); the server check
`review-handoff/server/check.sh` (+ `mock_gemini.mjs`) in the repository (`fix/server` is a link to that folder).
YOU MUST NOT EDIT: firmware, dashboard, CI workflows, docs, and everything else in `server.js` (authentication, rate
limits, file serving, upload handling stay exactly as they are).
START ONLY AFTER the firmware and dashboard work orders are finished: the source of truth for every statement is the
firmware code AFTER its fix-up.

BINDING TEXT: `SCR/fix/review2/curated-final-server.md` - handle every item:
  1. S-A1 + contract-4: one text-only update of the prompt, following the rules of the LEAD DECISION in section B
     (the 10 statements of the reports, the additional facts listed there, every safety rule of the prompt kept,
     only actions the operator can really perform);
  2. S-A2: confirm with assertions in the check script that the firmware download route answers the ECU's update
     check the way the firmware expects (`x-MD5` on 200, `304` when the request header `x-ESP32-sketch-md5` equals
     the file's MD5, no redirect, content type and length). Change the route only if an assertion fails, minimally;
  3. S-A3: nothing to change - confirm the CI job time-out against the measured run time of `tests/host/run.sh`.
Reports to read: `fix/review2/contract.md` / `.verify.md` (item 4: the statements with line numbers). Firmware facts:
`fix/notes/F6-protocol-table.md`, `fix/notes/X-fw-rpm.md`, `X-fw-egt.md`, `X-fw-main-a.md`, `X-fw-main-b.md`
(behaviour_changes), SPEC addendum A14, and the code itself. Dashboard facts: `fix/notes/X-web-a.md`, `X-web-b.md`
(whether the "Lệnh nâng cao" command line exists).

RULES: the prompt stays Vietnamese with English technical terms; it must still parse as a template literal; no host
names or personal data; never call the real AI service or the deployed server - the check script uses the local mock.
SUITES: the complete server check (`review-handoff/server/check.sh --slow`): every existing assertion must still pass
unchanged (if one has to change because a prompt statement was corrected, list it with the reason); add assertions for
the corrected statements and that none of the old ones is left; `node --check server.js`.
Notes file: `fix/notes/X-server.md`. List every corrected statement (old -> new) under behaviour_changes.
