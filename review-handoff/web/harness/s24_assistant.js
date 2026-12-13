// s24: Smart Assistant (startup guide) - pure decision part run in the page (assistantMemory / assistantStep) plus the
// wired-up card with the fake ECU:
//  - hung / hot start, EGT invalid, trip, LIVE=0, RPM not valid (LOST/STALE/UNTRUSTED/AMBIG), near the CONFIG_DATA
//    limits and the 3 s projection, light-off timeout, flame loss: never advice to add fuel or keep the igniter on;
//  - invariant fuzz (random walks, 40,000 steps): every advice with fuelUp/ignKeep satisfies the safety gate;
//  - no flapping (2 Hz alternating / noisy inputs -> bounded changes per minute), danger shown at once;
//  - the card never sends a command, renders text only (hostile EGT fault string), switches to "no data" when the
//    telemetry stops, and uses the CONFIG_DATA limits (or the assumed low ones before CONFIG_DATA).
const { openPage, connect, tx, Tester, sleep } = require('./lib');

new Tester('s24').run(async (T) => {
  const P = await openPage({ server: { csp: 'task' } });
  const { page, log } = P;

  // ---------------- pure decision part ----------------
  const r = await page.evaluate(() => {
    const LIM = { pegtMax: 740, egtMax: 800, maxRpm: 160000, fromEcu: true };
    const base = { fresh: true, egt: 25, egtOk: true, egtFault: '', degt: 0, pegt: NaN, rpm: 0, rpmOk: false, rpmWhy: 'SIG=NONE',
      pump: 1000, start: 1000, ign: false, v1: false, v2: false, trip: 'NONE', live: false, purge: false, lim: LIM };
    const run = (frames, opts = {}) => {     // frames: array of partial snapshots, 500 ms apart
      const m = assistantMemory(); const out = []; let t = opts.t0 || 0;
      for (const f of frames) { out.push(assistantStep(Object.assign({}, base, { t }, f), m)); t += 500; }
      return out;
    };
    const rep = (f, n) => Array.from({ length: n }, () => f);
    const res = {};
    const fuelOrIgn = (o) => o.some(a => a.fuelUp || a.ignKeep);
    // 1. hung hot start (ECU266-like): V1 + IGN, pump 1066, EGT climbing past 500 with RPM 6,000
    const hot = [];
    for (let i = 0; i < 20; i++) hot.push({ live: true, pump: 1066, start: 1360, ign: true, v1: true, egt: 450 + i * 6, degt: 12, rpm: 6200, rpmOk: true });
    const oh = run(hot);
    res.hotFirst = oh.findIndex(a => a.key === 'HOT_START');
    res.hotEgt = res.hotFirst >= 0 ? hot[res.hotFirst].egt : null;
    res.hotLevel = res.hotFirst >= 0 ? oh[res.hotFirst].level : '';
    res.hotText = res.hotFirst >= 0 ? oh[res.hotFirst].title + ' ' + oh[res.hotFirst].text : '';
    res.hotFuel = oh.slice(res.hotFirst).some(a => a.fuelUp || a.ignKeep);
    res.hotNoFuelWhileAbove480 = !oh.some((a, i) => (a.fuelUp || a.ignKeep) && hot[i].egt >= 480);
    // 2. EGT invalid with fuel on / with fuel off
    const ei = run([{ live: true, pump: 1100, v1: true, ign: true, egtOk: false, egt: NaN, egtFault: 'ERR(OPEN)', rpm: 9000, rpmOk: true }]);
    res.egtInv = ei[0].key + '/' + ei[0].level + '/' + ei[0].fuelUp + '/' + /Space/.test(ei[0].text);
    const ei2 = run([{ egtOk: false, egt: NaN, egtFault: 'ERR(OPEN)' }]);
    res.egtInvOff = ei2[0].key + '/' + ei2[0].level;
    // 3. RPM not valid in every start phase: never fuel / igniter advice
    const phases = [
      { live: true, start: 1300 },                                                   // spin
      { live: true, start: 1300, ign: true },                                        // prime
      { live: true, start: 1400, ign: true, v1: true, pump: 1050, egt: 40 },          // wait light
      { live: true, start: 1500, ign: true, v1: true, pump: 1060, egt: 200, degt: 5 }, // burner
      { live: true, start: 1600, ign: true, v1: true, pump: 1080, egt: 320, degt: 4 }, // open V2
      { live: true, start: 1700, ign: true, v1: true, v2: true, pump: 1150, egt: 380, degt: 4 }, // vaporizer
      { live: true, start: 1100, v2: true, pump: 1200, egt: 500, degt: 0 }           // running
    ];
    res.rpmInvalid = {};
    for (const why of ['SIG=LOST', 'SIG=STALE', 'RPM chưa đáng tin', 'tín hiệu mập mờ']) {
      let bad = 0;
      for (const ph of phases) if (fuelOrIgn(run(rep(Object.assign({ rpm: 40000, rpmOk: false, rpmWhy: why }, ph), 30)))) bad++;
      res.rpmInvalid[why] = bad;
    }
    // same phases WITH valid RPM do give fuel advice somewhere (the assistant is not simply mute)
    res.validGivesAdvice = phases.map(ph => fuelOrIgn(run(rep(Object.assign({ rpm: ph.v2 && !ph.ign ? 36000 : 9000, rpmOk: true }, ph), 30)))).filter(Boolean).length;
    // 4. trip latched / LIVE=0 / purge: no fuel advice
    res.trip = run(rep({ trip: 'E02', live: true, start: 1300, egt: 300, rpm: 9000, rpmOk: true }, 10)).map(a => a.key + (a.fuelUp || a.ignKeep ? '+' : '')).pop();
    res.live0 = fuelOrIgn(run(phases.map(ph => Object.assign({}, ph, { live: false, rpm: 9000, rpmOk: true })).flatMap(f => rep(f, 12))));
    res.purge = run(rep({ purge: true, live: true, start: 1300, egt: 300, rpm: 9000, rpmOk: true }, 4)).pop().key;
    // 5. near CONFIG_DATA limits (low limits from the ECU) and 3 s projection
    const lowLim = { pegtMax: 520, egtMax: 560, maxRpm: 60000, fromEcu: true };
    const near = run(rep({ live: true, v2: true, pump: 1250, start: 1100, egt: 515, degt: 0, rpm: 40000, rpmOk: true, lim: lowLim }, 8));
    res.nearKey = near[near.length - 1].key + '/' + near[near.length - 1].level;
    res.nearFuel = fuelOrIgn(near);
    const proj = run(rep({ live: true, v2: true, pump: 1250, start: 1100, egt: 430, degt: 22, rpm: 40000, rpmOk: true, lim: lowLim }, 6));
    res.projKey = proj[proj.length - 1].key;
    res.projFuel = fuelOrIgn(proj);
    const rpmLim = run(rep({ live: true, v2: true, pump: 1250, start: 1100, egt: 420, degt: 0, rpm: 56000, rpmOk: true, lim: lowLim }, 6));
    res.rpmLimKey = rpmLim[rpmLim.length - 1].key;
    // assumed low limits before CONFIG_DATA (EGT 640 is fine for the ECU defaults, not for the assumed 700)
    const noCfg = run(rep({ live: true, v2: true, pump: 1250, start: 1100, egt: 640, degt: 0, rpm: 45000, rpmOk: true, lim: { fromEcu: false } }, 6));
    res.noCfg = noCfg[noCfg.length - 1].key + '/' + fuelOrIgn(noCfg);
    // 6. light-off timeout, then purge needed
    const lo = run(rep({ live: true, start: 1250, ign: true, v1: true, pump: 1050, egt: 30, degt: 0, rpm: 4000, rpmOk: true }, 24)
      .concat(rep({ live: true, start: 1250, egt: 30, degt: 0, rpm: 4000, rpmOk: true }, 20)));
    res.lightoffAt = lo.findIndex(a => a.key === 'NO_LIGHTOFF') * 0.5;
    res.purgeAfter = lo[lo.length - 1].key;
    res.loFuelAfterTimeout = lo.slice(4).some(a => a.fuelUp || a.ignKeep);
    // 7. flame loss while running on V2: EGT drops 20 C/s
    const fl = [];
    for (let i = 0; i < 12; i++) fl.push({ live: true, v2: true, pump: 1200, start: 1100, egt: 600, degt: 0, rpm: 42000, rpmOk: true });
    for (let i = 0; i < 8; i++) fl.push({ live: true, v2: true, pump: 1200, start: 1100, egt: 600 - (i + 1) * 12, degt: -24, rpm: 40000 - i * 800, rpmOk: true });
    const ofl = run(fl);
    const fi = ofl.findIndex(a => a.key === 'FLAME_LOSS');
    res.flame = fi >= 0 ? (fi - 12) * 0.5 : -1;
    res.flameText = fi >= 0 ? ofl[fi].text : '';
    res.flameFuel = ofl.slice(12).some(a => a.fuelUp || a.ignKeep);
    // 8. flapping: 2 Hz alternation between two neighbouring states for 60 s, and noisy RPM/dEGT for 120 s
    const alt = [];
    for (let i = 0; i < 120; i++) alt.push(i % 2 ? { live: true, start: 1500, ign: true, v1: true, pump: 1060, egt: 220, degt: 2, rpm: 7000, rpmOk: true }
                                             : { live: true, start: 1500, ign: true, v1: true, pump: 1060, egt: 220, degt: -2, rpm: 7000, rpmOk: true });
    const oa = run(alt);
    res.altChanges = oa.reduce((n, a, i) => n + (i && a.key !== oa[i - 1].key ? 1 : 0), 0);
    let seed = 7; const rnd = () => (seed = (seed * 1103515245 + 12345) & 0x7fffffff) / 0x7fffffff;
    const noisy = [];
    for (let i = 0; i < 240; i++) noisy.push({ live: true, start: 1700, ign: true, v1: true, v2: true, pump: 1200, egt: 380 + rnd() * 20, degt: (rnd() - 0.5) * 14, rpm: 9000 + rnd() * 8000, rpmOk: rnd() > 0.1 });
    const on = run(noisy);
    let maxPerMin = 0;
    const ch = []; on.forEach((a, i) => { if (i && a.key !== on[i - 1].key) ch.push(i * 500); });
    for (let i = 0, j = 0; i < ch.length; i++) { while (ch[i] - ch[j] > 60000) j++; maxPerMin = Math.max(maxPerMin, i - j + 1); }
    res.noisyMaxPerMin = maxPerMin;
    // a danger shows at once even right after another advice was displayed
    const imm = run([{ live: true, start: 1300, rpm: 4000, rpmOk: true }, { live: true, start: 1300, rpm: 4000, rpmOk: true, ign: true, v1: true, pump: 1100, egt: 600, degt: 10 }]);
    res.dangerImmediate = imm[1].key;
    // 9. invariant fuzz: random walks over all inputs; every fuel / igniter advice must pass the gate
    let viol = [], nViol = 0, fuelSeen = 0, steps = 0;
    for (let walk = 0; walk < 40; walk++) {
      const m = assistantMemory();
      const s = Object.assign({}, base, { live: true, start: 1300 });
      const lim = rnd() < 0.3 ? { fromEcu: false } : { pegtMax: 450 + rnd() * 400, egtMax: 500 + rnd() * 400, maxRpm: 40000 + rnd() * 160000, fromEcu: true };
      for (let k = 0; k < 1000; k++) {
        steps++;
        const pick = rnd();
        if (pick < 0.05) s.ign = !s.ign; else if (pick < 0.1) s.v1 = !s.v1; else if (pick < 0.13) s.v2 = !s.v2;
        else if (pick < 0.2) s.pump = Math.max(1000, Math.min(1600, s.pump + (rnd() - 0.45) * 60));
        else if (pick < 0.25) s.start = Math.max(1000, Math.min(2000, s.start + (rnd() - 0.5) * 200));
        s.egt = Math.max(15, Math.min(1000, s.egt + (rnd() - 0.45) * 40)); s.degt = (rnd() - 0.5) * 60;
        s.pegt = rnd() < 0.5 ? NaN : s.egt + s.degt * 3;
        s.egtOk = rnd() > 0.03; s.rpmOk = rnd() > 0.15; s.rpm = Math.max(0, Math.min(250000, (s.rpm || 3000) + (rnd() - 0.48) * 6000));
        s.trip = rnd() < 0.02 ? 'E02' : 'NONE'; s.live = rnd() > 0.05; s.purge = rnd() < 0.03; s.fresh = rnd() > 0.02;
        const snap = Object.assign({}, s, { t: k * 500, lim, egt: s.egtOk ? s.egt : NaN });
        const a = assistantStep(snap, m);
        if (!(a.fuelUp || a.ignKeep)) continue;
        fuelSeen++;
        const L = lim.fromEcu ? lim : { pegtMax: 650, egtMax: 700, maxRpm: 120000 };
        const pe = Math.max(snap.egt, isFinite(snap.pegt) ? snap.pegt : -1e9, snap.egt + 3 * snap.degt);
        const why = !snap.fresh ? 'stale' : snap.trip !== 'NONE' ? 'trip' : !snap.live ? 'live0' : snap.purge ? 'purge' : !snap.egtOk ? 'egt' :
          !snap.rpmOk ? 'rpm invalid' : snap.rpm < 2000 ? 'rpm low' : snap.degt <= -5 ? 'falling' : snap.egt >= L.egtMax - 120 ? 'egt near max' :
          pe >= L.pegtMax - 80 ? 'projection' : (snap.rpm < 30000 && snap.egt >= 480) ? 'hot, low rpm' : snap.rpm >= 0.85 * L.maxRpm ? 'rpm near max' : '';
        if (why) { nViol++; if (viol.length < 5) viol.push(why + ' ' + a.key + ' egt=' + Math.round(snap.egt) + ' rpm=' + Math.round(snap.rpm)); }
      }
    }
    res.fuzz = { steps, fuelSeen, violations: nViol, sample: viol };
    return res;
  });

  T.check('hung hot start -> HOT_START (danger) by EGT 510-550 °C, says cut fuel / Space', r.hotFirst >= 0 && r.hotEgt <= 550 && r.hotLevel === 'danger' && /Space/.test(r.hotText), r);
  T.check('hung hot start: no fuel / igniter advice at EGT >= 480 °C with RPM < 30,000', r.hotNoFuelWhileAbove480 && !r.hotFuel);
  T.check('EGT invalid with fuel on -> EGT_INVALID danger, stop advice, no fuel advice', r.egtInv === 'EGT_INVALID/danger/false/true', r.egtInv);
  T.check('EGT invalid with fuel off -> EGT_INVALID warning (do not start)', r.egtInvOff === 'EGT_INVALID/warn', r.egtInvOff);
  T.check('RPM not valid (LOST / STALE / UNTRUSTED / AMBIG) in 7 start phases: never fuel or igniter advice', Object.values(r.rpmInvalid).every(v => v === 0), r.rpmInvalid);
  T.check('same phases with valid RPM: fuel/igniter advice is given (gate opens)', r.validGivesAdvice >= 4, r.validGivesAdvice);
  T.check('trip latched -> TRIP, no fuel advice', r.trip === 'TRIP', r.trip);
  T.check('LIVE=0 in every phase: no fuel / igniter advice', r.live0 === false);
  T.check('PURGE=1 -> purge info', r.purge === 'PURGE', r.purge);
  T.check('EGT near CONFIG_DATA EGT_MAX -> NEAR_LIMIT danger, no fuel advice', r.nearKey === 'NEAR_LIMIT/danger' && !r.nearFuel, r.nearKey);
  T.check('3 s projection near PEGT_MAX -> NEAR_LIMIT, no fuel advice', r.projKey === 'NEAR_LIMIT' && !r.projFuel, r.projKey);
  T.check('RPM near MAX_RPM -> NEAR_LIMIT', r.rpmLimKey === 'NEAR_LIMIT', r.rpmLimKey);
  T.check('no CONFIG_DATA yet: assumed low limits (EGT 640 °C -> NEAR_LIMIT, no fuel advice)', r.noCfg === 'NEAR_LIMIT/false', r.noCfg);
  T.check('fuel + IGN 10 s without light-off -> NO_LIGHTOFF (danger) at ~10 s', r.lightoffAt >= 9.5 && r.lightoffAt <= 11, r.lightoffAt);
  T.check('after the aborted light-off: purge advice, no fuel advice', r.purgeAfter === 'PURGE_NEEDED' && !r.loFuelAfterTimeout, r.purgeAfter);
  T.check('flame loss on V2 (EGT -24 °C/s) -> FLAME_LOSS within 2 s, says no relight', r.flame >= 0 && r.flame <= 2 && /KHÔNG đánh lửa lại/.test(r.flameText), r.flame);
  T.check('flame loss: no fuel / igniter advice', !r.flameFuel);
  T.check('2 Hz alternating input for 60 s: <= 20 advice changes', r.altChanges <= 20, r.altChanges);
  T.check('noisy RPM / dEGT for 120 s: <= 20 advice changes per minute', r.noisyMaxPerMin <= 20, r.noisyMaxPerMin);
  T.check('danger replaces a just-shown advice at once', r.dangerImmediate === 'HOT_START', r.dangerImmediate);
  T.check('fuzz: 40,000 random steps, every fuel / igniter advice passes the safety gate', r.fuzz.violations === 0 && r.fuzz.fuelSeen > 50, r.fuzz);

  // ---------------- wired-up card with the fake ECU ----------------
  await connect(page);
  await sleep(600);
  const t0 = (await tx(page)).length;
  const card = () => page.evaluate(() => ({ badge: $('assistantStateBadge').textContent, text: $('assistantMessage').textContent,
    kids: Array.from($('assistantMessage').children).map(e => e.tagName), imgs: $('assistantCard').querySelectorAll('img,script,iframe').length }));
  const c0 = await card();
  T.check('connected, stopped: card shows the standby step (text only)', /SẴN SÀNG/.test(c0.badge) && c0.kids.every(k => k === 'DIV'), c0);
  // a hot start driven through telemetry
  await page.evaluate(() => { const e = window.__ecu; e.st.start = 1360; e.st.ign = 1; e.st.v1 = 1; e.st.pump = 1066; e.st.egt = 560; e.fields = { RPM: 6000, dEGT: '10.0', PEGT: '590.0' }; });
  await sleep(700);
  const c1 = await card();
  T.check('telemetry hot start -> card shows KHỞI ĐỘNG NÓNG', /KHỞI ĐỘNG NÓNG/.test(c1.badge), c1.badge);
  // hostile EGT fault string
  await page.evaluate(() => { window.__ecu.fields = { EGT: 'ERR(<img src=x onerror=window.__x=1>)' }; });
  await sleep(700);
  const c2 = await card();
  T.check('EGT fault string with markup -> text only, no element created', /LỖI EGT/.test(c2.badge) && c2.imgs === 0 && !(await page.evaluate(() => window.__x)), c2);
  // CONFIG_DATA limits used
  T.check('limits from CONFIG_DATA reach the assistant', await page.evaluate(() => ecuLimits.fromEcu && ecuLimits.egtMax === 800 && ecuLimits.pegtMax === 740));
  await page.evaluate(() => { const e = window.__ecu; e.fields = {}; e.st.ign = 0; e.st.v1 = 0; e.st.pump = 1000; e.st.start = 1000; e.st.egt = 25; });
  await sleep(600);
  // the assistant never wrote anything
  const sent = (await tx(page)).slice(t0).map(e => e.cmd).filter(c => c !== 'hb');
  T.check('assistant sent no command while advising (only hb on the wire)', sent.length === 0, sent);
  // telemetry stops -> "no data"
  await page.evaluate(() => { window.__ecu.telemetry = false; });
  await sleep(2900);
  T.check('telemetry stopped -> card switches to MẤT DỮ LIỆU', /MẤT DỮ LIỆU/.test((await card()).badge), (await card()).badge);
  await page.evaluate(() => { window.__ecu.telemetry = true; });
  await sleep(800);
  T.check('telemetry back -> normal advice again', !/MẤT DỮ LIỆU/.test((await card()).badge));
  // static: no innerHTML in the assistant code
  const src = await page.evaluate(() => [assistantCandidate, assistantStep, renderAssistant, runAssistant, assistantSnapshot].map(f => f.toString()).join('\n'));
  T.check('assistant code uses no innerHTML / sendCmd / writer', !/innerHTML|sendCmd|writer|issueStop/.test(src));
  T.check('no page errors', log.pageErrors.length === 0 && log.errors.length === 0, log.pageErrors.concat(log.errors));
  await P.close();
});
