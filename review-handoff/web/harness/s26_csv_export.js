// s26: CSV export of the whole session:
//  - real telemetry rows: SIG, TRIP, LINK, PURGE, LIVE, RQ columns; RPM / FRPM EMPTY (never 0) when SIG is not OK/STALE;
//    events column (ERR/EV/REFUSED/USB); formula-like strings neutralised;
//  - memory bound: ring of 43,200 rows (6 h @ 2 Hz), older rows dropped and counted;
//  - 43,200-row export is time-sliced: no long task >= 200 ms, heartbeat keeps its 500 ms rhythm (no gap >= 1 s),
//    Space during the export writes estop at once; a second click while busy is refused with a message;
//  - demo data is exported only when there is no real data, as DEMO_*.csv.
const { openPage, connect, tx, Tester, sleep, toasts, fs } = require('./lib');
const HEADER = 'Time_ISO,T_ms,EGT_C,EGT_Status,dEGT_Cps,PEGT_3s_C,RPM,FRPM,RRPM,SIG,RNOISE,PUMP_us,START_us,IGN,V1,V2,TRIP,LINK,PURGE,LIVE,RQ,REDGE,LOOP_ms,Events';

async function exportCsv(page, during) {
  const dlP = page.waitForEvent('download', { timeout: 60000 });
  await page.evaluate(() => { window.__expDone = false; window.__expP = exportTelemetryCSV().then(() => { window.__expDone = true; }); });
  if (during) await during();
  const dl = await dlP;
  const p = await dl.path();
  await page.waitForFunction(() => window.__expDone, null, { timeout: 60000 });
  return { name: dl.suggestedFilename(), text: fs.readFileSync(p, 'utf8') };
}
const rowsOf = (text) => text.replace(/^﻿/, '').split('\r\n').filter(Boolean);

