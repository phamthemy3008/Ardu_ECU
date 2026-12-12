// s27: demo (simulator) walk-through against the v2 contract, no serial port at all:
//  boot event, standby advice, NO_ROTATION refusal, starter -> valid RPM + advice, ENGINE_LIVE / RANGE refusals,
//  ArduinoOTA DISABLED text, OTA_ERR text, CONFIG limits used by the assistant, E02 trip + refused fuel + ACK,
//  DEMO_ CSV with the trip in it, demo stop resets everything.
const { openPage, Tester, sleep, toasts, fs } = require('./lib');

new Tester('s27').run(async (T) => {
  const P = await openPage({ server: { csp: 'task' } });
  const { page, log } = P;
  const lastToast = async (re) => (await toasts(page)).filter(t => re.test(t)).pop() || '';
  const ast = () => page.evaluate(() => ({ badge: $('assistantStateBadge').textContent, title: $('assistantMessage').textContent, key: astMem.shown && astMem.shown.key }));
  const waitTele = (fn, arg, ms = 8000) => page.waitForFunction(fn, arg, { timeout: ms });

  await page.click('#simBtn');
  await sleep(1200);
  T.check('demo start: boot event toast (RST=POWERON, VER=SIM), version label', /RST=POWERON, VER=SIM/.test(await lastToast(/khởi động/)) &&
    /SIM/.test(await page.evaluate(() => $('ecuVersion').textContent)), await toasts(page));
  T.check('telemetry in demo: fresh, PROTO 2, LIVE=0, RPM not valid at rest (SIG=NONE)', await page.evaluate(() => tele.fresh && tele.live === false && !tele.rpmValid && tele.sig === 'NONE'));
  T.check('assistant: standby advice (step 1: spin the starter)', (await ast()).key === 'STANDBY', await ast());

  // ign on, then pump > 1000 with no rotation -> NO_ROTATION
  await page.evaluate(() => { sendCmd('ign on'); sendCmd('pump 1200'); });
  await sleep(300);
  T.check('pump start with IGN on and no rotation -> NO_ROTATION refusal text', /TỪ CHỐI "pump".*chưa có bằng chứng trục quay/.test(await lastToast(/TỪ CHỐI/)), await lastToast(/TỪ CHỐI/));
  await page.evaluate(() => sendCmd('ign off'));
  await sleep(300);

  // starter -> valid RPM, advice
  await page.fill('#starterCustomVal', '1300');
  await page.evaluate(() => startStarterCustom());
  await waitTele(() => tele.rpmValid && tele.rpm > 3000 && tele.live === true);
  await sleep(3500);
  const spin = await page.evaluate(() => ({ num: $('rpmNum').textContent, sig: tele.sig, trusted: tele.rpmTrusted }));
  T.check('starter in demo: RPM valid and shown, SIG=OK', spin.sig === 'OK' && /^\d{1,2},\d{3}$/.test(spin.num), spin);
  const a1 = await ast();
  T.check('assistant follows the spin-up (no NO_DATA / STANDBY)', !['NO_DATA', 'STANDBY'].includes(a1.key), a1);

  await page.evaluate(() => { sendCmd('wifi scan'); });
  await sleep(300);
  T.check('wifi scan while live -> ENGINE_LIVE refusal text', /TỪ CHỐI "wifi scan".*đang hoạt động/.test(await lastToast(/TỪ CHỐI/)), await lastToast(/TỪ CHỐI/));
  await page.evaluate(() => { sendCmd('set egtmax 2000'); });
  await sleep(300);
  T.check('set egtmax 2000 -> RANGE refusal text', /TỪ CHỐI "set egtmax".*ngoài phạm vi/.test(await lastToast(/TỪ CHỐI/)), await lastToast(/TỪ CHỐI/));

  await page.evaluate(() => stopStarter());
  await waitTele(() => tele.live === false && tele.rpm === 0, null, 15000);
  await page.evaluate(() => { sendCmd('set ota on'); });
  await sleep(300);
  T.check('set ota on -> ArduinoOTA DISABLED text (not the generic one)', /ArduinoOTA .*không có trong bản firmware này/.test(await lastToast(/TỪ CHỐI "set ota"/)), await lastToast(/TỪ CHỐI/));
  await page.evaluate(() => { sendCmd('ota check'); });
  await sleep(300);
  T.check('ota check -> OTA_ERR|NO_WIFI explained', (await toasts(page)).some(t => /OTA: ECU chưa kết nối Wi-Fi/.test(t)), (await toasts(page)).slice(-3));

  // CONFIG limits drive the assistant
  await page.evaluate(() => { sendCmd('set pegtmax 300'); sendCmd('set egtmax 300'); });
  await sleep(600);
  T.check('CONFIG_DATA from the demo ECU -> limits used by the assistant', await page.evaluate(() => ecuLimits.fromEcu && ecuLimits.pegtMax === 300 && ecuLimits.egtMax === 300), await page.evaluate(() => ecuLimits));

  // run to an E02 trip (low limits)
  await page.evaluate(() => startStarterCustom());
  await waitTele(() => tele.rpmValid && tele.rpm > 3000);
  await page.evaluate(() => { sendCmd('pump 1200'); sendCmd('valve1 on'); sendCmd('ign on'); });
  await waitTele(() => tele.trip === 'E02', null, 15000);
  await sleep(600);
  const trip = await page.evaluate(() => ({ banner: document.querySelector('#tripBanner.show') !== null, code: $('tripCode').textContent, fuel: tele.pump > 1000 || tele.v1 || tele.v2 || tele.ign }));
  T.check('E02 trip in demo: banner shown, fuel and IGN off', trip.banner && /E02/.test(trip.code) && !trip.fuel, trip);
  const a2 = await ast();
  T.check('assistant: trip advice (danger), no fuel advice', a2.key === 'TRIP' && /E02/.test(a2.badge), a2);
  await page.evaluate(() => sendCmd('pump 1200'));
  await sleep(300);
  T.check('fuel command while tripped -> TRIP_LATCHED refusal text', /TỪ CHỐI "pump".*chốt lỗi/.test(await lastToast(/TỪ CHỐI/)), await lastToast(/TỪ CHỐI/));
  await page.evaluate(() => stopStarter());
  await waitTele(() => tele.live === false, null, 15000);
  await sleep(400);
  await page.click('#tripAckBtn');
  await waitTele(() => tele.trip === 'NONE', null, 5000);
  await sleep(400);
  T.check('ACK after the engine stopped clears the trip banner', await page.evaluate(() => !document.querySelector('#tripBanner.show')));

  // DEMO CSV
  const dlP = page.waitForEvent('download', { timeout: 30000 });
  await page.evaluate(() => exportTelemetryCSV());
  const dl = await dlP;
  const csv = fs.readFileSync(await dl.path(), 'utf8');
  T.check('CSV in demo: DEMO_ file with the E02 trip, TRIP column and events', /^DEMO_ECU_Telemetry_/.test(dl.suggestedFilename()) && /,E02,/.test(csv) && /ERR:E02/.test(csv) && /REFUSED:NO_ROTATION/.test(csv) && /EV:ACK:E02/.test(csv),
    dl.suggestedFilename());

  await page.click('#simBtn');
  await sleep(400);
  const end = await page.evaluate(() => ({ fresh: tele.fresh, badge: $('assistantStateBadge').textContent, lim: ecuLimits.fromEcu }));
  T.check('demo stop: telemetry state and limits reset, assistant waits for data', !end.fresh && !end.lim && /CHỜ DỮ LIỆU/.test(end.badge), end);
  T.check('demo never asked for / opened a serial port', await page.evaluate(() => window.__requestPortCalls === 0 && window.__openOpts.length === 0 && window.__ecu.tx.length === 0));
  T.check('no page errors, no blocking dialogs', log.pageErrors.length === 0 && log.errors.length === 0 && log.dialogs.length === 0, log.pageErrors.concat(log.errors));
  await P.close();
});
