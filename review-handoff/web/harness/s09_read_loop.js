// s09: the serial read loop survives non-fatal read errors, garbage bytes, over-long lines and exceptions thrown by a
// line handler; a fatal error shows the link-lost banner, releases the port, and reconnect works.
const { openPage, connect, tx, Tester, sleep, visible } = require('./lib');

async function teleAge(page) { return page.evaluate(() => performance.now() - link.lastTeleAt); }

new Tester('s09').run(async (T) => {
  const P = await openPage({});
  const { page } = P;
  await connect(page);
  await sleep(500);

  // 1) non-fatal read errors (port.readable is replaced by a fresh stream)
  for (const name of ['BufferOverrunError', 'BreakError', 'FramingError', 'ParityError']) {
    await page.evaluate((n) => window.__port.failNonFatal(n), name);
    await sleep(400);
    T.check(`${name}: telemetry still flowing (age < 300 ms)`, (await teleAge(page)) < 300);
  }
  T.check('non-fatal errors: port still open, no link-lost banner', await page.evaluate(() => window.__port.isOpen && !link.fatal && !document.getElementById('disconnectOverlay').classList.contains('show')));

  // 2) garbage: invalid UTF-8, NUL bytes, 10 kB without newline, a half line
  await page.evaluate(() => {
    window.__port.feedBytes(new Uint8Array([0xff, 0xfe, 0x00, 0xc3, 0x28, 0x0a]));
    window.__port.feed('X'.repeat(10000));
    window.__port.feed('\nWEB_DATA|EGT=');
  });
  await sleep(500);
  T.check('garbage/over-long input: telemetry still parsed', (await teleAge(page)) < 300);

  // 3) a line handler throws (element removed) -> loop continues, E-stop confirmation still processed
  await page.evaluate(() => { window.__savedRq = document.getElementById('rqVal'); window.__savedRq.remove(); });
  await sleep(600);
  await page.keyboard.press('Space');
  await sleep(900);
  const estops = (await tx(page)).filter(e => e.cmd === 'estop').length;
  T.check('handler exceptions: E-stop still confirmed (1 write, no alarm)', estops === 1 && !(await visible(page, '#estopAlarm')), estops);
  T.check('handler exceptions reported once in the log, not as uncaught page errors', P.log.pageErrors.length === 0 && (await page.textContent('#console')).includes('Lỗi xử lý một dòng từ ECU'), P.log.pageErrors);
  T.check('handler exceptions: port still open', await page.evaluate(() => window.__port.isOpen && !link.fatal));
  await page.evaluate(() => { document.getElementById('redgeVal').before(window.__savedRq); });

  // 4) fatal error -> link-lost banner, port released, E-stop raises the alarm, reconnect works
  await page.evaluate(() => window.__port.failFatal('NetworkError'));
  await sleep(500);
  T.check('fatal: link-lost banner shown', await visible(page, '#disconnectOverlay'));
  T.check('fatal: port closed and writer released', await page.evaluate(() => !window.__port.isOpen && !writer && link.fatal));
  T.check('fatal: connect button says link lost', (await page.textContent('#connectBtn')).includes('Mất Kết Nối'));
  T.check('fatal: safety bar says USB lost', (await page.textContent('#sbLink')).includes('MẤT KẾT NỐI USB'));
  await page.keyboard.press('Space');
  await sleep(200);
  T.check('fatal: E-stop now raises the alarm (cannot be sent)', await visible(page, '#estopAlarm'));
  await page.click('#estopAlarmDismiss');
  await page.click('#linkLostReconnectBtn');
  await page.waitForFunction(() => window.__port.isOpen && writer && link.protoV2 && tele.fresh, null, { timeout: 5000 });
  await sleep(400);
  T.check('reconnect from the banner works and the banner hides', !(await visible(page, '#disconnectOverlay')));
  const n0 = (await tx(page)).length;
  await page.keyboard.press('Space');
  await sleep(500);
  T.check('after reconnect E-stop is written and confirmed', (await tx(page)).slice(n0).some(e => e.cmd === 'estop') && !(await visible(page, '#estopAlarm')));

  // 5) USB unplug event ('disconnect' on navigator.serial)
  await page.evaluate(() => window.__serialDisconnect());
  await sleep(400);
  T.check('USB unplug: link-lost banner shown', await visible(page, '#disconnectOverlay'));
  T.check('USB unplug: no uncaught errors', P.log.pageErrors.length === 0, P.log.pageErrors);

  // 6) telemetry silence (ECU hung) -> banner after ~2 s, hides when telemetry resumes
  await page.click('#linkLostReconnectBtn');
  await page.waitForFunction(() => window.__port.isOpen && writer && tele.fresh, null, { timeout: 5000 });
  await page.evaluate(() => { window.__ecu.telemetry = false; });
  await sleep(1500);
  T.check('telemetry silent 1.5 s: no banner yet', !(await visible(page, '#disconnectOverlay')));
  await sleep(1000);
  T.check('telemetry silent 2.5 s: link-lost banner', await visible(page, '#disconnectOverlay'));
  T.check('stale telemetry: engine treated as possibly live (locks on)', await page.evaluate(() => engineMaybeLive() && document.getElementById('startFwFlashBtn').disabled));
  await page.evaluate(() => { window.__ecu.telemetry = true; });
  await sleep(400);
  T.check('telemetry back: banner hides', !(await visible(page, '#disconnectOverlay')));
  T.check('no console errors', P.log.errors.length === 0, P.log.errors);
  await P.close();
});
