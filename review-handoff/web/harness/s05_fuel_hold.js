// s05: after an E-stop no fuel-direction command (pump >1000, valve on, ign on, esccal start) leaves the page for 1.5 s,
// whatever the operator does (slider, custom value, toggles, '[' ']' keys, pending throttled slider value); the starter
// (cooling fan) stays usable; after the hold, fuel commands work again.
const { openPage, connect, tx, Tester, sleep, isFuelCmd, toasts } = require('./lib');

new Tester('s05').run(async (T) => {
  const P = await openPage({});
  const { page } = P;
  await connect(page);
  await page.evaluate(() => { window.__ecu.st.v1 = 1; window.__ecu.st.pump = 1200; window.__ecu.st.egt = 50; });
  await sleep(2300);   // telemetry -> v1State true, slider resync window passed

  // A pending throttled pump value: two quick slider moves -> 2nd one sits in the 100 ms throttle timer
  await page.evaluate(() => {
    const p = document.getElementById('pumpSlider');
    p.value = '1250'; p.dispatchEvent(new Event('input', { bubbles: true }));
    p.value = '1400'; p.dispatchEvent(new Event('input', { bubbles: true }));
  });
  await page.keyboard.press('Space');
  const t0 = await page.evaluate(() => window.__keys[window.__keys.length - 1].t);
  // Operator keeps trying to add fuel during the hold
  await page.evaluate(() => {
    const p = document.getElementById('pumpSlider');
    p.value = '1500'; p.dispatchEvent(new Event('input', { bubbles: true }));
    document.getElementById('pumpCustomVal').value = '1300'; startPumpCustom();
    adjustDual(1);
    sendCmd('valve2 on'); sendCmd('ign on'); sendCmd('esccal start'); sendCmd('pump 1600');
    sendCmd('starter 1250');          // cooling fan must stay usable
  });
  await page.keyboard.press(']');
  await sleep(250);
  await page.evaluate(() => sendCmd('valve2 off'));  // STOP-type command: never held back
  await sleep(300);
  await page.evaluate(() => toggleCmd('valve1'));    // ECU closed V1 on estop -> toggle = valve1 on (must be dropped)
  await sleep(700);
  const t = await tx(page);
  const inHold = t.filter(e => e.t > t0 && e.t < t0 + 1500);
  T.check('no fuel-direction frame within 1.5 s after the E-stop', !inHold.some(e => isFuelCmd(e.cmd)), inHold.map(e => e.cmd).filter(c => c !== 'hb'));
  T.check('the pending throttled pump value (1400) was cancelled', !t.some(e => e.cmd === 'pump 1400'));
  T.check('starter commands are still sent during the hold', inHold.some(e => /^starter 1250$/.test(e.cmd)));
  T.check('STOP-type command (valve2 off) still sent during the hold', inHold.some(e => e.cmd === 'valve2 off'));
  T.check('operator is told why the command was ignored', (await toasts(page)).some(x => x.includes('Đang giữ 1,5 s sau DỪNG KHẨN CẤP')));
  const refused = await page.evaluate(() => window.__ecu.rx.filter(r => r.line.startsWith('ERR:REFUSED|ESTOP_HOLD')).length);
  T.check('nothing even reached the ECU hold check (ECU never had to refuse)', refused === 0, refused);

  // After the hold, fuel commands work again (V1 open again via telemetry)
  await page.evaluate(() => { window.__ecu.st.v1 = 1; });
  await sleep(2200);
  await page.evaluate(() => { const p = document.getElementById('pumpSlider'); p.value = '1180'; p.dispatchEvent(new Event('input', { bubbles: true })); });
  await sleep(300);
  T.check('after the hold a pump command is sent again', (await tx(page)).some(e => e.cmd === 'pump 1180'));

  // ALL-OFF also arms the hold
  await page.keyboard.press('Shift+Space');
  const t1 = await page.evaluate(() => window.__keys[window.__keys.length - 1].t);
  await page.evaluate(() => { sendCmd('pump 1300'); sendCmd('valve1 on'); });
  await sleep(400);
  const t2 = (await tx(page)).filter(e => e.t > t1 && e.t < t1 + 1500);
  T.check('ALL-OFF also holds fuel commands for 1.5 s', !t2.some(e => isFuelCmd(e.cmd)), t2.map(e => e.cmd));
  T.check('no console errors', P.log.errors.length === 0 && P.log.pageErrors.length === 0, P.log.errors.concat(P.log.pageErrors));
  await P.close();
});
