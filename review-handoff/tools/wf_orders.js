export const meta = {
  name: 'ecu-fix-orders',
  description: 'Apply curated review findings by work order (sequential stages, parallel engineers inside a stage) and/or independently re-verify them',
  phases: [
    { title: 'Fix', detail: 'engineers work through their work orders, stage after stage' },
    { title: 'Re-verify', detail: 'independent check of every item + regression hunt' },
  ],
}

// args: { scr, repo, mode: 'fix' | 'verify', stages: [ [ { key, owns, order, effort?, resultFile? } , ... ], ... ], note?,
//         base?, compile?, harness?, serverCheck?, model? }
//   mode 'fix'    : stages run one after the other; the engineers of one stage run in parallel.
//   mode 'verify' : every group of every stage gets one independent verifier (all in parallel, 2 at a time).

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

const RESULT = { type: 'object', properties: {
  status: { type: 'string', enum: ['done', 'partial', 'blocked'] },
  summary: { type: 'string' },
  items: { type: 'array', items: { type: 'object', properties: {
    id: { type: 'string' },
    action: { type: 'string', enum: ['fixed', 'fixed_differently', 'not_a_defect', 'not_fixed'] },
    what: { type: 'string' },
    proof: { type: 'string' },
  }, required: ['id', 'action', 'what', 'proof'] } },
  files_changed: { type: 'array', items: { type: 'string' } },
  behaviour_changes: { type: 'array', items: { type: 'string' } },
  open_issues: { type: 'array', items: { type: 'string' } },
  verification: { type: 'string' },
}, required: ['status', 'summary', 'items', 'files_changed', 'behaviour_changes', 'open_issues', 'verification'] }

const REVERIFY = { type: 'object', properties: {
  summary: { type: 'string' },
  items: { type: 'array', items: { type: 'object', properties: {
    id: { type: 'string' },
    verdict: { type: 'string', enum: ['FIXED', 'PARTLY_FIXED', 'NOT_FIXED', 'FIX_INTRODUCED_DEFECT', 'RIGHTLY_REJECTED', 'WRONGLY_REJECTED'] },
    reasoning: { type: 'string' },
  }, required: ['id', 'verdict', 'reasoning'] } },
  new_defects: { type: 'array', items: { type: 'object', properties: {
    severity: { type: 'string', enum: ['critical', 'high', 'medium', 'low'] },
    file: { type: 'string' },
    lines: { type: 'string' },
    title: { type: 'string' },
    evidence: { type: 'string' },
    suggested_fix: { type: 'string' },
  }, required: ['severity', 'file', 'lines', 'title', 'evidence', 'suggested_fix'] } },
  suites: { type: 'string' },
}, required: ['summary', 'items', 'new_defects', 'suites'] }

const NOTE = '\n\n' + PATHS + (A.note ? ('\n\nNOTE FROM THE LEAD (binding): ' + A.note) : '')

