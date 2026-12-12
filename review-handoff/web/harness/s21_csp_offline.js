// s21: the page works under EXACTLY the task CSP (same string as the repo's server.js) with every non-local request
// blocked: zero CSP violations, zero console/page errors, no attempt to reach any other host, and the main features
// (chart, heartbeat worker, connect, sliders, E-stop, modals, demo, AI with token, upload, flasher module, CSV / log
// download, clipboard) still run.
const { openPage, connect, tx, Tester, sleep, fs } = require('./lib');
const { TASK_CSP, ADMIN_TOKEN, REAL_FW, serverCsp } = require('./server');

new Tester('s21').run(async (T) => {
  T.check('task CSP is byte-identical to the CSP in the repo server.js', serverCsp() === TASK_CSP, serverCsp());
  const P = await openPage({ server: { csp: 'task' }, settleMs: 1200 });
  const { page, log, srv, ctx } = P;
  await ctx.grantPermissions(['clipboard-read', 'clipboard-write'], { origin: srv.origin });
  T.check('response carries exactly the task CSP', srv.csp === TASK_CSP);
  const boot = await page.evaluate(() => ({ chart: typeof Chart === 'function' && !!ecuChart, worker: !!tickWorker, csp: window.__csp.slice() }));
  T.check('Chart.js (vendor/) and the heartbeat worker (blob:) run under the CSP', boot.chart && boot.worker, boot);
  T.check('load: zero console errors / page errors', log.errors.length === 0 && log.pageErrors.length === 0, log.errors.concat(log.pageErrors));

  // exercise the features
  await connect(page);
  await page.evaluate((t) => sessionStorage.setItem('ecuAdminToken', t), ADMIN_TOKEN);
  await page.evaluate(() => { sendCmd('starter 1100'); });
  await sleep(300);
  await page.keyboard.press('Space');
  await sleep(500);
  T.check('commands and E-stop written under the CSP', (await tx(page)).some(e => e.cmd === 'estop') && (await tx(page)).some(e => e.cmd === 'starter 1100'));
  await page.evaluate(async () => {
    for (const id of ['firmwareModal', 'wifiConfigModal']) { document.getElementById(id).style.display = 'flex'; document.getElementById(id).style.display = 'none'; }
    openFirmwareModal(); closeFirmwareModal();
    openWifiModal();
    await analyzeConsoleData(false);
    closeAiModal();
    await loadEsptool();
  });
  await page.setInputFiles('#binFileInput', { name: 'firmware.bin', mimeType: 'application/octet-stream', buffer: fs.readFileSync(REAL_FW) });
  await page.evaluate(async () => { await uploadBinFile(); });
  const [dl] = await Promise.all([page.waitForEvent('download'), page.evaluate(() => { logConsole('csv test'); downloadConsole('console'); })]);
  T.check('log download works (blob: URL)', !!(await dl.path()));
  await page.evaluate(async () => { await copyConsole('console'); });
  await page.evaluate(() => { document.querySelectorAll('.ecu-modal').forEach(m => { m.style.display = 'none'; }); });
  await page.evaluate(async () => { await disconnectSerial(); });   // (starter still purging -> button would ask twice)
  await sleep(300);
  await page.click('#simBtn');
  await sleep(1500);
  const demo = await page.evaluate(() => isSimMode && tele.fresh);
  T.check('demo mode runs under the CSP', demo);
  await page.click('#simBtn');
  await sleep(300);
  const ai = await page.textContent('#aiResult');
  T.check('AI analysis and upload reached the local server with the token', srv.auth.length >= 2 && srv.auth.every(a => a.authorization === 'Bearer ' + ADMIN_TOKEN) && ai.length > 0, srv.auth);
  const st = await page.evaluate(() => window.__csp.slice());
  T.check('zero CSP violations after exercising everything', st.length === 0 && log.csp.length === 0, st.concat(log.csp));
  T.check('no request to any other host was even attempted', log.blocked.length === 0, log.blocked);
  T.check('only local resources requested', srv.hits.every(h => /^(GET|POST) \/(|index\.html|vendor\/[\w.-]+|api\/[\w/-]+|firmware\.bin|favicon\.ico)$/.test(h)), srv.hits.filter(h => !/^(GET|POST) \/(|index\.html|vendor\/[\w.-]+|api\/[\w/-]+|firmware\.bin|favicon\.ico)$/.test(h)));
  T.check('zero console errors / page errors / dialogs at the end', log.errors.length === 0 && log.pageErrors.length === 0 && log.dialogs.length === 0, log.errors.concat(log.pageErrors));
  await P.close();

});
