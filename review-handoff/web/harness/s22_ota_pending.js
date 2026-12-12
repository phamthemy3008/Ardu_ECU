// s22: OTA "PENDING" full-screen dialog: shown while stopped, not re-opened on every telemetry frame after the operator
// pressed Hủy / Xác nhận (until the OTA state changes), and never shown over the controls while the engine may be live
// (a single toast instead, nothing sent automatically).
const { openPage, connect, tx, Tester, sleep, visible, toasts } = require('./lib');

new Tester('s22').run(async (T) => {
  const P = await openPage({ server: { csp: 'task' } });
  const { page, log } = P;
  await connect(page);
  await page.evaluate(() => { window.__ecu.fields = { OTA: 'PENDING_30S' }; });
  await sleep(500);
  T.check('PENDING while stopped: dialog shown', await visible(page, '#otaPendingModal'));
  const n0 = (await tx(page)).length;
  await page.click('#otaPendingModal .btn-danger');
  await sleep(800);
  T.check('Hủy: "ota cancel" sent once', (await tx(page)).slice(n0).filter(e => e.cmd === 'ota cancel').length === 1);
  T.check('Hủy: dialog stays closed although PENDING frames keep coming', !(await visible(page, '#otaPendingModal')));
  await page.evaluate(() => { window.__ecu.fields = { OTA: 'OFF' }; });
  await sleep(400);
  await page.evaluate(() => { window.__ecu.fields = { OTA: 'PENDING_29S' }; });
  await sleep(400);
  T.check('new PENDING episode after OTA left PENDING: dialog shown again', await visible(page, '#otaPendingModal'));
  await page.evaluate(() => { window.__ecu.fields = { OTA: 'OFF' }; });
  await sleep(400);
  // engine live: no full-screen dialog, one toast, nothing sent
  await page.evaluate(() => { window.__ecu.st.pump = 1200; window.__ecu.st.v1 = 1; });
  await sleep(400);
  const n1 = (await tx(page)).length;
  await page.evaluate(() => { window.__ecu.fields = { OTA: 'PENDING_30S' }; });
  await sleep(1200);
  T.check('PENDING while LIVE=1: no full-screen dialog over the controls', !(await visible(page, '#otaPendingModal')));
  const ts = (await toasts(page)).filter(t => /file firmware OTA khác bản đang chạy/.test(t));
  T.check('PENDING while LIVE=1: one toast explains it', ts.length === 1, ts);
  T.check('PENDING while LIVE=1: no OTA command sent automatically', !(await tx(page)).slice(n1).some(e => /ota/.test(e.cmd)));
  T.check('OTA badge shows the countdown', /PENDING/.test(await page.textContent('#otaVal')));
  T.check('no page errors', log.pageErrors.length === 0, log.pageErrors);
  await P.close();
});
