export const meta = {
  name: 'ecu-fix-docs-final',
  description: 'Final documentation pass (README command/code tables, CHANGELOG Unreleased, bench dry-run checklist) and an independent docs-vs-code check',
  phases: [
    { title: 'Write', detail: 'update README / CHANGELOG / bench checklist from the final code' },
    { title: 'Check', detail: 'independent verification of every documented command, code and number against the code' },
  ],
}

// args: { scr, repo, note?, check?: false, base?, harness?, model? }
const A = args || {}
const SCR = A.scr            // absolute path of the working directory that holds fix/ (created by tools/restore_workdir.sh)
const REPO = A.repo          // absolute path of the repository checkout
const BASE = A.base || 'cb77f87b8af6dd12a95f16a22b8f55aa125a55d7'   // commit before the change-set
const COMPILE = A.compile || (SCR + '/toolchain/compile.sh')       // <sketch_dir> <build_dir>
const HARNESS = A.harness || (REPO + '/review-handoff/web/harness')
const SERVER_CHECK = A.serverCheck || (REPO + '/review-handoff/server/check.sh')
const AGENT_OPTS = A.model ? { model: A.model } : {}                // optional model override chosen by the lead at launch
if (!SCR || !REPO) { log('args.scr and args.repo are required (see review-handoff/RESUME.md)'); return { results: [] } }
const PATHS = 'Path notation in the hand-off documents: a path written as SCR/... means ' + SCR + '/... and a path that starts with fix/... means ' + SCR + '/fix/... ; that directory is a working copy of ' + REPO + '/review-handoff (plus the reviewers\' experiments under fix/review2/work/). The dashboard harness is tracked in the repository: ' + HARNESS + ' (' + SCR + '/fix/web/harness is a link to it).'
const NOTE = '\n\n' + PATHS + '\n\nBinding lists of documentation items from the reviews: ' + SCR + '/fix/review2/curated-final-docs.md (new items: bench checklist, known limitations, protocol tables, hardware notes - every item must be handled, or rejected with a reason in your result) and ' + SCR + '/fix/review2/curated-docs.md (earlier review; ' + SCR + '/fix/notes/X-docs.md says what was already done - check that each item is still true for the final code).' + (A.note ? ('\n\nNOTE FROM THE LEAD (binding): ' + A.note) : '')

const RESULT = { type: 'object', properties: {
  status: { type: 'string', enum: ['done', 'partial', 'blocked'] },
  summary: { type: 'string' },
  files_changed: { type: 'array', items: { type: 'string' } },
  open_issues: { type: 'array', items: { type: 'string' } },
}, required: ['status', 'summary', 'files_changed', 'open_issues'] }

const CHECK = { type: 'object', properties: {
  summary: { type: 'string' },
  mismatches: { type: 'array', items: { type: 'object', properties: {
    severity: { type: 'string', enum: ['high', 'medium', 'low'] },
    doc: { type: 'string' },
    where: { type: 'string' },
    doc_says: { type: 'string' },
    code_says: { type: 'string' },
    fix: { type: 'string' },
  }, required: ['severity', 'doc', 'where', 'doc_says', 'code_says', 'fix'] } },
  fixed_by_checker: { type: 'array', items: { type: 'string' } },
}, required: ['summary', 'mismatches', 'fixed_by_checker'] }

const CONTEXT = [
  'Repository ' + REPO + ' : ESP32 ECU for a REAL model jet turbine (firmware PROJECT_CURRENT/Firmware/ECU_ManualV1/{ECU_ManualV1.ino,RpmV2.h,EgtGuard.h}, operator web dashboard PROJECT_CURRENT/Tools/index.html, Node server server.js, CI in .github/workflows, host tests in tests/host/**, docs in PROJECT_CURRENT/Docs, README files at the root and in sub-folders).',
  'The working tree holds a large, now FINAL change-set (BASE = commit ' + BASE + ' is the state before this work; most of it is committed on the working branch as checkpoint commits, some may still be uncommitted or untracked: see git -C ' + REPO + ' diff --stat ' + BASE + ' , git -C ' + REPO + ' diff ' + BASE + ' -- <path> and git -C ' + REPO + ' status --short). It was written from the specification ' + SCR + '/fix/SPEC.md and later corrected after an adversarial review; where SPEC and code differ the CODE is the truth for documentation (the notes ' + SCR + '/fix/notes/*.md list deviations, behaviour changes and open issues - read F6.md and every X-*.md).',
  'Ground rules: NO git write commands of any kind. No version bump: the firmware stays "8.0", do not invent a new version number or release date - new CHANGELOG entries go under a heading "Unreleased" at the top. The repository is PUBLIC and the server is live: describe security work neutrally by what the software now does (e.g. "firmware upload and log analysis require an admin token", "file serving restricted to the intended directories") - never describe how the earlier version could be attacked, never mention the owner\'s host name, e-mail, tokens or infrastructure details. Documentation language: follow the language each existing file already uses (most are Vietnamese with English technical terms); keep the existing tone and structure, edit in place rather than rewriting whole files.',
].join('\n')

