# WORK ORDER server2-lead  (text-only follow-up for the server: assistant prompt + check script; carried out by the lead)

Files: `server.js` (ONLY the text of `AI_SYSTEM_PROMPT`) and `review-handoff/server/check.sh`.
Commit before = `1c7f753`, commit of this work = `0776669` (`git -C <repo> diff 1c7f753 0776669` = the whole work:
2 files, 30 insertions, 14 deletions).
Source: the six low findings of the independent verification of the server at 71bb7e6, report
`fix/review2/reverify-server.md` (section "New defects"), structured result `fix/notes/reverify-server.result.json`.
Source of truth for every firmware fact: the committed sketch at a6bb8ea
(`git show a6bb8ea:PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino`); for dashboard facts
`PROJECT_CURRENT/Tools/index.html` at 8f08115 (unchanged since).

Items (each: the prompt must say what the firmware / dashboard does, in the operator's language, and a check must
fail when the statement is removed or reverted):
- SV-1  stop button held LOW: an input LOW from power-on is not a press and has no effect until released once; an input
        that sticks LOW after having been HIGH keeps cutting and reports per energise attempt; a press without a
        `-> [BUTTON]` line -> check button and wiring before running again.
- SV-2  no advice to add fuel while the RPM value is invalid OR not trusted (SIG other than OK, or SIG=OK with
        RNOISE=UNTRUSTED).
- SV-3  after an operator stop on a cool engine the starter keeps running (PURGE=0, LIVE=1) and the ECU does not stop
        it: say how the operator stops it; the ACK button needs LIVE=0 (not PURGE=0).
- SV-4  precise wording: the stop commands by name (the firmware's STOP_CMDS); what the advanced command line blocks
        and that `esccal start` passes it (maintenance action, not to be suggested during diagnosis); E05 only with
        fuel or igniter on; empty default update URL -> `EV:OTA_ERR|NO_URL` from `ota check` / `ota confirm` and a plain
        line from the automatic check; tokens `HTTP_<code>` and the literal `HTTP_CODE`.
- SV-5  check script: the "no chunked transfer" assertion could not fail over HTTP/1.0 -> the firmware download is
        also requested over HTTP/1.1 and Content-Length / Transfer-Encoding are asserted there.
- SV-6  check script: the memory-growth assertion was sensitive to parallel load -> second measurement over three
        more floods before failing; the 40 MB bound is kept.

Not in scope: any change of server behaviour (no code outside the prompt text changed), firmware, dashboard.
