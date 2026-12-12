// (1) The page's own command sequences never trigger the firmware's serial gate (fake ECU with the firmware's numbers:
// 4096-byte TX ring, RX_EXEC_RESERVE 1536 bytes, 28-byte ring item per write, a confirmation line per command): boot + getcfg, threshold send (3 setters + getcfg), SD save
// (4 setters + savecfg), both sliders at the maximum rate, telemetry running -> no ERR:REFUSED|BUSY, no EV:RX_BUSY.
// Negative control: a burst written past the page's queue -> ERR:REFUSED|BUSY text, EV:RX_BUSY warning + console line,
// STOP still executed. ERR:REFUSED|OTA_BUSY text.
// (2) Hot-engine warning: ALL-OFF / button hold (EV:A05) / "Tắt Bơm" on a hot engine leave PURGE=0 -> persistent
// "Máy còn nóng, chưa thổi nguội" with the cooling button (coolstop only on click), toasts mention it, gone when a purge
// runs or EGT < 80 C; EGT invalid after a live phase also counts; cold stop -> nothing. Hot engine: USB flash, OTA
// confirm and SD config import need a second click with the reason.
const { openPage, connect, ecuSet, toasts, visible, sleep, Tester } = require('./lib');

const rxLines = (page) => page.evaluate(() => window.__ecu.rx.map(e => e.line));
const clearToasts = (page) => page.evaluate(() => { document.getElementById('toastContainer').textContent = ''; });
const hot = (page) => page.evaluate(() => ({ shown: document.getElementById('hotBanner').classList.contains('show'), text: document.getElementById('hotText').textContent }));

