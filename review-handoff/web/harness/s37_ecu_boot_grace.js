// s37: ECU start-up after connect. The firmware is silent for about 4.4 s after a reset (setupDelay(400) +
// setupDelay(4000)) before "ECU Manual V1 booted", "Boot EGT=", EV:BOOT and the first telemetry; before that only the
// ROM lines (ets / rst:0x..) and the NVS / SD lines of setup(). Fake option bootMs: 4400 = that real start-up.
// Start-up lines for the page: ROM lines, "NVS: ...", "ECU Manual V1 booted", "Boot EGT=" (the "SD:" / "SD LOG:" lines
// are also printed by a running ECU: set sdlog on, savecfg, loadcfg).
//  1. board that resets on open, cold: while only start-up lines have arrived the page shows the neutral
//     "ECU ĐANG KHỞI ĐỘNG" state - no link-lost banner, no reconnect button; EV:BOOT handled as before (toast, hb,
//     telemetry), the starting state ends;
//  2. same after a running hot engine (kept state): the starting text names the last state at once (may be hot), the
//     red abnormal-boot banner with the cooling button follows at EV:BOOT;
//  3. start-up lines but no telemetry / EV:BOOT for 7 s -> link-lost banner with the reconnect button; Space during the
//     start-up still writes estop at once;
//  4. silence without start-up lines (only lines a running ECU also prints: SD mount / SD logger, "NVS: Saved ..." of
//     savecfg / set, echo, unknown command) -> link-lost banner at the usual time (about 2 s), never the starting state;
//  5. EV:BOOT without telemetry after it: the starting state ends at EV:BOOT, link-lost banner at once;
//  6. start-up line, then telemetry without EV:BOOT: the starting state ends at the first telemetry, and when the
//     telemetry stops again the link-lost banner comes at the usual time;
//  7. ECU that keeps restarting (ROM lines about every 1.5 s, never EV:BOOT, never telemetry): the link-lost banner comes
//     about 7 s after the FIRST start-up line (later lines do not extend the starting state);
//  8. link-lost banner already shown (silence longer than the link time-out), then start-up lines: the link-lost banner
//     is hidden and the starting state shown.
const { openPage, ecuSet, toasts, visible, sleep, Tester } = require('./lib');

const ui = (page) => page.evaluate(() => {
  const vis = (id) => { const e = document.getElementById(id); if (!e) return false; const r = e.getBoundingClientRect(); return getComputedStyle(e).display !== 'none' && r.width > 0 && r.height > 0; };
  return { t: performance.now(), linkLost: vis('disconnectOverlay'), reconnectBtn: vis('linkLostReconnectBtn'), booting: vis('bootingBanner'),
    bootText: (document.getElementById('bootingText') || {}).textContent || '', bootCls: (document.getElementById('bootingBanner') || {}).className || '',
    abnormal: vis('bootBanner'), coolBtn: vis('bootCoolBtn'), fresh: tele.fresh };
});
// samples every 200 ms for `ms`, times relative to t0 (page clock)
async function sampleFor(page, t0, ms) {
  const out = [];
  const end = Date.now() + ms;
  while (Date.now() < end) { const u = await ui(page); u.ms = Math.round(u.t - t0); out.push(u); await sleep(200); }
  return out;
}
const pageNow = (page) => page.evaluate(() => performance.now());
const rxAt = (page, re) => page.evaluate((src) => { const r = new RegExp(src); const e = window.__ecu.rx.find(x => r.test(x.line)); return e ? e.t : null; }, re.source);
const NOT_SAFE_WORDS = /an toàn|nguội|đã dừng|cold|safe/i;

