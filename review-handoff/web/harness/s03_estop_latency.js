// s03: E-stop latency while the operator drags both sliders (burst of throttled slider commands) over a slow link.
// Measures keydown/pointerdown -> the moment the estop frame starts being written to the port, and -> fully written.
const { openPage, connect, tx, Tester, sleep, isFuelCmd } = require('./lib');

const WRITE_DELAY = 15;   // ms per write on the fake port (slow USB-serial)

async function burstAndStop(page, how) {
  await page.evaluate(() => { window.__ecu.st.v1 = 1; window.__ecu.st.egt = 300; });
  await sleep(300);
  // Start a 600 ms burst: every 2 ms move both sliders (like a fast drag) and press ']' every 40 ms.
  await page.evaluate(() => {
    window.__burstStop = false;
    let i = 0;
    const step = () => {
      if (window.__burstStop || i > 300) return;
      i++;
      const p = document.getElementById('pumpSlider'); p.value = String(1100 + (i % 400)); p.dispatchEvent(new Event('input', { bubbles: true }));
      const s = document.getElementById('starterSlider'); s.value = String(1100 + (i % 300)); s.dispatchEvent(new Event('input', { bubbles: true }));
      if (i % 20 === 0) adjustDual(1);
      sendCmd('starter ' + (1100 + (i % 300)));   // un-coalesced commands: builds a real write backlog
      window.__RT.setTimeout(step, 2);
    };
    step();
  });
  await sleep(250);
  if (how === 'space') await page.keyboard.press('Space');
  else await page.mouse.click(...(await page.evaluate(() => { const r = document.getElementById('sbEstop').getBoundingClientRect(); return [r.left + r.width / 2, r.top + r.height / 2]; })));
  await sleep(350);
  await page.evaluate(() => { window.__burstStop = true; });
  await sleep(1400);
  const t = await tx(page);
  const ev = how === 'space'
    ? await page.evaluate(() => window.__keys.filter(k => k.code === 'Space').pop())
    : await page.evaluate(() => window.__pointers.filter(p => p.id === 'sbEstop').pop());
  const t0 = ev.t;
  const est = t.find(e => e.cmd === 'estop' && e.t >= t0 - 1);
  // page side: when the page handed the estop frame to writer.write(), and when its event task ended
  const call = await page.evaluate((t0) => (window.__wcalls.find(c => c.t >= t0 - 1 && /^estop#/.test(c.raw)) || {}).t, t0);
  const inflight = t.filter(e => e.t < t0 && e.tDone > t0 && e.cmd !== 'estop').pop();
  const late = (e) => (e && e.tDone && e.tDue) ? Math.max(0, e.tDone - e.tDue) : 0;
  // Fake-port timer lateness caused by machine load: the allowance is what the frames completed in the 400 ms BEFORE the
  // key already suffered (so any extra delay the page itself adds after the stop is not excused).
  const envLate = Math.max(0, ...t.filter(e => e.tDone && e.tDone < t0 && e.tDone > t0 - 400).map(late));
  const lateness = est ? Math.min(late(est) + late(inflight), 2 * envLate) : 0;
  const normalBefore = ev.q;
  const fuelAfter = t.filter(e => e.t > t0 && e.t < t0 + 1500 && isFuelCmd(e.cmd));
  const anyAfter = t.filter(e => e.t > t0 && e.t < t0 + 1500 && e.cmd !== 'estop' && e.cmd !== 'hb');
  const jumped = est ? t.filter(e => e.t > t0 && e.t < est.t).map(e => e.cmd) : ['(no estop)'];
  return { start: est ? est.t - t0 : null, done: est ? est.tDone - t0 : null, normalBefore, jumped, fuelAfter: fuelAfter.map(e => e.cmd), anyAfter: anyAfter.map(e => e.cmd),
    call: call !== undefined ? call - t0 : null, lateness, envLate,
    afterInflight: est ? est.t - (inflight ? inflight.tDone : t0) : null };
}

new Tester('s03').run(async (T) => {
  const P = await openPage({ ecu: { writeDelayMs: WRITE_DELAY } });
  const { page } = P;
  await connect(page);
  await sleep(500);
  const results = [];
  for (let k = 0; k < 4; k++) {
    const how = k % 2 ? 'click' : 'space';
    const r = await burstAndStop(page, how);
    results.push(r);
    T.check(`[${how} #${k}] write backlog at the moment of the stop: ${r.normalBefore} queued commands`, r.normalBefore >= 10, r.normalBefore);
    T.check(`[${how} #${k}] no frame was started between the key/click and the estop frame (estop jumps the backlog)`, r.jumped.length === 0, r.jumped);
    T.check(`[${how} #${k}] page called writer.write(estop) within 5 ms of the key/click`, r.call !== null && r.call <= 5, r.call !== null && r.call.toFixed(2));
    T.check(`[${how} #${k}] estop is the very next frame after the one in flight (<= 5 ms after it completed)`, r.afterInflight !== null && r.afterInflight <= 5, r.afterInflight !== null && r.afterInflight.toFixed(1));
    // Absolute times include the fake port's own timer lateness when the machine is loaded; that part is reported and
    // subtracted (the page-side checks above bound what the page itself does).
    const env = r.lateness > 1 ? ` (fake-port timer lateness ${r.lateness.toFixed(1)} ms subtracted; before the key ${r.envLate.toFixed(1)} ms)` : '';
    T.check(`[${how} #${k}] estop write started within one in-flight write (<= ${WRITE_DELAY + 12} ms)${env}`, r.start !== null && r.start - r.lateness <= WRITE_DELAY + 12, r.start && r.start.toFixed(1));
    T.check(`[${how} #${k}] estop fully on the wire within 2 writes (<= ${2 * WRITE_DELAY + 15} ms)${env}`, r.done !== null && r.done - r.lateness <= 2 * WRITE_DELAY + 15, r.done && r.done.toFixed(1));
    T.check(`[${how} #${k}] no fuel-direction command written within 1.5 s after the stop`, r.fuelAfter.length === 0, r.fuelAfter);
    T.check(`[${how} #${k}] queued/throttled slider commands were dropped (nothing but starter allowed after stop)`, r.anyAfter.every(c => /^starter /.test(c)), r.anyAfter.slice(0, 8));
    await sleep(600);
  }
  const worst = Math.max(...results.map(r => r.done || 1e9));
  const worstNet = Math.max(...results.map(r => (r.done || 1e9) - r.lateness));
  T.check('worst-case key/click -> estop fully written (minus fake-port timer lateness)', worstNet <= 2 * WRITE_DELAY + 15, worstNet.toFixed(1) + ' ms net, ' + worst.toFixed(1) + ' ms raw');
  T.check('worst-case key/click -> estop fully written, raw (generous ceiling for a loaded machine)', worst <= 120, worst.toFixed(1) + ' ms');
  const alarm = await page.evaluate(() => document.getElementById('estopAlarm').classList.contains('show'));
  T.check('ECU confirmed every stop: no "no confirmation" alarm', !alarm);
  T.check('no console errors', P.log.errors.length === 0 && P.log.pageErrors.length === 0, P.log.errors.concat(P.log.pageErrors));
  await P.close();
});
