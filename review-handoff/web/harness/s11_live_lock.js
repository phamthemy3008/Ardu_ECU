// s11: while LIVE=1 (or telemetry is stale) config/OTA/flash/WiFi actions are disabled with a tooltip and refuse to send;
// beforeunload guard while connected and live; disconnect while live needs a second click.
const { openPage, connect, tx, Tester, sleep, toasts } = require('./lib');

const LOCKED_CMD = /^(savecfg|loadcfg|set wifi|wifi scan|set ota|ota check|ota confirm|set startset|set pumpset|set startstep|set pumpstep|set pegtmax|set egtmax|set maxrpm)/;

new Tester('s11').run(async (T) => {
  const P = await openPage({});
  const { page } = P;
  await connect(page);
  await page.evaluate(() => { window.__ecu.st.v1 = 1; window.__ecu.st.pump = 1200; });
  await sleep(500);
  const locks = await page.evaluate(() => Array.from(document.querySelectorAll('[data-live-lock]')).map(b => ({ id: b.id || b.textContent.trim().slice(0, 30), dis: b.disabled, title: b.title })));
  T.check(`LIVE=1: all ${locks.length} lockable buttons disabled`, locks.length >= 14 && locks.every(l => l.dis), locks.filter(l => !l.dis));
  T.check('LIVE=1: locked buttons explain why (tooltip)', locks.every(l => l.title.includes('Bị khóa khi động cơ đang hoạt động')));
  const n0 = (await tx(page)).length;
  await page.evaluate(async () => {
    document.getElementById('wifiSsidInput').value = 'bench net'; document.getElementById('wifiPassInput').value = 'pw';
    document.getElementById('otaHostInput').value = 'https://ecu.example/firmware.bin'; document.getElementById('otaHostInput').dataset.dirty = '1';
    await saveSdConfig(); await loadSdConfig(); await loadSdConfig(); await saveWifiConfig(); scanWifiCmd(); toggleOtaCmd(true); toggleOtaCmd(false);
    checkOtaVersionCmd(); disconnectWifiCmd(); confirmOtaCmd(); await saveAndSendSafetySettings(); await startWebSerialFlash(); await startWebSerialEraseFlash(); await executeWebSerialFlash();
  });
  await sleep(400);
  const sent = (await tx(page)).slice(n0).map(e => e.cmd).filter(c => c !== 'hb');
  T.check('LIVE=1: calling the actions directly sends nothing locked', !sent.some(c => LOCKED_CMD.test(c)), sent);
  T.check('LIVE=1: operator sees a "bị khóa" message', (await toasts(page)).some(t => t.includes('bị khóa khi động cơ đang hoạt động')));
  T.check('LIVE=1: flash never asked for a port', (await page.evaluate(() => window.__requestPortCalls)) === 1);
  // beforeunload
  const bu = () => page.evaluate(() => { const e = new Event('beforeunload', { cancelable: true }); window.dispatchEvent(e); return e.defaultPrevented; });
  T.check('beforeunload blocked while connected and live', await bu());
  // disconnect needs 2 clicks while live
  await page.click('#disconnectBtn');
  await sleep(200);
  T.check('first disconnect click while live does not disconnect', await page.evaluate(() => !!writer));
  T.check('first click explains E04 auto-stop', (await toasts(page)).some(t => t.includes('E04') && t.includes('bấm lại')));
  // ECU stopped -> unlocked
  await page.evaluate(() => { window.__ecu.st.v1 = 0; window.__ecu.st.pump = 1000; });
  await sleep(500);
  const un = await page.evaluate(() => Array.from(document.querySelectorAll('[data-live-lock]')).filter(b => b.disabled).map(b => b.id || b.textContent.trim().slice(0, 30)));
  T.check('LIVE=0: buttons enabled again', un.length === 0, un);
  T.check('LIVE=0: original tooltips restored', await page.evaluate(() => !Array.from(document.querySelectorAll('[data-live-lock]')).some(b => b.title.includes('Bị khóa'))));
  T.check('beforeunload not blocked when LIVE=0', !(await bu()));
  // stale telemetry -> treated as live
  await page.evaluate(() => { window.__ecu.telemetry = false; });
  await sleep(2600);
  T.check('telemetry stale -> locked again (state unknown)', await page.evaluate(() => document.getElementById('startFwFlashBtn').disabled));
  T.check('telemetry stale -> beforeunload blocked', await bu());
  await page.evaluate(() => { window.__ecu.telemetry = true; });
  await sleep(400);
  await page.click('#disconnectBtn');
  await sleep(500);
  T.check('LIVE=0: single click disconnects', await page.evaluate(() => !writer && !port));
  T.check('not connected: beforeunload not blocked', !(await bu()));
  T.check('no console errors', P.log.errors.length === 0 && P.log.pageErrors.length === 0, P.log.errors.concat(P.log.pageErrors));
  await P.close();
});
