// Connect / reconnect / disconnect never put the auto-reset lines of the board into the reset state (DTR=0 / RTS=1),
// whatever order the browser applies DTR and RTS in; the last engine state is kept across link loss and reload;
// reconnecting while that state was not "stopped and cold" needs a second click; an EV:BOOT after a running / purging /
// hot state is shown as an abnormal reset with the cooling button and the trip that the reset erased.
const { openPage, connect, ecuSet, toasts, visible, sleep, Tester } = require('./lib');

const lineInfo = (page) => page.evaluate(() => ({
  seen: window.__resetSeen.filter(r => r.why !== 'open'), resets: window.__rom.resets.length,
  sig: window.__signals.map(s => Object.keys(s).sort().join('+')), sigT: window.__sigTimes.slice(), openAt: window.__openAt.slice(),
  lines: window.__lines.map(l => l.why + ':' + (l.dtr ? 1 : 0) + (l.rts ? 1 : 0)), last: window.__lines[window.__lines.length - 1]
}));
const connected = (page) => page.waitForFunction(() => window.__port.isOpen && typeof writer !== 'undefined' && writer && link.protoV2 && tele.fresh, null, { timeout: 6000 });
const boot = (page) => page.evaluate(() => ({
  shown: document.getElementById('bootBanner').classList.contains('show'),
  text: document.getElementById('bootText').textContent,
  cool: (() => { const b = document.getElementById('bootCoolBtn'); return getComputedStyle(b).display !== 'none'; })()
}));
const dismissBoot = (page) => page.evaluate(() => { const b = document.getElementById('bootDismissBtn'); if (document.getElementById('bootBanner').classList.contains('show')) b.click(); });

