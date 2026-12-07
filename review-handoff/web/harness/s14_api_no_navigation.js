// s14: failed / redirected / unauthorised API calls never reload or navigate the page (a login redirect must not
// take the operator away from a running engine); errors are shown in-page; control keeps working.
const { openPage, connect, tx, Tester, sleep, toasts, fs } = require('./lib');
const { ADMIN_TOKEN, REAL_FW } = require('./server');
const FW = fs.readFileSync(REAL_FW);   // valid image: passes the client-side check, so the request really reaches the server

new Tester('s14').run(async (T) => {
  for (const mode of ['redirect', 'unauth', 'down']) {
    const P = await openPage({ server: { api: mode }, settleMs: 800 });
    const { page, log } = P;
    const url0 = page.url();
    await connect(page);
    await page.evaluate((t) => sessionStorage.setItem('ecuAdminToken', t), ADMIN_TOKEN);
    await page.evaluate(() => { window.__ecu.st.v1 = 1; window.__ecu.st.pump = 1200; });
    // Every API user
    await page.evaluate(async () => {
      fetchFirmwareVersion();
      openFirmwareModal();
      await analyzeConsoleData(false);
    });
    await page.setInputFiles('#binFileInput', { name: 'fw.bin', mimeType: 'application/octet-stream', buffer: FW });
    await page.evaluate(async () => { await uploadBinFile(); });
    await page.evaluate(() => { window.__ecu.st.v1 = 0; window.__ecu.st.pump = 1000; });
    await sleep(400);
    await page.evaluate(async () => { document.querySelector('input[name="fwSource"][value="default"]').checked = true; await startWebSerialFlash(); });
    await sleep(800);
    T.check(`[${mode}] page never navigated or reloaded`, log.navigations.length === 1 && page.url() === url0, log.navigations);
    T.check(`[${mode}] still connected, heartbeat running`, await page.evaluate(() => !!writer && link.hbCount > 0));
    const ai = await page.evaluate(() => ({ html: document.getElementById('aiResult').innerHTML, text: document.getElementById('aiResult').textContent }));
    T.check(`[${mode}] AI error shown as text in the modal`, ai.text.includes('❌') && !/<img|<script/i.test(ai.html), ai.text.slice(0, 160));
    const up = await page.textContent('#uploadStatusText');
    T.check(`[${mode}] upload error shown in-page (server reached, not the local image check)`, up.includes('Lỗi upload') && !/không phải firmware ứng dụng/.test(up), up);
    T.check(`[${mode}] upload did not fill/send an OTA URL`, !(await tx(page)).some(e => /^set ota/.test(e.cmd)));
    const fw = await page.textContent('#fwConsoleLog');
    T.check(`[${mode}] flasher reports the download error, no fake success`, /Lỗi tải file/.test(fw) && !/THÀNH CÔNG/.test(fw), fw.split('\n').slice(-3).join(' | '));
    T.check(`[${mode}] no dialogs`, log.dialogs.length === 0 && (await page.evaluate(() => window.__dialogs.length)) === 0);
    T.check(`[${mode}] no uncaught page errors`, log.pageErrors.length === 0, log.pageErrors);
    // E-stop still fine
    const n = (await tx(page)).length;
    await page.keyboard.press('Space');
    await sleep(400);
    T.check(`[${mode}] E-stop still written and confirmed`, (await tx(page)).slice(n).some(e => e.cmd === 'estop') && !(await page.evaluate(() => document.getElementById('estopAlarm').classList.contains('show'))));
    await P.close();
  }
  // Healthy server: AI markdown is escaped (no markup from the server response)
  {
    const P = await openPage({});
    const { page } = P;
    await page.evaluate((t) => sessionStorage.setItem('ecuAdminToken', t), ADMIN_TOKEN);
    await page.evaluate(async () => { await analyzeConsoleData(false); });
    await sleep(300);
    const r = await page.evaluate(() => ({ xss: window.__xss, imgs: document.querySelectorAll('#aiResult img').length, text: document.getElementById('aiResult').textContent }));
    T.check('[ok] AI answer rendered without executing/rendering server-provided markup', r.xss === undefined && r.imgs === 0 && r.text.includes('bold'), r);
    await page.setInputFiles('#binFileInput', { name: 'fw.bin', mimeType: 'application/octet-stream', buffer: FW });
    await page.evaluate(async () => { await uploadBinFile(); });
    await sleep(200);
    const v = await page.evaluate(() => ({ url: document.getElementById('otaHostInput').value, dirty: document.getElementById('otaHostInput').dataset.dirty }));
    T.check('[ok] upload fills the OTA URL field (marked edited) without sending it to the ECU', /\/firmware\.bin$/.test(v.url) && v.dirty === '1', v);
    T.check('[ok] no console errors', P.log.errors.length === 0 && P.log.pageErrors.length === 0, P.log.errors.concat(P.log.pageErrors));
    await P.close();
  }
});
