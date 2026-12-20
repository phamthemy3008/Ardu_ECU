// s04: E-stop retries every 300 ms (max 5 retries) until EV:A03/EV:A04/echo; then a persistent in-page alarm.
const { openPage, connect, tx, Tester, sleep, visible, toasts } = require('./lib');

async function stopsAfter(page, t0, cmd = 'estop') { return (await tx(page)).filter(e => e.cmd === cmd && e.t >= t0 - 1); }
async function lastKeyT(page) { return page.evaluate(() => window.__keys[window.__keys.length - 1].t); }

new Tester('s04').run(async (T) => {
  // A: ECU never answers -> 1 + 5 retries, alarm, alarm persists, late answer clears it
  for (const variant of [{ name: 'foreground', ecu: {} }, { name: 'hidden tab, timers clamped to 1 s', ecu: { hidden: true, throttleMs: 1000 } }]) {
    const P = await openPage({ ecu: variant.ecu });
    const { page } = P;
    await connect(page);
    await page.evaluate(() => { window.__ecu.ignoreStop = true; });
    await page.keyboard.press('Space');
    const t0 = await lastKeyT(page);
    await sleep(2600);
    const s = await stopsAfter(page, t0);
    const gaps = s.slice(1).map((e, i) => Math.round(e.t - s[i].t));
    T.check(`[${variant.name}] no answer -> exactly 6 estop writes (1 + 5 retries)`, s.length === 6, s.length);
    T.check(`[${variant.name}] retries spaced ~300 ms (250..450)`, gaps.length === 5 && gaps.every(g => g >= 250 && g <= 450), gaps);
    const al = await page.evaluate(() => ({ show: document.getElementById('estopAlarm').classList.contains('show'), text: document.getElementById('estopAlarm').textContent }));
    T.check(`[${variant.name}] persistent alarm "KHÔNG NHẬN ĐƯỢC XÁC NHẬN DỪNG KHẨN CẤP" shown`, al.show && al.text.includes('KHÔNG NHẬN ĐƯỢC XÁC NHẬN DỪNG KHẨN CẤP'), al.text.slice(0, 160));
    const alarmAt = await page.evaluate(() => stopReq && stopReq.alarmed);
    T.check(`[${variant.name}] alarm raised by ~1.8 s after the key press`, alarmAt === true);
    await sleep(4000);
    T.check(`[${variant.name}] alarm still visible 4 s later (no auto-hide)`, await visible(page, '#estopAlarm'));
    T.check(`[${variant.name}] no more estop writes after giving up`, (await stopsAfter(page, t0)).length === 6);
    await page.evaluate(() => window.__ecu.emit('EV:A04'));
    await sleep(300);
    T.check(`[${variant.name}] late confirmation clears the alarm`, !(await visible(page, '#estopAlarm')));
    T.check(`[${variant.name}] late confirmation tells the operator`, (await toasts(page)).some(t => t.includes('muộn')));
    T.check(`[${variant.name}] no console errors`, P.log.errors.length === 0 && P.log.pageErrors.length === 0, P.log.errors.concat(P.log.pageErrors));
    await P.close();
  }

  // B: ECU answers on the 2nd write -> exactly 2 writes, no alarm
  {
    const P = await openPage({});
    const { page } = P;
    await connect(page);
    await page.evaluate(() => { window.__ecu.confirmAfter = window.__ecu.stopCount + 2; });
    await page.keyboard.press('Space');
    const t0 = await lastKeyT(page);
    await sleep(2400);
    const s = await stopsAfter(page, t0);
    T.check('answer on 2nd write -> 2 writes only', s.length === 2, s.length);
    T.check('answer on 2nd write -> no alarm', !(await visible(page, '#estopAlarm')));

    // C: confirmation by EV:A04 only (no echo line)
    await page.evaluate(() => { window.__ecu.echoStop = false; window.__ecu.confirmAfter = 0; });
    await page.keyboard.press('Space');
    const t1 = await lastKeyT(page);
    await sleep(1200);
    T.check('EV:A04 alone confirms (1 write)', (await stopsAfter(page, t1)).length === 1);
    T.check('EV:A04 shown with the exact A7 text', (await toasts(page)).some(t => t.includes('Đã dừng — máy nguội, không cần thổi làm mát')));

    // D: confirmation by echo only (ECU answers echo but no EV)
    await page.evaluate(() => { window.__ecu.echoStop = true; window.__ecu.ignoreStop = true; });
    await page.keyboard.press('Space');
    const t2 = await lastKeyT(page);
    await sleep(80);
    await page.evaluate(() => window.__ecu.emit('-> [RX OK]: estop'));
    await sleep(1000);
    T.check('"-> [RX OK]: estop" alone confirms (no retry)', (await stopsAfter(page, t2)).length === 1);
    // A different command echo must NOT count as confirmation
    await page.keyboard.press('Space');
    const t3 = await lastKeyT(page);
    await sleep(60);
    await page.evaluate(() => { window.__ecu.emit('-> [RX OK]: hb estop'); window.__ecu.emit('INFO EV:A04 inside text'); });
    await sleep(800);
    T.check('echo of another command / "EV:A04" not at line start do not confirm', (await stopsAfter(page, t3)).length >= 3);
    await sleep(1500);

    // E: Shift+Space = ALL-OFF, confirmed by EV:A05
    await page.evaluate(() => { window.__ecu.ignoreStop = false; window.__estopAlarmDismiss = document.getElementById('estopAlarm').classList.remove('show'); });
    await page.keyboard.press('Shift+Space');
    const t4 = await lastKeyT(page);
    await sleep(800);
    const a = await stopsAfter(page, t4, 'alloff');
    T.check('Shift+Space writes alloff once and EV:A05 confirms it', a.length === 1, a.length);
    // Space within 2 s after ALL-OFF re-sends alloff (does not restart the starter with estop)
    await page.keyboard.press('Space');
    const t5 = await lastKeyT(page);
    await sleep(400);
    const after = (await tx(page)).filter(e => e.t >= t5 - 1 && (e.cmd === 'estop' || e.cmd === 'alloff')).map(e => e.cmd);
    T.check('Space < 2 s after ALL-OFF sends alloff again, not estop', after[0] === 'alloff' && !after.includes('estop'), after);
    // Typed alias "off" (firmware: same as alloff) goes through the stop lane, is confirmed by EV:A05, arms the hold
    await sleep(2200);
    const t6 = await page.evaluate(() => performance.now());
    await page.evaluate(() => { sendCmd('off'); sendCmd('pump 1300'); });
    await sleep(800);
    const offs = (await tx(page)).filter(e => e.t >= t6);
    T.check('"off" alias: one write, confirmed (no retry), fuel held', offs.filter(e => e.cmd === 'off').length === 1 && !offs.some(e => e.cmd === 'pump 1300') && !(await visible(page, '#estopAlarm')), offs.map(e => e.cmd));
    T.check('no console errors', P.log.errors.length === 0 && P.log.pageErrors.length === 0, P.log.errors.concat(P.log.pageErrors));
    await P.close();
  }

  // F: never connected -> no alarm, clear warning; connected then USB lost -> alarm immediately
  {
    const P = await openPage({});
    const { page } = P;
    await page.keyboard.press('Space');
    await sleep(300);
    T.check('never connected: Space shows "CHƯA KẾT NỐI" warning', (await toasts(page)).some(t => t.includes('CHƯA KẾT NỐI ECU')));
    await connect(page);
    await page.evaluate(() => window.__serialDisconnect());
    await sleep(300);
    await page.keyboard.press('Space');
    await sleep(200);
    const al = await page.evaluate(() => ({ show: document.getElementById('estopAlarm').classList.contains('show'), text: document.getElementById('estopAlarmDetail').textContent }));
    T.check('USB lost: Space raises the alarm at once (stop could not be sent)', al.show && al.text.includes('không có kết nối USB'), al);
    await P.close();
  }
});
