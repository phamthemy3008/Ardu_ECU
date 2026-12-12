// s08: demo mode and a real port are mutually exclusive; demo never writes to the port; DEMO badge visible.
const { openPage, connect, tx, Tester, sleep, visible, toasts } = require('./lib');

new Tester('s08').run(async (T) => {
  const P = await openPage({});
  const { page } = P;
  await page.click('#simBtn');
  await sleep(1200);
  T.check('demo on: DEMO badge visible in the safety bar', (await visible(page, '#sbDemo')) && (await page.textContent('#sbDemo')).includes('DEMO'));
  T.check('demo telemetry is marked [SIM] in the log', (await page.textContent('#webStatusConsole')).includes('[SIM] RX <- WEB_DATA|'));
  T.check('demo never asked for a port', (await page.evaluate(() => window.__requestPortCalls)) === 0);
  await page.evaluate(() => { sendCmd('starter 1300'); });
  await page.keyboard.press('Space');
  await sleep(600);
  T.check('demo E-stop answered by the simulator', (await page.textContent('#console')).includes('[SIM] RX <- EV:A0'));
  T.check('demo state does not show a USB stop alarm', !(await visible(page, '#estopAlarm')));
  // Connecting ends the demo first
  await connect(page);
  T.check('connecting stopped the demo', await page.evaluate(() => !isSimMode && !simTimer));
  T.check('DEMO badge gone', !(await visible(page, '#sbDemo')));
  await sleep(500);
  const cmds = (await tx(page)).map(e => e.cmd);
  T.check('none of the demo commands reached the port', !cmds.some(c => c === 'starter 1300' || c === 'estop'), cmds);
  // Demo cannot start while a port is open
  await page.click('#simBtn');
  await sleep(300);
  T.check('demo refused while connected', await page.evaluate(() => !isSimMode));
  T.check('operator told to disconnect first', (await toasts(page)).some(t => t.includes('ngắt kết nối trước khi bật Demo')));
  // Version label shows the real ECU, not SIM
  T.check('VER shows the real ECU version', (await page.textContent('#ecuVersion')) === '8.1');
  T.check('no console errors', P.log.errors.length === 0 && P.log.pageErrors.length === 0, P.log.errors.concat(P.log.pageErrors));
  await P.close();
});