new Tester('s31').run(async (T) => {
  // ---------------- (1) serial gate ----------------
  {
    const P = await openPage({ ecu: { teleMs: 500, txGate: { replyPad: 32 } } });
    const { page } = P;
    await connect(page);
    // ECU boot output while connected, then EV:BOOT (the page re-reads the config); a reboot starts with an empty TX ring
    await ecuSet(page, `ecu.gate.used = 0; ecu.gate.t = performance.now(); ['NVS: No saved config found in flash NVS.', 'SD: Mounted OK.', 'SD LOG: OK (Async Core 0) file=/ECU000.CSV',
      'ECU Manual V1 booted (Serial-only, fully manual) - VERSION 8.0', 'Boot EGT=25.0C | dEGT=0.0', 'EV:BOOT|RST=POWERON|VER=8.0|PROTO=2|BUILD=deadbeef'].forEach(l => ecu.emit(l));`);
    await sleep(800);
    // threshold send: 3 setters + getcfg
    await page.fill('#cfgPegtMax', '700'); await page.fill('#cfgEgtMax', '780'); await page.fill('#cfgMaxRpm', '150000');
    await page.click('button[onclick="saveAndSendSafetySettings()"]');
    await sleep(800);
    // SD save: 4 setters + savecfg
    await page.click('button[onclick="saveSdConfig()"]');
    await sleep(800);
    // both sliders at the maximum rate for 3 s (valve 1 open, so the page lets pump values through)
    await ecuSet(page, `ecu.st.v1 = 1;`);
    await sleep(300);
    await page.evaluate(async () => {
      const ps = document.getElementById('pumpSlider'), ss = document.getElementById('starterSlider');
      const t0 = performance.now();
      let i = 0;
      while (performance.now() - t0 < 3000) {
        i++;
        ss.value = String(1100 + (i % 50) * 2); ss.dispatchEvent(new Event('input', { bubbles: true }));
        ps.value = String(1050 + (i % 40) * 3); ps.dispatchEvent(new Event('input', { bubbles: true }));
        await new Promise(r => window.__RT.setTimeout(r, 4));
      }
    });
    await sleep(1500);
    const g = await page.evaluate(() => ({ busy: window.__ecu.gate.busy, maxUsed: Math.round(window.__ecu.gate.maxUsed), cmds: window.__ecu.tx.map(e => e.cmd) }));
    const rx = await rxLines(page);
    const n = (re) => g.cmds.filter(c => re.test(c)).length;
    T.check('the page sent the sequences (getcfg after boot, 3 setters, savecfg, slider commands)', n(/^getcfg$/) >= 3 && n(/^set (pegtmax|egtmax|maxrpm) /) === 3 && n(/^savecfg$/) === 1 && n(/^pump \d+$/) >= 10 && n(/^starter \d+$/) >= 10,
      { getcfg: n(/^getcfg$/), setters: n(/^set /), pump: n(/^pump \d+$/), starter: n(/^starter \d+$/) });
    T.check('no line dropped by the ECU gate: no ERR:REFUSED|BUSY, no EV:RX_BUSY', g.busy === 0 && !rx.some(l => /BUSY/.test(l)), { busy: g.busy, maxUsed: g.maxUsed });
    T.check('TX ring stays far below the reserve (max queued bytes < 1000 of 2560 allowed)', g.maxUsed < 1000, g.maxUsed);

    // negative control: burst past the page queue -> the gate drops lines (help ~1.2 kB + showcfg ~0.6 kB + help
    // ~1.2 kB of ring leave less than RX_EXEC_RESERVE free for the next line)
    await ecuSet(page, `ecu.st.pump = 1000; ecu.st.start = 1000; ecu.st.v1 = 0;`);
    await sleep(2500);
    await page.evaluate(() => writer.write(new TextEncoder().encode('help\nshowcfg\nhelp\ngetcfg\nstarter 1100\n')));
    await sleep(800);
    const rx2 = await rxLines(page);
    const busyLine = rx2.find(l => /^ERR:REFUSED\|BUSY\|/.test(l));
    const drop = rx2.find(l => /^EV:RX_BUSY\|DROPPED=/.test(l));
    T.check('fake gate works: first dropped line answered ERR:REFUSED|BUSY|getcfg, then EV:RX_BUSY|DROPPED=2', busyLine === 'ERR:REFUSED|BUSY|getcfg' && drop === 'EV:RX_BUSY|DROPPED=2', { busyLine, drop });
    const ts = (await toasts(page)).join(' || ');
    T.check('BUSY refusal text', /ECU TỪ CHỐI "getcfg": ECU đang bận gửi dữ liệu - lệnh CHƯA được thực hiện, gửi lại/.test(ts), ts.slice(-500));
    T.check('EV:RX_BUSY warning toast', /ECU đã bỏ qua 2 lệnh do cổng serial bận - kiểm tra lại trạng thái rồi gửi lại/.test(ts), ts.slice(-300));
    const cons = await page.evaluate(() => consoleText('console'));
    T.check('EV:RX_BUSY written to the console', /⚠️ ECU đã bỏ qua 2 lệnh do cổng serial bận/.test(cons));
    // a STOP in the middle of a busy episode is executed
    await page.evaluate(() => writer.write(new TextEncoder().encode('help\nshowcfg\nhelp\nvalve1 on\nestop\n')));
    await sleep(600);
    const rx3 = (await rxLines(page)).slice(rx2.length);
    T.check('STOP during a busy episode is executed (echo + EV:A04/A03)', rx3.includes('-> [RX OK]: estop') && rx3.some(l => /^EV:A0[34]/.test(l)) && !rx3.includes('-> [RX OK]: valve1 on'), rx3.filter(l => !/^HELP/.test(l)).slice(0, 8));
    await ecuSet(page, `ecu.emit('ERR:REFUSED|OTA_BUSY|pump')`);
    await sleep(300);
    T.check('OTA_BUSY refusal text', /ECU TỪ CHỐI "pump": ECU đang nhận firmware qua mạng \(ArduinoOTA\)/.test((await toasts(page)).join(' || ')));
    await P.close();
  }

  // ---------------- (2) hot-engine warning ----------------
  {
    const P = await openPage({ ecu: { teleMs: 100 } });
    const { page } = P;
    await connect(page);
    // running hot, then ALL-OFF (Shift+Space) -> no purge
    await ecuSet(page, `ecu.st.start = 1300; ecu.st.v1 = 1; ecu.st.pump = 1300; ecu.st.ign = 1; ecu.st.egt = 450;`);
    await sleep(500);
    let h = await hot(page);
    T.check('running engine: no hot-engine warning', !h.shown, h);
    await clearToasts(page);
    const t0 = 0;
    await page.keyboard.down('Shift'); await page.keyboard.press('Space'); await page.keyboard.up('Shift');
    await sleep(500);
    h = await hot(page);
    T.check('after ALL-OFF at 450 C (PURGE=0): "Máy còn nóng, chưa thổi nguội" shown', h.shown && /Máy còn nóng, chưa thổi nguội/.test(h.text) && /EGT 450 °C/.test(h.text), h);
    T.check('warning names the cooling button and is visible', /Thổi làm mát/.test(h.text) && await visible(page, '#hotCoolBtn'));
    const ts = (await toasts(page)).slice(t0).join(' || ');
    T.check('EV:A05 toast says no purge and mentions the hot engine', /ĐÃ TẮT TOÀN BỘ.*không thổi làm mát.*Máy còn nóng \(EGT 450 °C\)/.test(ts), ts);
    T.check('nothing sent by the page on its own after ALL-OFF', (await page.evaluate(() => window.__ecu.tx.map(e => e.cmd).filter(c => c !== 'hb' && c !== 'getcfg'))).join() === 'alloff');
    await sleep(1600);
    T.check('warning is persistent (still shown 2 s later)', (await hot(page)).shown);
    // the banner stack reserves its height: the header buttons stay reachable (not covered by the warning)
    const covered = await page.evaluate(() => { window.scrollTo(0, 0); return ['disconnectBtn', 'firmwareBtn', 'wifiConfigBtn', 'simBtn'].filter((id) => {
      const el = document.getElementById(id); const r = el.getBoundingClientRect(); if (!r.width) return false;
      const top = document.elementFromPoint(r.x + r.width / 2, r.y + r.height / 2); return !(top === el || el.contains(top)); }); });
    T.check('header buttons not covered by the warning banner', covered.length === 0, covered);
    // hot: USB flash / OTA confirm / SD config import need a second click with the reason
    await page.evaluate(() => { tele.live = false; });
    await clearToasts(page);
    const ac0 = 0;
    await page.evaluate(() => startWebSerialFlash());
    await sleep(200);
    let tf = (await toasts(page)).slice(ac0).join(' || ');
    const modal1 = await page.evaluate(() => document.getElementById('flashConfirmModal').style.display);
    T.check('USB flash while hot: first click only warns with the reason', /Máy còn nóng - nạp firmware sẽ khởi động lại ECU và không thể thổi nguội trong lúc nạp/.test(tf) && modal1 !== 'flex', { tf, modal1 });
    const sent0 = await page.evaluate(() => window.__ecu.tx.length);
    await page.evaluate(() => confirmOtaCmd());
    await sleep(200);
    tf = (await toasts(page)).join(' || ');
    let sent = await page.evaluate((n) => window.__ecu.tx.slice(n).map(e => e.cmd).filter(c => c !== 'hb'), sent0);
    T.check('OTA confirm while hot: first click only warns (nothing sent)', !sent.includes('ota confirm') && /Máy còn nóng - nạp firmware/.test(tf), sent);
    await page.evaluate(() => confirmOtaCmd());
    await sleep(300);
    sent = await page.evaluate((n) => window.__ecu.tx.slice(n).map(e => e.cmd).filter(c => c !== 'hb'), sent0);
    T.check('OTA confirm while hot: second click sends (the ECU decides)', sent.includes('ota confirm'), sent);
    await clearToasts(page);
    const ac1 = 0;
    await page.evaluate(() => loadSdConfig());
    await sleep(200);
    tf = (await toasts(page)).slice(ac1).join(' || ');
    T.check('SD config import while hot: the 2-click warning names the hot engine', /Máy còn nóng, chưa thổi nguội\. Tải cấu hình từ thẻ SD/.test(tf), tf);
    // cooling button -> coolstop only on click; the purge removes the warning
    const n0 = await page.evaluate(() => window.__ecu.tx.length);
    await page.click('#hotCoolBtn');
    await sleep(500);
    sent = await page.evaluate((n) => window.__ecu.tx.slice(n).map(e => e.cmd).filter(c => c !== 'hb'), n0);
    T.check('cooling button sends coolstop', sent[0] === 'coolstop', sent);
    h = await hot(page);
    T.check('purge running (PURGE=1): warning gone', !h.shown && await page.evaluate(() => tele.purge), h);
    // purge ends by COOL_TIMEOUT with EGT still 300 -> warning back; EGT 70 -> gone
    await ecuSet(page, `ecu.st.purge = 0; ecu.st.start = 1000; ecu.st.egt = 300; ecu.emit('EV:A06|COOL_TIMEOUT');`);
    await sleep(500);
    T.check('purge timed out at 300 C: warning back', (await hot(page)).shown);
    await ecuSet(page, `ecu.st.egt = 70;`);
    await sleep(400);
    T.check('EGT valid and below 80 C: warning gone', !(await hot(page)).shown);
    // "Tắt Bơm" on a hot engine -> EV:A01 mentions the hot engine, warning shown
    await ecuSet(page, `ecu.st.egt = 380; ecu.st.v1 = 1; ecu.st.pump = 1200;`);
    await sleep(1700);
    await clearToasts(page);
    const t2 = 0;
    await page.evaluate(() => stopPump());
    await sleep(500);
    const ta = (await toasts(page)).slice(t2).join(' || ');
    T.check('"Tắt Bơm" at 380 C: EV:A01 toast mentions the hot engine, warning shown', /Đã Tắt Bơm.*Máy còn nóng \(EGT 380 °C\)/.test(ta) && (await hot(page)).shown, ta);
    // EGT invalid after a live phase counts as hot; a cold stop shows nothing
    await ecuSet(page, `ecu.fields.EGT = 'ERR(OPEN)';`);
    await sleep(400);
    h = await hot(page);
    T.check('EGT invalid after the engine was live: warning (EGT unknown)', h.shown && /EGT không hợp lệ/.test(h.text), h);
    await P.close();
  }
  {
    const P = await openPage({ ecu: { teleMs: 100 } });
    const { page } = P;
    await connect(page);
    await ecuSet(page, `ecu.fields.EGT = 'ERR(OPEN)';`);
    await sleep(500);
    T.check('bench power-on, thermocouple unplugged, engine never live: no hot-engine warning', !(await hot(page)).shown);
    await ecuSet(page, `delete ecu.fields.EGT; ecu.st.start = 1200;`);
    await sleep(300);
    await page.keyboard.down('Shift'); await page.keyboard.press('Space'); await page.keyboard.up('Shift');
    await sleep(500);
    T.check('ALL-OFF on a cold engine (25 C): no hot-engine warning', !(await hot(page)).shown);
    await P.close();
  }
});