new Tester('s30').run(async (T) => {
  // ---- A. default port model: open asserts DTR+RTS, a two-member setSignals is applied DTR first (all platforms) ----
  {
    const P = await openPage({ ecu: { teleMs: 100 } });
    const { page } = P;
    await connect(page);
    await sleep(600);
    let r = await lineInfo(page);
    T.check('connect: lines never in the reset state DTR=0/RTS=1', r.seen.length === 0, r.lines);
    T.check('connect: ECU not reset', r.resets === 0, r.resets);
    T.check('connect: one member per setSignals call, RTS released first, then DTR', JSON.stringify(r.sig) === JSON.stringify(['requestToSend', 'dataTerminalReady']), r.sig);
    T.check('connect: first setSignals about 200 ms after open (boot-mode sampling of a driver reset is over)', r.sigT[0] - r.openAt[0] >= 190, Math.round(r.sigT[0] - r.openAt[0]));
    T.check('connect: both lines released while connected', r.last && !r.last.dtr && !r.last.rts, r.last);
    const firstTx = await page.evaluate(() => { const e = window.__ecu.tx[0]; return e ? { t: e.t, cmd: e.cmd } : null; });
    T.check('connect: getcfg / hb only after the signal sequence', firstTx && firstTx.t > r.sigT[1], { firstTx, sigT: r.sigT });

    // disconnect (engine stopped and cold: one click)
    await page.click('#disconnectBtn');
    await sleep(500);
    r = await lineInfo(page);
    T.check('disconnect: port closed, no reset state, ECU not reset', !(await page.evaluate(() => window.__port.isOpen)) && r.seen.length === 0 && r.resets === 0, r.lines);

    // reconnect with the Connect button (cold: one click)
    await page.click('#connectBtn');
    await connected(page);
    await sleep(400);
    r = await lineInfo(page);
    T.check('reconnect: one click, no reset state, ECU not reset, same order', r.seen.length === 0 && r.resets === 0 && r.sig.join() === 'requestToSend,dataTerminalReady,requestToSend,dataTerminalReady', { sig: r.sig, lines: r.lines });

    // USB lost, reconnect from the banner (cold: one click)
    await page.evaluate(() => window.__serialDisconnect());
    await sleep(500);
    await page.click('#linkLostReconnectBtn');
    await connected(page);
    await sleep(400);
    r = await lineInfo(page);
    T.check('banner reconnect after USB loss: no reset state, ECU not reset', r.seen.length === 0 && r.resets === 0 && r.sig.length === 6, { sig: r.sig, lines: r.lines });

    // E-STOP during the 200 ms settle time is written at once
    await page.click('#disconnectBtn');
    await sleep(400);
    const nOpen = (await lineInfo(page)).openAt.length;
    await page.click('#connectBtn');
    await page.waitForFunction((n) => window.__openAt.length > n, nOpen, { timeout: 3000 });
    await sleep(30);
    await page.keyboard.press('Space');
    await sleep(500);
    const es = await page.evaluate((n) => { const o = window.__openAt[n]; const e = window.__ecu.tx.find(x => x.t >= o && x.cmd === 'estop'); return { o, e: e ? e.t : null, sig: window.__sigTimes.filter(t => t >= o) }; }, nOpen);
    T.check('E-STOP pressed during the settle time is written before the signal sequence ends', es.e !== null && es.sig.length === 2 && es.e < es.sig[1], es);
    await P.close();
  }

  // ---- B. purge at 600 C with TRIP E04, USB lost; the driver of this PC resets the board when the port opens ----
  {
    const P = await openPage({ ecu: { teleMs: 100, ecuPersist: true, openReset: true } });
    const { page } = P;
    await page.click('#connectBtn');
    await connected(page);
    await sleep(1200);
    let b = await boot(page);
    T.check('cold engine, reset by the open itself: EV:BOOT is a normal start (no red banner)', !b.shown, b);
    await ecuSet(page, `ecu.st.pump = 1300; ecu.st.v1 = 1; ecu.st.v2 = 1; ecu.st.ign = 0; ecu.st.start = 1000; ecu.st.egt = 650; ecu.fields.RPM = 95000; ecu.fields.SIG = 'OK';`);
    await sleep(800);
    // over-temperature trip, cooling purge at 600 C, then the USB link is lost
    await ecuSet(page, `ecu.trip('E02', 'PEGT=820.0|EGT=650.0'); ecu.st.purge = 1; ecu.st.start = 1300; ecu.st.egt = 600; ecu.fields.RPM = 8000;`);
    await sleep(800);
    await page.evaluate(() => window.__serialDisconnect());
    await sleep(300);
    const kept = await page.evaluate(() => { try { return JSON.parse(sessionStorage.getItem('ecuLastState') || 'null'); } catch (e) { return 'ERR'; } });
    T.check('last state kept in sessionStorage with a time stamp', kept && kept.live === true && kept.purge === true && Math.abs(kept.egt - 600) < 1 && kept.trip === 'E02' && kept.at > 0, kept);
    const picks0 = await page.evaluate(() => window.__requestPortCalls);
    await page.click('#linkLostReconnectBtn');
    await sleep(300);
    const picks1 = await page.evaluate(() => window.__requestPortCalls);
    const ts = (await toasts(page)).join(' || ');
    T.check('reconnect after a running state: first click only warns (no port opened)', picks1 === picks0 && !(await page.evaluate(() => window.__port.isOpen)), { picks0, picks1 });
    T.check('warning text: may restart the ECU + last state', /KHỞI ĐỘNG LẠI ECU/.test(ts) && /Lần cuối:/.test(ts) && /Bấm lần nữa để kết nối/.test(ts), ts.slice(-400));
    T.check('no blocking dialog', (await page.evaluate(() => window.__dialogs.length)) === 0 && P.log.dialogs.length === 0);
    await page.click('#linkLostReconnectBtn');
    await connected(page);
    await sleep(1200);
    const rs = await page.evaluate(() => window.__rom.resets.length);
    T.check('second click connects (and this driver resets the board)', rs === 2, rs);
    b = await boot(page);
    T.check('EV:BOOT|RST=POWERON after a purge at 600 C: red banner', b.shown && /POWERON/.test(b.text), b);
    T.check('reboot erased trip + purge on the ECU (fake): telemetry TRIP=NONE PURGE=0', await page.evaluate(() => tele.trip === 'NONE' && !tele.purge));
    T.check('banner names the trip the reset erased ("trước khi reset: E02")', /trước khi reset: E02/.test(b.text), b.text);
    T.check('cooling button shown (EGT 600 C)', b.cool, b);
    const cons = await page.evaluate(() => consoleText('console'));
    T.check('abnormal boot written to the console', /KHỞI ĐỘNG LẠI \(RST=POWERON\)/.test(cons), cons.slice(-300));
    const csvTok = await page.evaluate(() => Array.from(sessionRing.ev.values()).concat(sessionRing.pendingEv).join(' '));
    T.check('session log has the abnormal-boot event', /BOOT:ABNORMAL/.test(csvTok), csvTok.slice(0, 300));
    const before = await page.evaluate(() => window.__ecu.tx.length);
    await page.click('#bootCoolBtn');
    await sleep(300);
    const sent = await page.evaluate((n) => window.__ecu.tx.slice(n).map(e => e.cmd), before);
    T.check('cooling button sends coolstop (only on click)', sent.includes('coolstop'), sent);
    await P.close();
  }

  // ---- C. boot classification while connected ----
  {
    const P = await openPage({ ecu: { teleMs: 100 } });
    const { page } = P;
    await connect(page);
    await sleep(500);
    const bootLine = (rst) => `EV:BOOT|RST=${rst}|VER=8.1|PROTO=2|BUILD=deadbeef`;
    // cold boot
    await ecuSet(page, `ecu.emit(arg)`, bootLine('POWERON'));
    await sleep(600);
    let b = await boot(page);
    T.check('cold POWERON boot: no red banner (info only)', !b.shown, b);
    // thermocouple unplugged at a bench power-on (EGT invalid, engine never live): stays quiet
    await ecuSet(page, `ecu.fields.EGT = 'ERR(OPEN)'; ecu.emit(arg)`, bootLine('POWERON'));
    await sleep(800);
    b = await boot(page);
    T.check('POWERON with the thermocouple unplugged and a cold stopped state: no red banner', !b.shown, b);
    await ecuSet(page, `delete ecu.fields.EGT;`);
    await sleep(400);
    // first telemetry after the boot shows a valid EGT above 100 C (kept state cold)
    await ecuSet(page, `ecu.st.egt = 150; ecu.emit(arg)`, bootLine('POWERON'));
    await sleep(600);
    b = await boot(page);
    T.check('POWERON followed by a valid EGT 150 C: red banner + cooling button', b.shown && b.cool, b);
    await dismissBoot(page);
    await ecuSet(page, `ecu.st.egt = 25;`);
    await sleep(400);
    // hot POWERON reboot of a running engine (kept LIVE=1), then telemetry from the rebooted ECU
    await ecuSet(page, `ecu.st.start = 1200; ecu.st.v1 = 1; ecu.st.pump = 1200; ecu.st.egt = 480;`);
    await sleep(500);
    await ecuSet(page, `ecu.st.start = 1000; ecu.st.v1 = 0; ecu.st.pump = 1000; ecu.st.egt = 470; ecu.emit(arg)`, bootLine('POWERON'));
    await sleep(600);
    b = await boot(page);
    T.check('POWERON while the engine was running: red banner + cooling button', b.shown && b.cool && /POWERON/.test(b.text), b);
    await dismissBoot(page);
    // running state with EGT invalid -> invalid counts together with the running state
    await ecuSet(page, `ecu.st.egt = 25; ecu.st.start = 1200; ecu.fields.EGT = 'ERR(OPEN)';`);
    await sleep(500);
    await ecuSet(page, `ecu.st.start = 1000; ecu.emit(arg)`, bootLine('POWERON'));
    await sleep(600);
    b = await boot(page);
    T.check('POWERON after a running state with EGT invalid: red banner + cooling button (EGT unknown)', b.shown && b.cool, b);
    await dismissBoot(page);
    await ecuSet(page, `delete ecu.fields.EGT;`);
    await sleep(500);
    // PANIC while cold: red banner as before
    await ecuSet(page, `ecu.emit(arg)`, bootLine('PANIC'));
    await sleep(400);
    b = await boot(page);
    T.check('PANIC reboot: red banner (unchanged)', b.shown && /PANIC/.test(b.text), b);
    await P.close();
  }

  // ---- D. a reload keeps the last state for the reconnect warning ----
  {
    const P = await openPage({ ecu: { teleMs: 100 } });
    const { page } = P;
    await connect(page);
    await ecuSet(page, `ecu.st.start = 1300; ecu.st.purge = 1; ecu.st.egt = 420;`);
    await sleep(700);
    await page.evaluate(() => window.__serialDisconnect());   // USB lost, then the operator reloads the page
    await sleep(300);
    await page.reload();
    await page.waitForFunction(() => document.readyState === 'complete');
    await sleep(500);
    await page.click('#connectBtn');
    await sleep(300);
    const picks = await page.evaluate(() => window.__requestPortCalls);
    const ts = (await toasts(page)).join(' || ');
    T.check('after a reload during a purge: Connect needs a second click', picks === 0 && /KHỞI ĐỘNG LẠI ECU/.test(ts), { picks, ts: ts.slice(0, 300) });
    await page.click('#connectBtn');
    await page.waitForFunction(() => window.__port.isOpen && typeof writer !== 'undefined' && writer, null, { timeout: 5000 });
    T.check('second click connects', true);
    // a running state with an old time stamp (> 15 min) is ignored
    await page.evaluate(() => window.__serialDisconnect());
    await sleep(300);
    await page.evaluate(() => sessionStorage.setItem('ecuLastState', JSON.stringify({ at: Date.now() - 16 * 60 * 1000, live: true, purge: true, egtOk: true, egt: 500,
      trip: 'NONE', pump: 1000, start: 1300, ign: false, v1: false, v2: false, liveSeen: true })));
    await page.reload();
    await page.waitForFunction(() => document.readyState === 'complete');
    await sleep(500);
    await page.click('#connectBtn');
    await page.waitForFunction(() => window.__port.isOpen && typeof writer !== 'undefined' && writer, null, { timeout: 5000 });
    T.check('state older than 15 min: Connect works with one click', (await page.evaluate(() => window.__requestPortCalls)) === 1);
    await P.close();
  }
});
