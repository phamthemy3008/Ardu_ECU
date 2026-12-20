// s12: no alert/confirm/prompt in the page source; exercising every former dialog path opens no dialog
// (a blocking dialog would freeze the page -> heartbeat stops -> ECU trips E04).
const { openPage, connect, Tester, sleep, fs, TOOLS, path } = require('./lib');

new Tester('s12').run(async (T) => {
  const src = fs.readFileSync(path.join(TOOLS, 'index.html'), 'utf8');
  const hits = src.split('\n').map((l, i) => [i + 1, l]).filter(([, l]) => /\b(alert|confirm|prompt)\s*\(/.test(l));
  T.check('source has no alert(/confirm(/prompt( calls', hits.length === 0, hits.map(([n, l]) => n + ': ' + l.trim()).slice(0, 5));
  T.check('source never reloads/navigates the page', !/location\.(reload|assign|replace)\s*\(|location\.href\s*=|window\.location\s*=/.test(src));

  const P = await openPage({});
  const { page, log } = P;
  // Not connected paths
  await page.evaluate(async () => {
    document.getElementById('wifiSsidInput').value = '';
    await saveWifiConfig();
    await uploadBinFile();
    await copyConsole('console');
    clearConsole('console'); await copyConsole('console');
    copyFirmwareDownloadLink();
    await executeWebSerialFlash();
    cancelWebSerialFlash(); cancelWebSerialFlash();
    await startWebSerialEraseFlash(); await startWebSerialEraseFlash();
    requestEcuConfig(true);
    sendCmd('pump 1100');
    toggleCmd('ign');
    await saveAndSendSafetySettings();
    copyAiResult();
  });
  await sleep(300);
  // the second erase click above ran a real esptool-js session against the fake ESP32 (chip erased): put the fake
  // ECU firmware back so the rest of the scenario can connect
  T.check('erase (2nd click) ran without any dialog and erased the fake chip', await page.evaluate(() => window.__rom.erased === true));
  await page.evaluate(() => { window.__rom.erased = false; window.__ecu.mode = 'app'; });
  await connect(page);
  await page.evaluate(() => { window.__ecu.st.v1 = 1; window.__ecu.st.pump = 1200; });
  await sleep(400);
  await page.click('#disconnectBtn');          // live -> second-click confirmation instead of confirm()
  await page.evaluate(async () => {
    sendCmd('héllo');                     // non-ASCII -> refused with a toast
    await loadSdConfig();
  });
  await page.evaluate(() => { window.__ecu.st.v1 = 0; window.__ecu.st.pump = 1000; });
  await sleep(400);
  await page.evaluate(async () => { await loadSdConfig(); document.getElementById('cfgPegtMax').value = 'abc'; await saveAndSendSafetySettings(); });
  await page.evaluate(() => { const s = document.getElementById('wifiSsidInput'); s.value = 'a"b'; return saveWifiConfig(); });
  await sleep(300);
  T.check('no native dialog was opened (Playwright dialog events)', log.dialogs.length === 0, log.dialogs);
  T.check('no alert/confirm/prompt function was called', (await page.evaluate(() => window.__dialogs.length)) === 0, await page.evaluate(() => window.__dialogs));
  T.check('page still alive (heartbeat continues)', await page.evaluate(() => link.hbCount > 0 && !!writer));
  T.check('no uncaught page errors', log.pageErrors.length === 0, log.pageErrors);
  await P.close();
});