const WRITE = [
  'You are the technical writer/engineer finishing the documentation. ' + CONTEXT + NOTE,
  'YOU OWN (may edit): README.md files anywhere in the repository, PROJECT_CURRENT/Docs/CHANGELOG* (or the repository\'s existing changelog file wherever it is), and a NEW file PROJECT_CURRENT/Docs/BENCH_DRY_RUN_CHECKLIST.md. Do not edit code, tests, CI or the other docs (RPM_FRONTEND_REWORK.md, EGT_GLOWPLUG_GROUNDING.md ... were written earlier; link to them).',
  'TASKS:',
  '1. README command reference: derive the table of serial commands MECHANICALLY from the firmware parser (handleCommand and the framing code) - every accepted command with its argument form and range, what it replies, when it is refused (ERR:REFUSED reasons) - and replace/correct the existing tables. Remove commands that no longer exist. Same for the code tables: every ERR:/EV: line the firmware can emit with its meaning and what the operator should do (E01..E07, A01..A06, W07, BOOT, ACK, LINK, OTA events), and the telemetry/CONFIG_DATA keys including the new ones (PROTO, TRIP, LINK, PURGE, LIVE, RQ, REDGE, LOOP, SIG values, BUILD).',
  '2. README operating notes: a short section "Behaviour changes in this update" for someone who used the previous firmware/dashboard: trip latch + ack, E-stop hold, heartbeat/link watchdog and what happens when the browser or cable drops, fail-closed cooling purge and its auto-stop, start interlock, EGT-invalid handling, RPM signal states (no more model values), loadcfg/savecfg semantics, OTA flow, admin token for upload/AI analysis and how to configure ADMIN_TOKEN/UPLOAD_DIR on the server (.env.example), what CI now does. Take the list from the code and the notes (F6.md "behaviour changes", X-*.md), not from memory.',
  '3. CHANGELOG: add an "Unreleased" section grouped by Firmware / Dashboard / Server / CI / Docs, concise bullet points, neutral security wording as required above.',
  '4. BENCH_DRY_RUN_CHECKLIST.md (Vietnamese): a step-by-step checklist the owner must complete on the bench BEFORE the next hot run, with fuel line disconnected or pump running on a measuring cup, propane/kerosene shut, igniter observable: flash + EV:BOOT line and BUILD match; DTR/RTS reset behaviour when the browser connects; every output stays off at boot and after reset/brown-out; the hardware button stops everything; E-stop from keyboard and sticky bar, with timing; link-loss test (close the tab / pull the USB cable / kill WiFi) -> ERR:E04 and outputs off; supervisor test if a test hook exists; EGT probe unplugged -> fuel refused, plug back -> recovers; EGT trip check with a heat source if practical; RPM: SIG states with the engine stopped, spun by the starter, and with the starter powered but the sensor unplugged (noise) - compare with an independent tachometer; purge behaviour hot/cold; trip latch + ack; refusals (NO_ROTATION, EGT_INVALID, ESTOP_HOLD); config save/load round trip; OTA check with the engine off; SD log contains the new columns. For each step: the action, the EXACT expected console line or dashboard indication (quote from the code), and a pass/fail box. Add a short list of hardware pre-conditions pointing to RPM_FRONTEND_REWORK.md and EGT_GLOWPLUG_GROUNDING.md. State clearly at the top that none of the firmware changes has been run on the real engine yet.',
  'Verify as you write: every command, code, key, default value, time-out and range you document must be copied from the current code (grep it). Write notes to ' + SCR + '/fix/notes/D2.md. Your final answer is the structured object.',
].join('\n\n')

function checkPrompt(r) {
  return [
    'You are an INDEPENDENT CHECKER of documentation against code. ' + CONTEXT + NOTE,
    'A writer just updated the README files, the changelog and created PROJECT_CURRENT/Docs/BENCH_DRY_RUN_CHECKLIST.md; earlier in the same change-set PROJECT_CURRENT/Docs/RPM_FRONTEND_REWORK.md, EGT_GLOWPLUG_GROUNDING.md and corrections to other docs were written (hardware decisions they must match: ' + SCR + '/fix/HW_DECISIONS.md). Check ALL documentation touched by the change-set (git status/diff) line by line against the current code:',
    '- every serial command, argument range and reply quoted in a doc exists in the firmware exactly as written; every command the firmware accepts is documented; no removed command is still documented anywhere (also the dashboard help texts and the firmware "help" output - report those as mismatches for the code owners, do not edit code);',
    '- every ERR:/EV: code, telemetry key, default value, limit, time-out matches the code (quote both sides);',
    '- every checklist step is executable as written and its expected line is what the firmware/dashboard really prints (drive the full-firmware host simulation in tests/host/sim and the dashboard harness ' + HARNESS + '/ to confirm the expected lines for at least: boot, E-stop, link loss, EGT invalid refusal, NO_ROTATION refusal, trip + ack, purge hot/cold);',
    '- server documentation (.env.example, README server section) matches server.js (variable names, defaults, endpoints, status codes);',
    '- hardware documents: component values and formulas are internally consistent and match HW_DECISIONS.md; no claim is stated as measured fact when it is an estimate;',
    '- public-repository hygiene: no host name, e-mail, token, or description of how the previous version could be attacked; no invented version number or date.',
    'You MAY fix documentation mismatches directly in the documentation files (README*, changelog, files under PROJECT_CURRENT/Docs) - list each under fixed_by_checker - but never edit code, tests or CI; code-side mismatches go into "mismatches" with the exact fix. NO git write commands. Write your report to ' + SCR + '/fix/review2/docs-check.md . Your final answer is the structured object.',
    'WRITER RESULT (JSON):\n' + JSON.stringify(r || { status: 'blocked', summary: 'writer returned nothing' }, null, 1),
  ].join('\n\n')
}

phase('Write')
const w = await agent(WRITE, Object.assign({ label: 'D2:write', phase: 'Write', effort: 'xhigh', schema: RESULT }, AGENT_OPTS))
// The independent docs-vs-code check runs by default; pass args.check === false to skip it.
if (A.check === false) { log('independent docs check skipped (args.check === false)'); return { write: w, check: null } }
phase('Check')
const c = await agent(checkPrompt(w), Object.assign({ label: 'D2:check', phase: 'Check', effort: 'xhigh', schema: CHECK }, AGENT_OPTS))
return { write: w, check: c }