new Tester('s26').run(async (T) => {
  // ---------- small real session ----------
  const P = await openPage({ server: { csp: 'task' } });
  const { page, log } = P;
  await connect(page);
  await sleep(1200);
  await page.evaluate(() => { window.__ecu.fields = { SIG: 'LOST', RPM: 0, RNOISE: 'NOISY' }; });
  await sleep(500);
  await page.evaluate(() => { window.__ecu.fields = { SIG: 'OK', RPM: 15000, FRPM: 14900, RNOISE: 'CLEAN' }; window.__ecu.st.ign = 1; });
  await sleep(500);
  await page.evaluate(() => { window.__ecu.emit('ERR:REFUSED|NO_ROTATION|ign'); window.__ecu.fields = { SIG: '=HYPERLINK("http://x")', RPM: 0, LINK: '@SUM(A1)' }; });
  await sleep(300);
  await page.evaluate(() => { window.__ecu.fields = {}; window.__ecu.st.ign = 0; });
  await sleep(300);
  const small = await exportCsv(page);
  const L = rowsOf(small.text);
  T.check('file name ECU_Telemetry_*.csv, header with the new columns', /^ECU_Telemetry_.*\.csv$/.test(small.name) && L[0] === HEADER, [small.name, L[0]]);
  const rows = L.slice(1).map(l => l.split(','));
  const col = (n) => HEADER.split(',').indexOf(n);
  const noneRows = rows.filter(r => r[col('SIG')] === 'NONE' || r[col('SIG')] === 'LOST');
  T.check('rows without a valid RPM (SIG NONE/LOST) export RPM and FRPM EMPTY, never 0', noneRows.length >= 5 && noneRows.every(r => r[col('RPM')] === '' && r[col('FRPM')] === ''), noneRows.slice(0, 2));
  const okRows = rows.filter(r => r[col('SIG')] === 'OK');
  T.check('rows with SIG=OK export the RPM', okRows.length >= 3 && okRows.every(r => r[col('RPM')] === '15000' && r[col('FRPM')] === '14900'), okRows.slice(0, 1));
  T.check('TRIP / LINK / PURGE / LIVE / RQ / IGN columns filled from telemetry', rows.every(r => r[col('TRIP')] === 'NONE' && r[col('PURGE')] === '0' && /^[01]$/.test(r[col('LIVE')]) && r[col('RQ')] === '100') &&
    okRows.some(r => r[col('IGN')] === '1' && r[col('LIVE')] === '1'), rows[rows.length - 1]);
  T.check('events column: connect + refusal recorded', /USB:CONNECT/.test(small.text) && /REFUSED:NO_ROTATION/.test(small.text));
  const hostile = rows.filter(r => /HYPERLINK|SUM/.test(r.join(',')));
  T.check('formula-like ECU strings are neutralised (leading \' , no = + @ at a cell start)', hostile.length >= 1 && !/(^|,)"?[=+@]/m.test(small.text.split('\r\n').slice(1).join('\n')) && hostile.every(r => /'=/.test(r.join(','))), hostile.slice(0, 1));

  // ---------- 43,200 rows ----------
  const fill = await page.evaluate(() => {
    const t0 = performance.now();
    const keep = Object.assign({}, tele);
    for (let i = 0; i < 43300; i++) {
      const lost = i % 10 === 0;
      tele.egtOk = true; tele.egt = 400 + (i % 50); tele.rpmValid = !lost; tele.rpm = lost ? 0 : 40000 + i % 1000;
      tele.ign = false; tele.v1 = false; tele.v2 = true; tele.purge = false;
      sessionRecord({ dEGT: '-2.0', PEGT: '398.0', FRPM: lost ? '0' : '40000', RRPM: '40100', PUMP: '1200us', START: '1000us', RQ: '98', REDGE: '667',
        LOOP: '3', SIG: lost ? 'LOST' : 'OK', RNOISE: lost ? 'NOISY' : 'CLEAN', TRIP: 'NONE', LINK: 'ARMED', PURGE: '0', LIVE: '1' }, false, performance.now());
    }
    Object.assign(tele, keep);
    return { ms: Math.round(performance.now() - t0), len: sessionRing.len, n: sessionRing.n, dropped: sessionRing.dropped };
  });
  T.check('ring bounded at 43,200 rows (6 h @ 2 Hz), older rows dropped and counted', fill.len === 43200 && fill.n === 43200 && fill.dropped >= 100, fill);

  await page.evaluate(() => {
    window.__lt = [];
    try { new PerformanceObserver((l) => { for (const e of l.getEntries()) window.__lt.push(Math.round(e.duration)); }).observe({ type: 'longtask', buffered: false }); } catch (e) { window.__lt = null; }
  });
  // slow laptop: CPU 4x slower than this machine for the whole big export
  const cdp = await page.context().newCDPSession(page);
  await cdp.send('Emulation.setCPUThrottlingRate', { rate: 4 });
  await sleep(1500);                         // heartbeat back in rhythm after the synchronous fill
  await page.evaluate(() => { window.__lt.length = 0; });
  const tStart = await page.evaluate(() => performance.now());
  let busyToast = false, estop = null;
  const big = await exportCsv(page, async () => {
    await sleep(30);
    await page.evaluate(() => exportTelemetryCSV());
    busyToast = (await toasts(page)).some(t => /Đang tạo file CSV/.test(t));
    const busyBefore = await page.evaluate(() => csvBusy);
    await page.keyboard.press('Space');
    await sleep(150);
    estop = await page.evaluate((busyBefore) => { const k = window.__keys.filter(k => k.code === 'Space').pop(); const w = window.__wcalls.find(w => w.t >= k.t && /^estop/.test(w.raw)); return { exportRunning: busyBefore && csvBusy, dt: w ? +(w.t - k.t).toFixed(1) : null }; }, busyBefore);
  });
  const tEnd = await page.evaluate(() => performance.now());
  await cdp.send('Emulation.setCPUThrottlingRate', { rate: 1 });
  const BL = rowsOf(big.text);
  const data = BL.slice(1).filter(l => !/^[^,]*,,/.test(l));
  T.check('43,200-row export: header + ~43,200 data rows (rows overwritten during the export are skipped)', BL[0] === HEADER && data.length >= 43150 && data.length <= 43200, { rows: data.length, ms: Math.round(tEnd - tStart) });
  const lostRows = data.filter(l => l.split(',')[col('SIG')] === 'LOST');
  T.check('invalid RPM rows of the big export are empty, not 0', lostRows.length > 4000 && lostRows.every(l => { const c = l.split(','); return c[col('RPM')] === '' && c[col('FRPM')] === ''; }), lostRows.length);
  const lt = await page.evaluate(() => window.__lt);
  T.check('no long task >= 200 ms during the export, CPU throttled 4x (time-sliced build)', Array.isArray(lt) && lt.every(d => d < 200), { longTasks: lt && lt.slice(0, 20), max: lt && Math.max(0, ...lt) });
  const hb = (await tx(page)).filter(e => e.cmd === 'hb' && e.t >= tStart - 600 && e.t <= tEnd + 600).map(e => e.t);
  const gaps = hb.slice(1).map((t, i) => t - hb[i]);
  T.check('heartbeat keeps running during the export (max gap < 1000 ms)', hb.length >= 3 && Math.max(...gaps) < 1000, { n: hb.length, maxGap: Math.round(Math.max(0, ...gaps)), ms: Math.round(tEnd - tStart) });
  T.check('Space while the export is running -> estop written within 50 ms (CPU 4x slower)', estop && estop.exportRunning === true && estop.dt !== null && estop.dt < 50, estop);
  T.check('second click while exporting -> "Đang tạo file CSV" message, one file', busyToast);
  T.check('toast reports rows and the 6 h limit drop', (await toasts(page)).some(t => /Đã xuất \d+ dòng/.test(t) && /giới hạn 43\.200 dòng ≈ 6 giờ/.test(t)));
  T.check('no page errors', log.pageErrors.length === 0 && log.errors.length === 0 && log.dialogs.length === 0, log.pageErrors.concat(log.errors));
  await P.close();

  // ---------- demo only ----------
  const D = await openPage({ server: { csp: 'task' } });
  await D.page.click('#simBtn');
  await sleep(1500);
  const demo = await exportCsv(D.page);
  const DL = rowsOf(demo.text);
  T.check('demo data only -> DEMO_*.csv with demo rows', /^DEMO_ECU_Telemetry_/.test(demo.name) && DL[0] === HEADER && DL.length > 3, demo.name);
  T.check('demo never touched a serial port', await D.page.evaluate(() => window.__requestPortCalls === 0 && window.__openOpts.length === 0));
  await D.close();
});