const CONTEXT = [
  'Repository ' + REPO + ' : ESP32 ECU for a REAL model jet turbine (firmware PROJECT_CURRENT/Firmware/ECU_ManualV1/{ECU_ManualV1.ino,RpmV2.h,EgtGuard.h}, operator web dashboard PROJECT_CURRENT/Tools/index.html (+vendor/), Node server server.js (publicly deployed), CI in .github/workflows, scripts/bump-version.js, host tests in tests/host/**, docs in PROJECT_CURRENT/Docs).',
  'The working tree holds a large change-set (BASE = commit ' + BASE + ' is the state before this work; most of it is committed on the working branch as checkpoint commits) written from the binding specification ' + SCR + '/fix/SPEC.md (read section 0 ground rules, the sections for your area and ALL section 8 addenda; addendum A14 is the newest and wins where it differs). The authors\' notes are in ' + SCR + '/fix/notes/*.md. A final adversarial review (9 dimensions, each finding independently verified) produced findings; the reports are in ' + SCR + '/fix/review2/<dimension>.md and <dimension>.verify.md, the lead\'s binding decisions in ' + SCR + '/fix/review2/curated-final-{fw,web,server,docs}.md.',
  'Tools: firmware compile (ESP32 core 3.3.11, as CI): ' + COMPILE + ' ' + REPO + '/PROJECT_CURRENT/Firmware/ECU_ManualV1 <build_dir under ' + SCR + '/fix/build/> (about 4 minutes - compile only when you need it). All host tests: ' + REPO + '/tests/host/run.sh (module unit tests + whole-firmware host simulation in tests/host/sim, see its README; about 80 s). Dashboard harness (headless Chromium + fake Web Serial + scriptable fake ECU): ' + HARNESS + '/ (README; `node run_all.js`, about 8 minutes; scenario s19 needs ECU_BOOT_APP0, see the README of review-handoff). Server checks: ' + SERVER_CHECK + ' (localhost only). Playwright is resolved by the harness (lib.js).',
  'Ground rules (SPEC section 0 applies in full): NO git write commands of any kind (no commit, push, stash, checkout, restore, reset, clean, add); no version bump (firmware stays "8.0"); never write the owner\'s host name, e-mail or any secret into a file; ESC outputs only through raw LEDC escAttach()/escWriteUs() (never ESP32Servo); no new dependencies; never contact the live server or send project details to an outside service (tests use localhost / https://ecu.example). Text that goes into the repository (comments, test names, docs) describes neutrally what the software does - no references to review rounds, finding ids, the scratchpad or how an earlier version could be misused. Be conservative: this equipment burns kerosene at 150,000 RPM - a fix must never make it possible for fuel or ignition to come on, stay on, or for an emergency stop to be delayed; and it must not introduce false trips or refuse commands the operator legitimately needs.',
  'Work economically: the compute budget is limited. Read your work order and the report passages for your items first; reuse the reviewers\' experiments and prototypes (copy them, do not rebuild them); run the long suites at milestones, not after every edit. Save your notes file early and keep it current - if you are interrupted, the notes are what the next engineer continues from.',
].join('\n')

function fixPrompt(g) {
  return [
    'You are the ENGINEER who owns part of this change-set and must now fix the defects the final review found. ' + CONTEXT + NOTE,
    'YOUR WORK ORDER (binding - it names the files you own, the files you must not touch, your items and their order, the reports to read, the suites to run and your notes file): ' + g.order + ' . Summary of ownership: group ' + g.key + ' may edit ONLY: ' + g.owns + '. If an item can only be fixed in a file you do not own, do not touch that file: record the exact change needed under open_issues.',
    'For EVERY item of the work order, highest priority first:',
    '1. Reproduce it first (run the reviewer\'s experiment or your own) so that you can show before/after. If you cannot reproduce it and after reading the code are convinced it is not a defect, mark it not_a_defect with your proof - do not "fix" things that are not broken.',
    '2. Fix the root cause with the smallest change that is correct. Order of authority: the LEAD DECISION in the curated file, then SPEC addendum A14, then the verifier\'s guidance, then the reviewer\'s suggestion, then the older SPEC text. Do not refactor unrelated code. If a fix changes operator-visible behaviour or any protocol string, list the exact string under behaviour_changes.',
    '3. Add or extend an automated test for it (tests/host/** for firmware and modules, the dashboard harness scenarios, the server check script) that FAILS without the fix - check that by reverting your fix on a scratch copy for at least the high and medium items. Tests that live in the repository must be self-contained (no paths into the scratchpad).',
    '4. After all items: run the suites your work order names and fix anything you broke. Paste the pass/fail summary into "verification". Never weaken, skip or delete a test to get it green; if a test expectation was wrong or describes behaviour that a lead decision changed, say so and why.',
    'If you run out of time or context: stop at an item boundary with the tree compiling and the suites green, mark the remaining items not_fixed with status "partial", and say exactly where you stopped. A half-applied item is worse than an untouched one.',
    'Your final answer is the structured object.',
  ].join('\n\n')
}

