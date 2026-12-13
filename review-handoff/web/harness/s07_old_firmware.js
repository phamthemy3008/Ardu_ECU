// s07: firmware without PROTO in WEB_DATA: persistent notice after 3 s, never hb/getcfg/ack; everything else as before.
const { openPage, connect, tx, Tester, sleep, visible, toasts } = require('./lib');

new Tester('s07').run(async (T) => {
  const P = await openPage({ ecu: { oldFw: true } });
  const { page } = P;
  await connect(page, { waitProto: false });
  await sleep(1500);
  T.check('no old-firmware notice before 3 s', !(await visible(page, '#oldFwBanner')));
  await sleep(2500);
  T.check('old-firmware notice shown after 3 s without PROTO', await visible(page, '#oldFwBanner'));
  T.check('notice text explains it', (await page.textContent('#oldFwBanner')).length > 20);
  T.check('safety bar says old firmware', (await page.textContent('#sbLink')).includes('FW CŨ'));
  // Operator actions
  await page.evaluate(() => { openWifiModal(); });
  await sleep(300);
  await page.evaluate(() => { closeWifiModal(); sendAck(); requestEcuConfig(true); });
  await sleep(300);
  await page.evaluate(() => { window.__ecu.st.v1 = 1; });
  await sleep(2200);
  await page.evaluate(() => { const p = document.getElementById('pumpSlider'); p.value = '1150'; p.dispatchEvent(new Event('input', { bubbles: true })); });
  await sleep(300);
  await page.keyboard.press('Space');
  await sleep(800);
  const cmds = (await tx(page)).map(e => e.cmd);
  T.check('never sent hb', !cmds.includes('hb'), cmds);
  T.check('never sent getcfg', !cmds.includes('getcfg'));
  T.check('never sent ack', !cmds.includes('ack'));
  T.check('WiFi dialog asks the old way (showcfg)', cmds.includes('showcfg'));
  T.check('slider command still works', cmds.includes('pump 1150'));
  T.check('E-stop still works and is confirmed (echo + EV:A03/A04)', cmds.filter(c => c === 'estop').length === 1 && !(await visible(page, '#estopAlarm')), cmds.filter(c => c === 'estop').length);
  T.check('getcfg request explains why it is not sent', (await toasts(page)).some(t => t.includes('PROTO=2')));
  const ui = await page.evaluate(() => ({ link: document.getElementById('linkVal').textContent, trip: document.getElementById('tripVal').textContent }));
  T.check('LINK/TRIP fields show "not available" instead of fake values', ui.link.includes('FW cũ') && ui.trip === '--', ui);
  T.check('no console errors', P.log.errors.length === 0 && P.log.pageErrors.length === 0, P.log.errors.concat(P.log.pageErrors));
  await P.close();
});
