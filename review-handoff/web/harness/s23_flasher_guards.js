// s23: extra guards of the USB flasher / upload / AI payload:
//  - USB link lost while the ECU reported LIVE=1 -> flash and erase refused until the operator reconnects (port untouched),
//  - oversized files (app image + 2 MB padding, > 1,310,720 B) refused before they are read or the port / server is touched,
//  - AI payload: WiFi SSID / OTA URL from CONFIG_DATA and "set ota host" lines are not sent.
const { openPage, connect, Tester, sleep, fs } = require('./lib');
const { ADMIN_TOKEN, REAL_FW } = require('./server');

const fwLog = (page) => page.evaluate(() => Array.from(document.getElementById('fwConsoleLog').childNodes).map(n => n.textContent.trim()).filter(Boolean).join('\n'));
const portState = (page) => page.evaluate(() => ({ opens: window.__openOpts.length, signals: window.__signals.length, picks: window.__requestPortCalls }));

new Tester('s23').run(async (T) => {
  const P = await openPage({ server: { csp: 'task', admin: 'ok' } });
  const { page, log, srv } = P;
  await connect(page);

  // 1. link lost while LIVE=1
  await page.evaluate(() => { window.__ecu.st.pump = 1200; window.__ecu.st.v1 = 1; });
  await sleep(500);
  await page.evaluate(() => window.__port.failFatal('NetworkError'));
  await sleep(500);
  const ps0 = await portState(page);
  const shown = await page.evaluate(async () => { openFirmwareModal(); await startWebSerialFlash(); return getComputedStyle(document.getElementById('flashConfirmModal')).display !== 'none'; });
  await page.evaluate(async () => { await startWebSerialEraseFlash(); await startWebSerialEraseFlash(); });
  await sleep(200);
  let L = await fwLog(page);
  T.check('link lost while LIVE=1: flash and erase refused, port untouched', !shown && /bị từ chối: mất kết nối USB/.test(L) &&
    JSON.stringify(await portState(page)) === JSON.stringify(ps0) && !(await page.evaluate(() => isFlashingInProgess)), L.split('\n').slice(-1)[0]);
  // after a reconnect with the engine stopped the flasher is available again
  await page.evaluate(() => { const e = window.__ecu; e.st.pump = 1000; e.st.v1 = 0; closeFirmwareModal(); });
  await page.evaluate(() => window.__port.close().catch(() => {}));
  await sleep(200);
  // the last state seen was LIVE=1: the first Connect click only warns that opening the port may restart the ECU
  const psR = await portState(page);
  await page.click('#connectBtn');
  await sleep(200);
  T.check('reconnect after a running state: first click only warns, port untouched', JSON.stringify(await portState(page)) === JSON.stringify(psR) &&
    (await page.evaluate(() => document.getElementById('toastContainer').textContent)).includes('KHỞI ĐỘNG LẠI ECU'));
  await connect(page);
  await sleep(600);
  const shown2 = await page.evaluate(async () => { openFirmwareModal(); await startWebSerialFlash(); return getComputedStyle(document.getElementById('flashConfirmModal')).display !== 'none'; });
  T.check('after reconnecting with the engine stopped the confirm dialog is offered again', shown2);
  await page.evaluate(() => { closeFlashConfirmModal(); closeFirmwareModal(); });

  // 2. oversized files: refused before reading / touching the port or the server
  const big = Buffer.concat([fs.readFileSync(REAL_FW), Buffer.alloc(2 * 1024 * 1024, 0xFF)]);
  await page.evaluate(() => { clearFwLog(); document.querySelector('input[name="fwSource"][value="custom"]').checked = true; toggleFwSourceInput(); });
  await page.setInputFiles('#fwFileInput', { name: 'big.bin', mimeType: 'application/octet-stream', buffer: big });
  const ps1 = await portState(page);
  const shown3 = await page.evaluate(async () => { openFirmwareModal(); await startWebSerialFlash(); return getComputedStyle(document.getElementById('flashConfirmModal')).display !== 'none'; });
  L = await fwLog(page);
  T.check('flasher: oversized file refused as too large, no confirm dialog, port untouched', !shown3 && /quá lớn/.test(L) && JSON.stringify(await portState(page)) === JSON.stringify(ps1), L.split('\n').slice(-1)[0]);
  await page.evaluate(() => closeFirmwareModal());
  await page.evaluate((t) => sessionStorage.setItem('ecuAdminToken', t), ADMIN_TOKEN);
  await page.setInputFiles('#binFileInput', { name: 'big.bin', mimeType: 'application/octet-stream', buffer: big });
  const n0 = srv.auth.length;
  await page.evaluate(async () => { await uploadBinFile(); });
  const up = await page.textContent('#uploadStatusText');
  T.check('upload: oversized file refused locally, nothing sent to the server', srv.auth.length === n0 && /quá lớn/.test(up), up);

  // 3. AI payload redaction
  await page.evaluate(() => {
    const e = window.__ecu;
    e.emit('CONFIG_DATA|START_SET=1200|PUMP_SET=1150|START_STEP=10|PUMP_STEP=5|PEGT_MAX=740|EGT_MAX=800|MAX_RPM=160000|WIFI_SSID=MyHomeNet|OTA_URL=https://ecu.example/firmware.bin|PPR=1|RPM_FILTER=60|RPM_EDGE=RISING|LINK_TO=3000|PROTO=2');
    logConsole('TX -> set ota host https://ecu.example/secret-path/firmware.bin');
    e.emit('ERR:E02|PEGT=800|EGT=750');
  });
  await sleep(300);
  await page.evaluate(async () => { await analyzeConsoleData(false); closeAiModal(); });
  const body = (srv.bodies.filter(b => b.path === '/api/analyze-logs').pop() || {}).body || '';
  T.check('AI payload: SSID, OTA URL and "set ota host" lines not sent; errors still sent', body.length > 0 && !/MyHomeNet|ecu\.example/.test(body) && /E02/.test(body), body.slice(0, 200));
  T.check('no page errors / CSP violations / dialogs', log.pageErrors.length === 0 && log.csp.length === 0 && log.dialogs.length === 0, log.pageErrors.concat(log.csp));
  await P.close();
});