function verifyPrompt(g) {
  return [
    'You are an INDEPENDENT VERIFIER. An engineer just applied fixes for review findings; you did not write them and must not trust the engineer\'s claims. ' + CONTEXT + NOTE,
    'GROUP: ' + g.key + ' (files: ' + g.owns + '). The work order that had to be carried out: ' + g.order + ' (it names the items and the binding text). The engineer\'s notes: ' + SCR + '/fix/notes/X-' + g.key + '.md ; the engineer\'s structured result (JSON): ' + (g.resultFile || '(not saved - use the notes)') + ' . The repository is READ-ONLY for you (no edits, no git write commands); experiments go under ' + SCR + '/fix/review2/work/reverify-' + g.key + '/ (copy what you need there).',
    'For EACH item id of the work order: re-run the original proof of the defect against the current tree (or build your own experiment) and decide FIXED / PARTLY_FIXED / NOT_FIXED / FIX_INTRODUCED_DEFECT; for items the engineer rejected decide RIGHTLY_REJECTED / WRONGLY_REJECTED. Check the fix against the LEAD DECISION (not only against the reviewer\'s text). Read the changed code yourself: git -C ' + REPO + ' diff ' + BASE + ' -- <path> shows the whole change-set for a tracked file; git -C ' + REPO + ' log --oneline -8 and git -C ' + REPO + ' diff <commit before this fix-up round> -- <path> show what this round changed (the lead\'s note names the commit); files listed as untracked by git status are new - read them directly.',
    'Then hunt for REGRESSIONS caused by the fixes: read every hunk this round touched in context; check each against the SPEC (addendum A14 included) and against the safety rules (no path may energise fuel/ignition or delay a stop; no new false trip or wrongly refused command; the protocol strings still match what the other components expect - grep the counterpart files); run the complete suites yourself (firmware: CI-toolchain compile into your own build dir + tests/host/run.sh; dashboard: all harness scenarios; server: check script) and report the real results under "suites". Check that new tests really fail without the fix (mutation check on a scratch copy for at least the high and medium items).',
    'Report anything new you find under new_defects with proof. Write your full report to ' + SCR + '/fix/review2/reverify-' + g.key + '.md . Your final answer is the structured object.',
  ].join('\n\n')
}

const mode = A.mode || 'fix'
const stages = A.stages || []
if (!stages.length) { log('no stages passed in args.stages - nothing to do'); return { results: [] } }

const results = []
if (mode === 'fix') {
  for (let i = 0; i < stages.length; i++) {
    const st = stages[i]
    log('stage ' + (i + 1) + '/' + stages.length + ': ' + st.map(g => g.key).join(' + '))
    const rs = await parallel(st.map(g => () =>
      agent(fixPrompt(g), Object.assign({ label: 'fix:' + g.key, phase: 'Fix', effort: g.effort || 'xhigh', schema: RESULT }, AGENT_OPTS))
        .then(r => ({ key: g.key, fix: r }))))
    for (let j = 0; j < st.length; j++) results.push(rs[j] || { key: st[j].key, fix: null })
    const bad = rs.map((r, j) => (!r || !r.fix || r.fix.status === 'blocked') ? st[j].key : null).filter(Boolean)
    if (bad.length) { log('stage ' + (i + 1) + ' has blocked / missing results (' + bad.join(', ') + ') - later stages are NOT started'); break }
  }
  const out = results.map(x => ({ key: x.key, status: x.fix ? x.fix.status : null, items: x.fix ? x.fix.items.length : 0,
    notFixed: x.fix ? x.fix.items.filter(i => i.action === 'not_fixed').map(i => i.id) : null,
    open: x.fix ? x.fix.open_issues.length : null }))
  log(JSON.stringify(out))
  return { overview: out, results }
}

const flat = stages.flat()
const vs = await parallel(flat.map(g => () =>
  agent(verifyPrompt(g), Object.assign({ label: 'reverify:' + g.key, phase: 'Re-verify', effort: g.effort || 'xhigh', schema: REVERIFY }, AGENT_OPTS))
    .then(v => ({ key: g.key, verify: v }))))
const outv = vs.map((x, j) => x ? ({ key: x.key,
  notFixed: x.verify ? x.verify.items.filter(i => i.verdict !== 'FIXED' && i.verdict !== 'RIGHTLY_REJECTED').map(i => i.id + ':' + i.verdict) : null,
  newDefects: x.verify ? x.verify.new_defects.length : null }) : ({ key: flat[j].key, notFixed: null, newDefects: null }))
log(JSON.stringify(outv))
return { overview: outv, results: vs }
