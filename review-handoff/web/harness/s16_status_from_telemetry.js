// s16: IGN/V1/V2 dots and sliders follow telemetry only (never the command the page sent); an unexecuted toggle is
// reported; E-stop does not fake slider/dot state.
const { openPage, connect, tx, Tester, sleep, toasts } = require('./lib');

const dots = (page) => page.evaluate(() => ['dotIgn', 'dotV1', 'dotV2'].map(id => ({ id, on: document.getElementById(id).classList.contains('active'), pend: document.getElementById(id).classList.contains('pending') })));

new Tester('s16').run(async (T) => {
  const P = await openPage({});
  const { page } = P;
  await connect(page);
  await page.evaluate(() => { window.__ecu.st.start = 1300; });   // spinning, so ign is accepted by real firmware rules
  await sleep(400);
  // ECU accepts but does not execute 'ign on'
  await page.evaluate(() => { window.__ecu.ignoreIgn = true; toggleCmd('ign'); });
  await sleep(150);
  let d = await dots(page);
  T.check('toggle sent -> dot shows "pending", not ON', !d[0].on && d[0].pend, d[0]);
  await sleep(2300);
  d = await dots(page);
  T.check('ECU did not execute -> dot stays OFF, pending cleared', !d[0].on && !d[0].pend, d[0]);
  T.check('operator told the ECU did not execute it', (await toasts(page)).some(t => t.includes('ECU chưa thực hiện lệnh "ign on"')));
  // ECU executes -> dot ON only after telemetry
  await page.evaluate(() => { window.__ecu.ignoreIgn = false; toggleCmd('ign'); });
  await sleep(400);
  d = await dots(page);
  T.check('ECU executed -> dot ON from telemetry', d[0].on && !d[0].pend, d[0]);
  // next toggle uses telemetry state (ign is ON) -> sends ign off
  await page.evaluate(() => toggleCmd('ign'));
  await sleep(300);
  T.check('toggle direction comes from telemetry (sends ign off)', (await tx(page)).map(e => e.cmd).filter(c => /^ign /.test(c)).slice(-1)[0] === 'ign off');
  // Valve opened by ECU (e.g. other client) -> dot follows
  await page.evaluate(() => { window.__ecu.st.v2 = 1; });
  await sleep(300);
  d = await dots(page);
  T.check('V2 opened by the ECU -> dot ON without any command', d[2].on);
  // E-stop: dots/sliders only change when the ECU reports it
  await page.evaluate(() => { window.__ecu.ignoreStop = true; });
  await page.keyboard.press('Space');
  await sleep(250);
  d = await dots(page);
  T.check('unconfirmed E-stop: V2 dot still ON (ECU has not reported it off)', d[2].on);
  await page.evaluate(() => { window.__ecu.ignoreStop = false; window.__ecu.emit('EV:A03|START=1300'); Object.assign(window.__ecu.st, { v2: 0, pump: 1000, ign: 0 }); });
  await sleep(400);
  d = await dots(page);
  T.check('after the ECU reports the stop, dots follow telemetry (OFF)', !d[0].on && !d[1].on && !d[2].on, d);
  const sl = await page.evaluate(() => document.getElementById('starterSlider').value);
  T.check('starter slider resyncs to the telemetry value (1300) after the stop', sl === '1300', sl);
  T.check('no console errors', P.log.errors.length === 0 && P.log.pageErrors.length === 0, P.log.errors.concat(P.log.pageErrors));
  await P.close();
});
