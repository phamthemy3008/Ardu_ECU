// s06: hb cadence (500 ms) from the Web Worker, also when the tab is hidden and main-thread timers are clamped to 1 s
// or 10 s; fallback to main-thread timers when the CSP blocks blob: workers; served-CSP keeps the worker; file://.
const { openPage, connect, tx, Tester, sleep, startServer, TOOLS } = require('./lib');
const path = require('path');

async function hbStats(page, ms) {
  const tStart = await page.evaluate(() => performance.now());
  await sleep(ms);
  const t = (await tx(page)).filter(e => e.cmd === 'hb' && e.t >= tStart);
  const gaps = t.slice(1).map((e, i) => e.t - t[i].t).sort((a, b) => a - b);
  return { n: t.length, median: gaps.length ? Math.round(gaps[gaps.length >> 1]) : null, max: gaps.length ? Math.round(gaps[gaps.length - 1]) : null };
}

new Tester('s06').run(async (T) => {
  const variants = [
    { name: 'visible tab', ecu: {} },
    { name: 'hidden tab, timers clamped to 1 s', ecu: { hidden: true, throttleMs: 1000 } },
    { name: 'hidden tab, timers clamped to 10 s', ecu: { hidden: true, throttleMs: 10000 } },
    { name: 'served CSP (worker-src blob: allowed) + hidden/1 s', ecu: { hidden: true, throttleMs: 1000 }, server: { csp: 'server' } },
  ];
  for (const v of variants) {
    const P = await openPage({ ecu: v.ecu, server: v.server || {}, settleMs: 1700 });
    const { page } = P;
    await connect(page);
    await page.evaluate(() => { window.__ecu.st.v1 = 1; window.__ecu.st.pump = 1200; });   // engine "live": ECU link watchdog matters
    const s = await hbStats(page, 6000);
    T.check(`[${v.name}] hb median interval ~500 ms`, s.median !== null && s.median >= 400 && s.median <= 600, s);
    T.check(`[${v.name}] longest hb gap < 800 ms`, s.max !== null && s.max < 800, s);
    T.check(`[${v.name}] worker drives the ticks (no main-thread fallback)`, await page.evaluate(() => !!tickWorker && !tickFallback));
    const e04 = await page.evaluate(() => window.__ecu.trips.filter(x => x.code === 'E04').length);
    T.check(`[${v.name}] ECU link watchdog never tripped (no E04)`, e04 === 0, e04);
    T.check(`[${v.name}] telemetry kept the page "fresh" (no link-lost banner)`, !(await page.evaluate(() => document.getElementById('disconnectOverlay').classList.contains('show'))));
    T.check(`[${v.name}] no console errors`, P.log.errors.length === 0 && P.log.pageErrors.length === 0, P.log.errors.concat(P.log.pageErrors));
    // hb stops after disconnect
    await page.evaluate(() => { window.__ecu.st.v1 = 0; window.__ecu.st.pump = 1000; });
    await sleep(400);
    await page.click('#disconnectBtn');
    await sleep(300);
    const n0 = (await tx(page)).length;
    await sleep(1500);
    T.check(`[${v.name}] nothing written after disconnect`, (await tx(page)).length === n0);
    await P.close();
  }

  // CSP without worker-src blob: -> main-thread fallback still sends hb
  {
    const P = await openPage({ server: { csp: 'noworker' }, settleMs: 1900 });
    const { page } = P;
    await connect(page);
    const s = await hbStats(page, 4000);
    T.check('[CSP blocks blob: worker] fallback timer active', await page.evaluate(() => !!tickFallback));
    T.check('[CSP blocks blob: worker] hb still ~500 ms', s.median !== null && s.median >= 400 && s.median <= 600 && s.max < 800, s);
    T.check('[CSP blocks blob: worker] operator warned to keep the tab in front', await page.evaluate(() => document.getElementById('console').textContent.includes('Heartbeat chạy trên luồng chính')));
    T.check('[CSP blocks blob: worker] no uncaught page errors', P.log.pageErrors.length === 0, P.log.pageErrors);
    await P.close();
  }

  // Opened from file:// (no server): page works, worker ticks, hb sent, no errors
  {
    const srv = await startServer({});
    const P = await openPage({ srv, url: 'file://' + path.join(TOOLS, 'index.html'), settleMs: 1700 });
    const { page } = P;
    T.check('[file://] chart loaded from vendor/', await page.evaluate(() => !!ecuChart));
    await connect(page);
    const s = await hbStats(page, 3000);
    T.check('[file://] hb ~500 ms', s.median !== null && s.median >= 400 && s.median <= 600, s);
    T.check('[file://] no console/page errors', P.log.errors.length === 0 && P.log.pageErrors.length === 0, P.log.errors.concat(P.log.pageErrors));
    await P.close();
    await srv.close();
  }
});