new Tester('s37').run(async (T) => {
  // ---------------- 1 + 2: board resets on open, real start-up time ----------------
  {
    const P = await openPage({ ecu: { openReset: true, bootMs: 4400, teleMs: 300 } });
    const { page, log } = P;
    let t0 = await pageNow(page);
    await page.click('#connectBtn');
    let s = await sampleFor(page, t0, 5600);
    const bootAt = (await rxAt(page, /^EV:BOOT\|/)) - t0;
    const during = s.filter(x => x.ms < bootAt);
    T.check('cold: the board reset on open and booted after ~4.4 s (fake bootMs)', (await page.evaluate(() => window.__rom.resets.length)) >= 1 && bootAt > 4000 && bootAt < 5200, Math.round(bootAt));
    T.check('cold: no link-lost banner and no reconnect button while the ECU starts', during.length >= 15 && !during.some(x => x.linkLost || x.reconnectBtn), during.filter(x => x.linkLost).map(x => x.ms));
    const shown = during.filter(x => x.ms >= 1000);
    T.check('cold: neutral starting state from 1 s after connect until EV:BOOT ("ECU ĐANG KHỞI ĐỘNG (khoảng 5 s)")',
      shown.length >= 10 && shown.every(x => x.booting && /^⏳ ECU ĐANG KHỞI ĐỘNG \(khoảng 5 s\)/.test(x.bootText) && /banner-info/.test(x.bootCls)), shown.map(x => x.ms + ':' + x.booting));
    T.check('cold: the starting text never claims safe / cold / stopped', !during.some(x => NOT_SAFE_WORDS.test(x.bootText)), during.map(x => x.bootText).find(t => NOT_SAFE_WORDS.test(t)));
    const after = s.filter(x => x.ms > bootAt + 300);
    T.check('cold: after EV:BOOT the starting state ends, telemetry fresh, no link-lost banner, no abnormal-boot banner',
      after.length >= 2 && after.every(x => !x.booting && !x.linkLost && x.fresh && !x.abnormal), after.map(x => ({ ms: x.ms, b: x.booting, l: x.linkLost, f: x.fresh, a: x.abnormal })));
    T.check('cold: EV:BOOT handled as before (toast "ECU vừa khởi động (RST=POWERON, VER=8.0)")', (await toasts(page)).some(t => /ECU vừa khởi động \(RST=POWERON, VER=8\.0\)/.test(t)), await toasts(page));
    const hb = await page.evaluate(() => window.__ecu.tx.filter(e => e.cmd === 'hb').map(e => e.t));
    T.check('cold: heartbeat starts after EV:BOOT (PROTO=2), as before', hb.length >= 1 && hb[0] - t0 > bootAt, hb.slice(0, 2).map(x => Math.round(x - t0)));

    // engine running hot, USB lost, reconnect (2 clicks: last state running) -> the board resets again
    await ecuSet(page, `ecu.st.start = 1300; ecu.st.v1 = 1; ecu.st.pump = 1300; ecu.st.ign = 1; ecu.st.egt = 600; ecu.fields.RPM = 60000;`);
    await sleep(1200);
    await page.evaluate(() => window.__serialDisconnect());
    await sleep(1200);
    await page.click('#connectBtn');
    await sleep(300);
    T.check('hot: the first Connect click only warns (last state running)', !(await page.evaluate(() => window.__port.isOpen)) && (await toasts(page)).some(t => /Kết nối lại có thể KHỞI ĐỘNG LẠI ECU/.test(t)));
    await ecuSet(page, `delete ecu.fields.RPM;`);
    t0 = await pageNow(page);
    const nBoot = await page.evaluate(() => window.__ecu.rx.filter(e => /^EV:BOOT\|/.test(e.line)).length);
    await page.click('#connectBtn');
    s = await sampleFor(page, t0, 5600);
    const boot2 = await page.evaluate((n) => { const b = window.__ecu.rx.filter(e => /^EV:BOOT\|/.test(e.line)); return b.length > n ? b[n].t : null; }, nBoot);
    const bootAt2 = boot2 - t0;
    const during2 = s.filter(x => x.ms < bootAt2);
    const shown2 = during2.filter(x => x.ms >= 1000);
    T.check('hot: no link-lost banner and no reconnect button while the ECU starts', boot2 && during2.length >= 15 && !during2.some(x => x.linkLost || x.reconnectBtn), { bootAt2, lost: during2.filter(x => x.linkLost).map(x => x.ms) });
    T.check('hot: the starting text names the kept state at once (running, EGT 600 °C, may be hot) as a warning',
      shown2.length >= 10 && shown2.every(x => x.booting && /ECU ĐANG KHỞI ĐỘNG/.test(x.bootText) && /Trạng thái cuối trước khi reset: động cơ ĐANG HOẠT ĐỘNG \(LIVE=1\), EGT 600 °C/.test(x.bootText) &&
        /CÓ THỂ CÒN NÓNG/.test(x.bootText) && /banner-warn/.test(x.bootCls)), shown2.slice(0, 1).map(x => ({ t: x.bootText, c: x.bootCls })));
    T.check('hot: no abnormal-boot banner before EV:BOOT', !during2.some(x => x.abnormal));
    const after2 = s.filter(x => x.ms > bootAt2 + 300);
    T.check('hot: at EV:BOOT the red abnormal-boot banner with the cooling button, starting state gone',
      after2.length >= 2 && after2.every(x => x.abnormal && x.coolBtn && !x.booting && !x.linkLost), after2.map(x => ({ ms: x.ms, a: x.abnormal, c: x.coolBtn, b: x.booting })));
    T.check('no page errors, no dialogs (1 + 2)', log.pageErrors.length === 0 && log.errors.length === 0 && log.dialogs.length === 0, log.pageErrors.concat(log.errors));
    await P.close();
  }

  // ---------------- 3: start-up lines, then nothing for 7 s ----------------
  {
    const P = await openPage({ ecu: { openReset: true, bootMs: 60000, teleMs: 300 } });
    const { page } = P;
    const t0 = await pageNow(page);
    await page.click('#connectBtn');
    await sleep(2000);
    await page.keyboard.press('Space');
    await sleep(100);
    const st = await page.evaluate(() => ({ key: window.__keys.filter(k => k.code === 'Space').pop(), w: window.__wcalls.filter(w => /^estop/.test(w.raw)) }));
    T.check('Space during the start-up: estop written at once (< 50 ms)', st.key && st.w.length >= 1 && st.w[0].t - st.key.t < 50, st.key && st.w.length && Math.round(st.w[0].t - st.key.t));
    const s = await sampleFor(page, t0, 8600);
    const firstLine = (await page.evaluate(() => link.bootLineAt || window.__openAt[0] + 250)) - t0;
    const before = s.filter(x => x.ms < firstLine + 6800), late = s.filter(x => x.ms > firstLine + 7400);
    T.check('no telemetry: starting state up to 7 s after the first start-up line, no link-lost banner meanwhile',
      before.length >= 20 && before.filter(x => x.ms > 2500).every(x => x.booting && !x.linkLost && !x.reconnectBtn), { firstLine: Math.round(firstLine), lost: before.filter(x => x.linkLost).map(x => x.ms) });
    T.check('no telemetry 7 s after the first start-up line: link-lost banner with "🔌 Ngắt rồi kết nối lại", starting state gone',
      late.length >= 2 && late.every(x => x.linkLost && x.reconnectBtn && !x.booting) && (await page.textContent('#linkLostReconnectBtn')) === '🔌 Ngắt rồi kết nối lại' &&
      /chưa nhận được telemetry nào sau khi kết nối/.test(await page.textContent('#linkLostDetail')), late.map(x => ({ ms: x.ms, l: x.linkLost, b: x.booting })));
    T.check('the unanswered estop raises the stop alarm as before (ECU silent while starting)', await visible(page, '#estopAlarm'));
    await P.close();
  }

  // ---------------- 4: silence without start-up lines ----------------
  {
    const P = await openPage({ ecu: { teleMs: 300 } });
    const { page } = P;
    await ecuSet(page, 'ecu.telemetry = false;');
    const t0 = await pageNow(page);
    await page.click('#connectBtn');
    await sleep(500);
    await page.evaluate(() => ['-> [RX OK]: set sdlog on', 'SD: Mounted OK.', 'SD LOG: OK (Async Core 0) file=/ECU001.CSV', 'SD: no card inserted.',
      'SD LOG: card not available. ECU continues without SD logging.', 'NVS: Saved safety & setup config to ESP32 Flash NVS.', 'Unknown command. Type help'].forEach(l => window.__ecu.emit(l)));
    const s = await sampleFor(page, t0, 2700);
    const early = s.filter(x => x.ms < 1900), late = s.filter(x => x.ms > 2800);
    T.check('silence without start-up lines: never the starting state', !s.some(x => x.booting));
    T.check('silence without start-up lines: link-lost banner at the usual time (not before 1.9 s, shown after 2.8 s, "ECU có thể VẪN ĐANG CHẠY")',
      !early.some(x => x.linkLost) && late.length >= 1 && late.every(x => x.linkLost && x.reconnectBtn) && /ECU có thể VẪN ĐANG CHẠY/.test(await page.textContent('#linkLostDetail')),
      s.map(x => x.ms + ':' + (x.linkLost ? 'L' : '-')).join(' '));
    await P.close();
  }

  // ---------------- 5: EV:BOOT arrives but no telemetry follows ----------------
  {
    const P = await openPage({ ecu: { openReset: true, bootMs: 3000, teleMs: 300 } });
    const { page } = P;
    await ecuSet(page, 'ecu.telemetry = false;');
    const t0 = await pageNow(page);
    await page.click('#connectBtn');
    const s = await sampleFor(page, t0, 5000);
    const bootAt = (await rxAt(page, /^EV:BOOT\|/)) - t0;
    const before = s.filter(x => x.ms > 1500 && x.ms < bootAt - 100), after = s.filter(x => x.ms > bootAt + 500);
    T.check('EV:BOOT without telemetry: starting state until EV:BOOT, then at once the link-lost banner (not 7 s after the first line)',
      bootAt > 2500 && before.length >= 3 && before.every(x => x.booting && !x.linkLost) && after.length >= 3 && after.every(x => x.linkLost && x.reconnectBtn && !x.booting),
      { bootAt: Math.round(bootAt), seq: s.map(x => x.ms + ':' + (x.booting ? 'B' : '') + (x.linkLost ? 'L' : '')).join(' ') });
    await P.close();
  }

  // ---------------- 6: start-up line, then telemetry without an EV:BOOT line (line lost) ----------------
  {
    const P = await openPage({ ecu: { teleMs: 300 } });
    const { page } = P;
    await ecuSet(page, 'ecu.telemetry = false;');
    const t0 = await pageNow(page);
    await page.click('#connectBtn');
    await sleep(500);
    await page.evaluate(() => window.__ecu.emit('NVS: No saved config found in flash NVS.'));
    await sleep(1000);
    const b1 = await ui(page);
    await ecuSet(page, 'ecu.telemetry = true;');
    await sleep(900);
    const b2 = await ui(page);
    await ecuSet(page, 'ecu.telemetry = false;');
    const s = await sampleFor(page, t0, 3000);
    const tStop = s[0].ms;
    const late = s.filter(x => x.ms > tStop + 2600);
    T.check('start-up line then telemetry without EV:BOOT: starting state ends at the first telemetry', b1.booting && !b2.booting && b2.fresh && !b2.linkLost, { b1: b1.booting, b2 });
    T.check('telemetry stops again (< 7 s after the start-up line): link-lost banner at the usual time, no starting state',
      late.length >= 1 && late.every(x => x.linkLost && !x.booting) && !s.some(x => x.booting), s.map(x => x.ms + ':' + (x.booting ? 'B' : '') + (x.linkLost ? 'L' : '')).join(' '));
    await P.close();
  }

  // ---------------- 7: boot loop (ROM lines every 1.5 s, never EV:BOOT, never telemetry) ----------------
  {
    const P = await openPage({ ecu: { teleMs: 300 } });
    const { page } = P;
    await ecuSet(page, 'ecu.telemetry = false;');
    const t0 = await pageNow(page);
    await page.click('#connectBtn');
    await page.waitForFunction(() => window.__port && window.__port.isOpen);
    const seq = [];
    let bootSeen = false, lostAt = null;
    for (let i = 0; i < 44; i++) {
      if (i % 6 === 0) await page.evaluate(() => { window.__ecu.emit('ets Jun  8 2016 00:22:57'); window.__ecu.emit('rst:0xf (BROWNOUT_RESET),boot:0x13 (SPI_FAST_FLASH_BOOT)'); });
      await sleep(250);
      const u = await ui(page);
      u.ms = Math.round(u.t - t0);
      seq.push(u.ms + ':' + (u.booting ? 'B' : '') + (u.linkLost ? 'L' : ''));
      if (u.booting) bootSeen = true;
      if (u.linkLost && lostAt === null) lostAt = u.ms;
    }
    const firstLine = (await page.evaluate(() => link.bootLineAt)) - t0;
    const fin = await ui(page);
    T.check('boot loop: starting state shown, then the link-lost banner about 7 s after the FIRST start-up line (6.8-8.2 s), starting state gone',
      bootSeen && firstLine > 0 && lostAt !== null && lostAt - firstLine >= 6800 && lostAt - firstLine < 8200 && fin.linkLost && fin.reconnectBtn && !fin.booting,
      { firstLine: Math.round(firstLine), lostAt, seq: seq.join(' ') });
    await P.close();
  }

  // ---------------- 8: link-lost banner up, then start-up lines ----------------
  {
    const P = await openPage({ ecu: { teleMs: 300 } });
    const { page } = P;
    await ecuSet(page, 'ecu.telemetry = false;');
    await page.click('#connectBtn');
    await sleep(3000);
    const b0 = await ui(page);
    await page.evaluate(() => { window.__ecu.emit('ets Jun  8 2016 00:22:57'); window.__ecu.emit('rst:0x1 (POWERON_RESET),boot:0x13 (SPI_FAST_FLASH_BOOT)'); });
    await sleep(800);
    const b1 = await ui(page);
    T.check('link-lost banner shown (silence > link time-out), then start-up lines: link-lost banner hidden, starting state shown',
      b0.linkLost && !b0.booting && !b1.linkLost && !b1.reconnectBtn && b1.booting && /^⏳ ECU ĐANG KHỞI ĐỘNG/.test(b1.bootText), { b0: { l: b0.linkLost, b: b0.booting }, b1: { l: b1.linkLost, b: b1.booting, t: b1.bootText.slice(0, 40) } });
    await P.close();
  }
});
