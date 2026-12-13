// s32: control paths of the dashboard:
//  - link-protection display (LINK= / PROTO / CONFIG_DATA LINK_TO): promise "ECU tự dừng (E04)" only when fresh
//    telemetry has PROTO=2 and LINK=ARMED; chip warn/bad; LINK=OFF banner; time-based old-firmware notice; the
//    heartbeat never stops because of a damaged frame or missing PROTO;
//  - E-STOP shortly after ALL-OFF: only an explicit ALL-OFF opens the 2 s window (a converted press does not extend it);
//  - reload / back keys and mouse buttons 4/5 while the engine runs: blocked without a dialog, Space still stops;
//  - Space in a read-only text field = E-STOP; Space still types in real text fields;
//  - touch on the sticky stop buttons acts at touch start (tap / long hold), a scroll that starts elsewhere never stops;
//  - silent telemetry with the port open: banner text, "Ngắt rồi kết nối lại", heartbeat continues;
//  - dual-sync key ("]" / "["): start sequence raises only the starter, no success toast after a refusal;
//  - ACK during the purge explains why; EV:W07 rate limit + "RPM chưa xác minh" chip; E06 with a noisy RPM signal;
//    assistant rule for a NO_ROTATION refusal.
const { openPage, connect, tx, toasts, Tester, sleep, visible } = require('./lib');

const clearToasts = (page) => page.evaluate(() => { document.getElementById('toastContainer').textContent = ''; });
const chip = (page) => page.evaluate(() => { const c = document.getElementById('sbLink'); return { text: c.textContent, cls: c.className }; });
const run = (page, x) => page.evaluate((y) => { const s = window.__ecu.st; Object.assign(s, { start: 1300, v1: 1, pump: 1200, ign: 1, egt: 450 }, y || {}); }, x);
const now = (page) => page.evaluate(() => performance.now());
const cmdsSince = (page, t0, re) => page.evaluate(([t, src]) => { const r = new RegExp(src); return window.__ecu.tx.filter(e => e.t > t && r.test(e.cmd)).map(e => ({ cmd: e.cmd, t: e.t - t })); }, [t0, re.source]);
const consoleText = (page) => page.evaluate(() => document.getElementById('console').textContent);

// S32_ONLY=1,3 runs only the listed parts (default: all)
const only = (process.env.S32_ONLY || '').split(',').map(x => x.trim()).filter(Boolean);
const want = (n) => !only.length || only.includes(n);

new Tester('s32').run(async (T) => {
  /* ---------- 1. link protection display ---------- */
  if (want('1')) {
    const P = await openPage({ ecu: { teleMs: 300 } });
    const { page, log } = P;
    await connect(page);
    await page.waitForFunction(() => tele.fresh && tele.link === 'ARMED', null, { timeout: 5000 });
    await sleep(400);
    let c = await chip(page);
    T.check('LINK=ARMED: link chip ok "HB ARMED"', /HB ARMED/.test(c.text) && /\bok\b/.test(c.cls), c);
    T.check('LINK=ARMED: help line says the ECU stops by itself (E04)', /LINK=ARMED — ECU sẽ tự dừng \(E04\)/.test(await page.textContent('#helpLinkNow')));
    await run(page);
    await sleep(700);
    await clearToasts(page);
    await page.click('#disconnectBtn');
    await sleep(200);
    let ts = (await toasts(page)).filter(t => /Động cơ đang hoạt động/.test(t));
    T.check('LINK=ARMED + LIVE=1: disconnect warning promises the automatic E04 stop', ts.length === 1 && /E04/.test(ts[0]), ts);
    await page.evaluate(() => { delete confirmArm.disconnect; });

    // transient IDLE (ECU re-arms at the next hb) while LIVE=1: no lasting "ECU KHÔNG TỰ DỪNG"
    await page.evaluate(() => { const e = window.__ecu; e.hbArmed = false; e.st.link = 'IDLE'; });
    const seen = [];
    for (let i = 0; i < 20; i++) { seen.push((await chip(page)).text); await sleep(100); }
    T.check('transient LINK=IDLE (re-armed by the next hb) never shows "ECU KHÔNG TỰ DỪNG"', !seen.some(s => /KHÔNG TỰ DỪNG/.test(s)) && /HB ARMED/.test(seen[seen.length - 1]), seen.filter((s, i) => i === 0 || s !== seen[i - 1]));

    // lasting IDLE while LIVE=1
    await page.evaluate(() => { window.__ecu.fields.LINK = 'IDLE'; });
    await sleep(1900);
    c = await chip(page);
    T.check('LINK=IDLE for > 1 s while LIVE=1: chip bad "ECU KHÔNG TỰ DỪNG"', /KHÔNG TỰ DỪNG/.test(c.text) && /\bbad\b/.test(c.cls), c);
    T.check('LINK=IDLE: help line says the ECU will NOT stop by itself', /LINK=IDLE — ECU sẽ KHÔNG tự dừng/.test(await page.textContent('#helpLinkNow')));
    await clearToasts(page);
    await page.click('#disconnectBtn');
    await sleep(200);
    ts = (await toasts(page)).filter(t => /Động cơ đang hoạt động/.test(t));
    T.check('LINK=IDLE + LIVE=1: disconnect warning says "ECU sẽ KHÔNG tự dừng" and does not promise E04',
      ts.length === 1 && /ECU sẽ KHÔNG tự dừng khi mất kết nối - hãy DỪNG trước khi ngắt/.test(ts[0]) && !/E04/.test(ts[0]), ts);
    await page.evaluate(() => { delete confirmArm.disconnect; });

    // LINK=OFF (link time-out 0)
    await page.evaluate(() => { const e = window.__ecu; e.fields.LINK = 'OFF'; e.linkTo = 0; });
    await sleep(1900);
    c = await chip(page);
    T.check('LINK=OFF while LIVE=1: chip is not "ok" (bad)', /\bbad\b/.test(c.cls) && /HB OFF/.test(c.text), c);
    T.check('LINK=OFF: persistent link-protection banner shown', await visible(page, '#linkOffBanner') && /ECU sẽ KHÔNG tự dừng khi mất kết nối/.test(await page.textContent('#linkOffBanner')));
    await run(page, { start: 1000, v1: 0, pump: 1000, ign: 0, egt: 60 });
    await sleep(800);
    c = await chip(page);
    T.check('LINK=OFF, engine stopped: chip warn, banner still shown', /\bwarn\b/.test(c.cls) && await visible(page, '#linkOffBanner'), c);
    await page.evaluate(() => { const e = window.__ecu; delete e.fields.LINK; e.linkTo = 3000; });
    await sleep(800);
    T.check('LINK=ARMED again: banner hidden', !(await visible(page, '#linkOffBanner')));

    // one damaged frame without PROTO in a v2 session: nothing changes, hb continues
    await run(page);
    await sleep(600);
    const t1 = await now(page);
    await page.evaluate(() => { window.__ecu.emit('WEB_DATA|EGT=450.0C | RPM=6000 | PUMP=1200us | START=1300us | IGN=1 | V1=1 | V2=0 | VER=8.1'); });
    await sleep(3600);
    const dmg = await page.evaluate((t) => ({ banner: document.getElementById('oldFwBanner').classList.contains('show'), lost: link.protoLost,
      hb: window.__ecu.tx.filter(e => e.cmd === 'hb' && e.t > t).length, chip: document.getElementById('sbLink').textContent }), t1);
    T.check('one PROTO-less frame in a v2 session: no old-firmware notice, hb continues', !dmg.banner && !dmg.lost && dmg.hb >= 5 && !/PROTO/.test(dmg.chip), dmg);

    // in-session reboot into an old firmware (no PROTO): notice after >= 3 s, hb is NOT stopped
    await page.evaluate(() => { const e = window.__ecu; e.oldFw = true; e.hbArmed = false; e.st.link = 'IDLE';
      e.emit('ets Jun  8 2016 00:22:57'); e.emit('rst:0xc (SW_CPU_RESET),boot:0x13 (SPI_FAST_FLASH_BOOT)'); e.emit('ECU Manual V8.0 ready'); });
    const t2 = await now(page);
    await sleep(1500);
    const early = await page.evaluate(() => document.getElementById('oldFwBanner').classList.contains('show'));
    await sleep(3000);
    const down = await page.evaluate((t) => ({ banner: document.getElementById('oldFwBanner').classList.contains('show'),
      hb: window.__ecu.tx.filter(e => e.cmd === 'hb' && e.t > t).length, chip: document.getElementById('sbLink').textContent, cls: document.getElementById('sbLink').className }), t2);
    T.check('PROTO-less telemetry: no notice after 1.5 s (time based, never on one frame)', !early);
    T.check('PROTO-less telemetry >= 3 s after PROTO=2: old-firmware notice + chip "KHÔNG CÓ PROTO", bad while live', down.banner && /KHÔNG CÓ PROTO/.test(down.chip) && /\bbad\b/.test(down.cls), down);
    T.check('PROTO-less telemetry: the heartbeat is NOT stopped', down.hb >= 6, down.hb);
    T.check('console explains the missing PROTO', /Telemetry không còn PROTO=2 trong 3 s/.test(await consoleText(page)));
    await clearToasts(page);
    await page.click('#disconnectBtn');
    await sleep(200);
    ts = (await toasts(page)).filter(t => /Động cơ đang hoạt động/.test(t));
    T.check('old firmware + LIVE: disconnect warning does not promise E04', ts.length === 1 && !/E04/.test(ts[0]), ts);
    T.check('link section: no dialogs, no page errors', log.dialogs.length === 0 && log.pageErrors.length === 0, log.dialogs.concat(log.pageErrors));
    await P.close();
  }

  /* ---------- 1b. CONFIG_DATA LINK_TO=0 after "Tải Config SD" ---------- */
  if (want('1b')) {
    const P = await openPage({ ecu: { teleMs: 300 } });
    const { page } = P;
    await connect(page);
    await sleep(800);
    T.check('LINK_TO=3000: no link-protection banner', !(await visible(page, '#linkOffBanner')));
    // the imported ECUCFG.TXT switched the protection off; the firmware's next telemetry frame says LINK=OFF - pinned to
    // ARMED here (a frame from before the import) so that the banner comes from CONFIG_DATA LINK_TO=0 alone
    await page.evaluate(() => { window.__ecu.linkTo = 0; window.__ecu.fields.LINK = 'ARMED'; });
    await page.click('button[onclick="loadSdConfig()"]');
    await sleep(150);
    await page.click('button[onclick="loadSdConfig()"]');
    await page.waitForFunction(() => window.__ecu.tx.some(e => e.cmd === 'loadcfg'), null, { timeout: 3000 });
    await sleep(900);
    T.check('CONFIG_DATA LINK_TO=0 after "Tải Config SD": link-protection banner shown (LINK still ARMED in telemetry)',
      await visible(page, '#linkOffBanner') && await page.evaluate(() => tele.link === 'ARMED'));
    T.check('console notes LINK_TO=0', /LINK_TO=0/.test(await consoleText(page)));
    await page.evaluate(() => { delete window.__ecu.fields.LINK; });
    await sleep(800);
    T.check('next telemetry as the firmware sends it (LINK=OFF with LINK_TO=0): banner still shown',
      await visible(page, '#linkOffBanner') && await page.evaluate(() => tele.link === 'OFF'));
    await P.close();
  }

  /* ---------- 2. E-STOP after ALL-OFF ---------- */
  if (want('2')) {
    const P = await openPage({ ecu: { teleMs: 300 } });
    const { page } = P;
    await connect(page);
    await run(page, { start: 1250, pump: 1300, egt: 520 });
    await sleep(900);
    const t0 = await now(page);
    await page.keyboard.press('Shift+Space');
    await sleep(1500);
    await page.keyboard.press('Space');
    await sleep(1000);
    await page.keyboard.press('Space');
    await sleep(900);
    const stops = await cmdsSince(page, t0, /^(estop|alloff|coolstop)$/);
    const seq = stops.map(s => s.cmd);
    T.check('ALL-OFF, Space at 1.5 s -> alloff (no starter restart), Space at 2.5 s -> estop', JSON.stringify(seq) === JSON.stringify(['alloff', 'alloff', 'estop']), stops.map(s => s.cmd + '@' + Math.round(s.t)));
    T.check('the estop 2.5 s after ALL-OFF starts the purge of the hot engine', await page.evaluate(() => window.__ecu.st.purge === 1 && tele.purge === true));
    await P.close();
  }

  /* ---------- 3. reload / back while the engine runs ---------- */
  if (want('3')) {
    const P = await openPage({ ecu: { teleMs: 300 } });
    const { page, ctx, log } = P;
    await connect(page);
    await run(page, { egt: 60 });
    await sleep(900);
    await page.evaluate(() => {
      window.__prevented = [];
      const orig = Event.prototype.preventDefault;
      Event.prototype.preventDefault = function () { window.__prevented.push(this.type + ':' + (this.key !== undefined ? this.key : this.button)); return orig.call(this); };
    });
    await clearToasts(page);
    const navs0 = log.navigations.length;
    const t0 = await now(page);
    await page.keyboard.press('F5');
    await sleep(300);
    await page.keyboard.press('Alt+ArrowLeft');
    await sleep(300);
    await page.keyboard.press('Control+r');
    await sleep(300);
    const cdp = await ctx.newCDPSession(page);
    for (const type of ['mousePressed', 'mouseReleased']) await cdp.send('Input.dispatchMouseEvent', { type, x: 400, y: 400, button: 'back', buttons: type === 'mousePressed' ? 8 : 0, clickCount: 1 });
    await sleep(900);
    const r = await page.evaluate((t) => {
      const hb = window.__ecu.tx.filter(e => e.cmd === 'hb' && e.t > t).map(e => e.t);
      let gap = 0; for (let i = 1; i < hb.length; i++) gap = Math.max(gap, hb[i] - hb[i - 1]);
      return { prevented: window.__prevented.slice(), hb: hb.length, gap: Math.round(gap), live: tele.live };
    }, t0);
    const ts = await toasts(page);
    T.check('LIVE=1: F5, Alt+Left, Ctrl+R are cancelled by the page', ['keydown:F5', 'keydown:ArrowLeft', 'keydown:r'].every(k => r.prevented.includes(k)), r.prevented);
    T.check('LIVE=1: mouse "back" button is cancelled by the page', r.prevented.some(p => /^mouse(down|up):3$/.test(p)), r.prevented);
    T.check('LIVE=1: toast "Máy đang chạy - không tải lại trang" (no dialog, no navigation)', ts.some(t => /Máy đang chạy - không tải lại trang/.test(t)) && log.dialogs.length === 0 && log.navigations.length === navs0, { ts, dialogs: log.dialogs, navs: log.navigations });
    T.check('LIVE=1: heartbeat continues while the keys are pressed (no gap > 1.5 s)', r.hb >= 3 && r.gap < 1500, r);
    const t1 = await now(page);
    await page.keyboard.press('Space');
    await sleep(400);
    T.check('Space still sends estop first', (await cmdsSince(page, t1, /^estop$/)).length === 1);
    await page.evaluate(() => { Object.assign(window.__ecu.st, { start: 1000, purge: 0 }); });   // the cold engine's purge has ended
    await sleep(1600);
    await page.waitForFunction(() => tele.fresh && tele.live === false, null, { timeout: 4000 });
    const notPrevented = await page.evaluate(() => window.dispatchEvent(new KeyboardEvent('keydown', { key: 'F5', code: 'F5', cancelable: true, bubbles: true })));
    T.check('LIVE=0: F5 is not cancelled (reload works normally)', notPrevented === true);
    await P.close();
  }

  /* ---------- 4. Space in read-only / real text fields ---------- */
  if (want('4')) {
    const P = await openPage({ ecu: { teleMs: 300 } });
    const { page } = P;
    await connect(page);
    await sleep(500);
    await page.evaluate(() => openFirmwareModal());
    await sleep(300);
    await page.evaluate(() => document.getElementById('fwOffsetInput').focus());
    const focused = await page.evaluate(() => document.activeElement && document.activeElement.id);
    const t0 = await now(page);
    await page.keyboard.press('Space');
    await sleep(400);
    T.check('Space with the read-only firmware-offset field focused sends estop', focused === 'fwOffsetInput' && (await cmdsSince(page, t0, /^estop$/)).length === 1, focused);
    T.check('read-only field value unchanged', (await page.inputValue('#fwOffsetInput')) === '0x10000');
    await sleep(1700);
    await page.evaluate(() => closeFirmwareModal());
    await page.evaluate(() => openWifiModal());
    await sleep(300);
    await page.click('#wifiSsidInput');
    const t1 = await now(page);
    await page.keyboard.type('My Net');
    await sleep(300);
    T.check('Space in the WiFi name field types a space, no stop', (await page.inputValue('#wifiSsidInput')).endsWith('My Net') && (await cmdsSince(page, t1, /^(estop|alloff)$/)).length === 0);
    const tok = await page.evaluate(() => { const m = document.getElementById('adminTokenModal'); m.style.display = 'flex'; const i = document.getElementById('adminTokenInput'); i.value = ''; i.focus(); return document.activeElement === i; });
    const t2 = await now(page);
    await page.keyboard.type('a b');
    await sleep(300);
    T.check('Space in the admin token field types a space, no stop', tok && (await page.inputValue('#adminTokenInput')) === 'a b' && (await cmdsSince(page, t2, /^(estop|alloff)$/)).length === 0);
    await P.close();
  }

  /* ---------- 5. touch on the sticky stop buttons ---------- */
  if (want('5')) for (const vp of [{ width: 390, height: 844 }, { width: 1366, height: 768 }]) {
    const P = await openPage({ viewport: vp, ecu: { teleMs: 300 } });
    const { page, ctx, log } = P;
    await connect(page);
    await run(page);
    await sleep(700);
    const cdp = await ctx.newCDPSession(page);
    await cdp.send('Emulation.setTouchEmulationEnabled', { enabled: true, maxTouchPoints: 5 });
    const center = (id) => page.evaluate((i) => { const r = document.getElementById(i).getBoundingClientRect(); return { x: r.x + r.width / 2, y: r.y + r.height / 2 }; }, id);
    const W = vp.width + 'x' + vp.height + ': ';
    for (const [hold, label] of [[80, 'tap'], [2500, 'hold 2.5 s']]) {
      const b = await center('sbEstop');
      const t0 = await now(page);
      await cdp.send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [{ x: b.x, y: b.y }] });
      await sleep(hold);
      const tRel = (await now(page)) - t0;
      await cdp.send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] });
      await sleep(600);
      const st = await cmdsSince(page, t0, /^(estop|alloff|coolstop)$/);
      T.check(W + 'touch ' + label + ' on E-STOP -> exactly one estop', st.length === 1 && st[0].cmd === 'estop', st);
      if (hold > 1000) T.check(W + 'touch ' + label + ': estop sent at touch start, not at release', st.length >= 1 && st[0].t < 600 && st[0].t < tRel - 1000, { at: st[0] && Math.round(st[0].t), release: Math.round(tRel) });
      await sleep(1800);   // past the 1 s de-dup and the 1.5 s hold
    }
    // ALL-OFF button by touch
    {
      const b = await center('sbAllOff');
      const t0 = await now(page);
      await cdp.send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [{ x: b.x, y: b.y }] });
      await sleep(80);
      await cdp.send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] });
      await sleep(600);
      const st = await cmdsSince(page, t0, /^(estop|alloff|coolstop)$/);
      T.check(W + 'touch tap on ALL-OFF -> exactly one alloff', st.length === 1 && st[0].cmd === 'alloff', st);
      await sleep(2200);
    }
    // a scroll that starts in the page and passes over the stop buttons
    {
      const b = await center('sbEstop');
      const t0 = await now(page);
      const y0 = Math.round(vp.height * 0.7);
      await cdp.send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [{ x: b.x, y: y0 }] });
      for (let y = y0; y >= 2; y -= Math.max(10, Math.round((y0 - 2) / 12))) { await cdp.send('Input.dispatchTouchEvent', { type: 'touchMove', touchPoints: [{ x: b.x, y }] }); await sleep(25); }
      await cdp.send('Input.dispatchTouchEvent', { type: 'touchMove', touchPoints: [{ x: b.x, y: b.y }] });
      await sleep(200);
      await cdp.send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] });
      await sleep(600);
      const st = await cmdsSince(page, t0, /^(estop|alloff|coolstop)$/);
      T.check(W + 'a scroll that starts elsewhere and ends on the E-STOP never sends a stop', st.length === 0, st);
    }
    T.check(W + 'stop buttons: touch-action none, no callout, no selection', await page.evaluate(() => ['sbEstop', 'sbAllOff'].every(id => { const s = getComputedStyle(document.getElementById(id)); return s.touchAction === 'none' && s.userSelect === 'none'; })));
    T.check(W + 'no page errors / dialogs', log.pageErrors.length === 0 && log.dialogs.length === 0, log.pageErrors);
    await P.close();
  }

  /* ---------- 6. silent telemetry with the port open ---------- */
  if (want('6')) {
    const P = await openPage({ ecu: { teleMs: 300 } });
    const { page } = P;
    await connect(page);
    await run(page);
    await sleep(900);
    await page.evaluate(() => { window.__ecu.telemetry = false; });
    const t0 = await now(page);
    await sleep(2800);
    const b = await page.evaluate((t) => ({ banner: document.getElementById('disconnectOverlay').classList.contains('show'),
      text: document.getElementById('disconnectOverlay').textContent.replace(/\s+/g, ' '), btn: document.getElementById('linkLostReconnectBtn').textContent,
      hb: window.__ecu.tx.filter(e => e.cmd === 'hb' && e.t > t).length, opens: window.__openAt.length }), t0);
    T.check('silent telemetry: banner says the ECU may STILL be running and the stop buttons still send', b.banner && /ECU có thể VẪN ĐANG CHẠY; nút DỪNG vẫn gửi lệnh; nếu không chắc hãy bấm nút dừng cứng/.test(b.text), b.text);
    T.check('silent telemetry, port open: button "Ngắt rồi kết nối lại"', /Ngắt rồi kết nối lại/.test(b.btn), b.btn);
    T.check('silent telemetry: heartbeat continues', b.hb >= 4, b.hb);
    await clearToasts(page);
    await page.click('#linkLostReconnectBtn');
    await sleep(300);
    const first = await page.evaluate(() => ({ opens: window.__openAt.length, open: window.__port.isOpen }));
    T.check('first click (engine was running): 2-click warning, port not touched', first.opens === b.opens && first.open && (await toasts(page)).some(t => /KHỞI ĐỘNG LẠI ECU/.test(t)), first);
    // second click while the banner is still shown (telemetry that returns first hides the banner and its button);
    // the fake ECU sends telemetry again before the port is reopened
    await page.click('#linkLostReconnectBtn');
    await page.evaluate(() => { window.__ecu.telemetry = true; });
    await page.waitForFunction((n) => window.__openAt.length > n && window.__port.isOpen && tele.fresh, b.opens, { timeout: 6000 });
    await sleep(400);
    T.check('second click: disconnect + reconnect, telemetry back, banner gone', !(await visible(page, '#disconnectOverlay')) && await page.evaluate(() => !!writer && tele.fresh));
    await P.close();
  }

  /* ---------- 7. dual-sync key ---------- */
  if (want('7')) {
    const P = await openPage({ ecu: { teleMs: 300 } });
    const { page } = P;
    await connect(page);
    await sleep(600);
    // at rest: "[" sends nothing that raises, "]" with closed valves -> the page refuses the pump: no "ĐỒNG BỘ: Đã TĂNG" toast
    await clearToasts(page);
    let t0 = await now(page);
    await page.keyboard.press(']');
    await sleep(1100);
    let ts = await toasts(page);
    let c = await cmdsSince(page, t0, /^(starter|pump)/);
    T.check('at rest (valves closed): "]" raises the starter, the pump is refused by the page, no success toast',
      c.some(x => /^starter 10\d\d$/.test(x.cmd)) && !c.some(x => /^pump 1\d\d\d$/.test(x.cmd) && x.cmd !== 'pump 1000') && !ts.some(t => /ĐỒNG BỘ: Đã TĂNG/.test(t)), { c, ts });
    await page.keyboard.press('[');
    await sleep(300);
    await page.evaluate(() => { document.getElementById('starterSlider').value = 1000; document.getElementById('pumpSlider').value = 1000; });
    // start sequence: IGN on, starter and pump at 1000 -> only the starter is raised, with the reason
    await page.evaluate(() => { Object.assign(window.__ecu.st, { ign: 1, v1: 1, start: 1000, pump: 1000 }); });
    await sleep(700);
    await clearToasts(page);
    t0 = await now(page);
    await page.keyboard.press(']');
    await sleep(1100);
    ts = await toasts(page);
    c = await cmdsSince(page, t0, /^(starter|pump)/);
    T.check('start sequence (IGN on, starter at 1000): "]" raises ONLY the starter', c.length >= 1 && c.every(x => /^starter /.test(x.cmd)), c);
    T.check('start sequence: toast "Bơm chưa tăng: đề chưa chạy - bấm lần nữa khi đề đã quay", no success toast',
      ts.some(t => /chỉ tăng Đề .*Bơm chưa tăng: đề chưa chạy - bấm lần nữa khi đề đã quay/.test(t)) && !ts.some(t => /ĐỒNG BỘ: Đã TĂNG/.test(t)), ts);
    // running: both raised, success toast after the confirmation time
    await run(page);
    await page.evaluate(() => { document.getElementById('starterSlider').value = 1300; document.getElementById('pumpSlider').value = 1200; });
    await sleep(700);
    await clearToasts(page);
    t0 = await now(page);
    await page.keyboard.press(']');
    await sleep(250);
    const early = (await toasts(page)).some(t => /ĐỒNG BỘ: Đã TĂNG/.test(t));
    await sleep(900);
    ts = await toasts(page);
    c = await cmdsSince(page, t0, /^(starter|pump)/);
    T.check('running: "]" raises starter and pump', c.some(x => /^starter 13\d\d$/.test(x.cmd)) && c.some(x => /^pump 12\d\d$/.test(x.cmd)), c);
    T.check('running: success toast only after the confirmation time', !early && ts.some(t => /ĐỒNG BỘ: Đã TĂNG/.test(t)), { early, ts });
    // "[" lowers both, never blocked
    const before = await page.evaluate(() => ({ s: +document.getElementById('starterSlider').value - (+document.getElementById('starterStepVal').value || 10),
      p: +document.getElementById('pumpSlider').value - (+document.getElementById('pumpStepVal').value || 10) }));
    await clearToasts(page);
    t0 = await now(page);
    await page.keyboard.press('[');
    await sleep(1100);
    c = await cmdsSince(page, t0, /^(starter|pump)/);
    T.check('"[" lowers both (never blocked)', c.some(x => x.cmd === 'starter ' + before.s) && c.some(x => x.cmd === 'pump ' + before.p) && !(await toasts(page)).some(t => /chỉ tăng Đề/.test(t)), { before, c });
    // refusal (trip latched): no success toast
    await page.evaluate(() => { window.__ecu.st.trip = 'E02'; Object.assign(window.__ecu.st, { v1: 1, pump: 1200, start: 1300 }); });
    await sleep(700);
    await clearToasts(page);
    t0 = await now(page);
    await page.keyboard.press(']');
    await sleep(1200);
    ts = await toasts(page);
    T.check('ECU refuses the pump (TRIP_LATCHED): refusal shown, NO success toast', ts.some(t => /TỪ CHỐI "pump"/.test(t)) && !ts.some(t => /ĐỒNG BỘ: Đã TĂNG/.test(t)), ts);
    await P.close();
  }

  /* ---------- 8. ACK during the purge ---------- */
  if (want('8')) {
    const P = await openPage({ ecu: { teleMs: 300 } });
    const { page } = P;
    await connect(page);
    await page.evaluate(() => { window.__ecu.trip('E02', 'EGT=900'); Object.assign(window.__ecu.st, { start: 1300, purge: 1, egt: 600 }); });
    await sleep(800);
    const b = await page.evaluate(() => { const e = document.getElementById('tripAckBtn'); return { dis: e.disabled, title: e.title }; });
    T.check('PURGE=1: ACK disabled, tooltip "Đợi thổi làm mát xong (PURGE=1) rồi mới xác nhận lỗi"', b.dis && /Đợi thổi làm mát xong \(PURGE=1\) rồi mới xác nhận lỗi/.test(b.title), b);
    await clearToasts(page);
    const t0 = await now(page);
    await page.evaluate(() => sendAck());
    await sleep(300);
    T.check('PURGE=1: sendAck explains (no ALL-OFF needed), no "ack" sent',
      (await toasts(page)).some(t => /Chưa ACK: đợi thổi làm mát xong \(PURGE=1\) rồi mới xác nhận lỗi — không cần TẮT TOÀN BỘ/.test(t)) && (await cmdsSince(page, t0, /^ack$/)).length === 0);
    await P.close();
  }

  /* ---------- 9. EV:W07 rate limit + chip, E06 noise hint, NO_ROTATION assistant ---------- */
  if (want('9')) {
    const P = await openPage({ ecu: { teleMs: 250 } });
    const { page } = P;
    await connect(page);
    await sleep(500);
    await page.evaluate(() => { Object.assign(window.__ecu.st, { v1: 1, pump: 1200, ign: 1, start: 1000, egt: 300 }); });
    await sleep(600);
    await clearToasts(page);
    const c0 = (await consoleText(page)).split('EV:W07').length;
    for (let i = 0; i < 6; i++) { await page.evaluate(() => window.__ecu.emit('EV:W07|RPM_UNVERIFIED')); await sleep(300); }
    let ts = (await toasts(page)).filter(t => /RPM chưa xác minh/.test(t));
    const c1 = (await consoleText(page)).split('EV:W07').length;
    T.check('EV:W07 x6 within one fuel phase: exactly one toast', ts.length === 1, ts);
    T.check('EV:W07: every line still in the console', c1 - c0 === 6, c1 - c0);
    T.check('EV:W07: persistent chip "RPM chưa xác minh" while fuel is on and RPM is not trusted', await visible(page, '#sbRpm') && /RPM chưa xác minh/.test(await page.textContent('#sbRpm')));
    await page.evaluate(() => { w07.toastAt -= 31000; });   // 30 s later in the same phase
    await page.evaluate(() => window.__ecu.emit('EV:W07|RPM_UNVERIFIED'));
    await sleep(300);
    ts = (await toasts(page)).filter(t => /RPM chưa xác minh/.test(t));
    T.check('EV:W07 again after 30 s in the same phase: one more toast', ts.length === 2, ts);
    await page.evaluate(() => { Object.assign(window.__ecu.st, { v1: 0, pump: 1000 }); });
    await sleep(700);
    T.check('fuel off: chip hidden', !(await visible(page, '#sbRpm')));
    await page.evaluate(() => { Object.assign(window.__ecu.st, { v1: 1, pump: 1200 }); });
    await sleep(700);
    await clearToasts(page);
    await page.evaluate(() => window.__ecu.emit('EV:W07|RPM_UNVERIFIED'));
    await sleep(300);
    ts = (await toasts(page)).filter(t => /RPM chưa xác minh/.test(t));
    T.check('new fuel phase: first EV:W07 toasts again', ts.length === 1, ts);

    // E06 with a noisy / ambiguous RPM signal
    await page.evaluate(() => { Object.assign(window.__ecu.st, { start: 1300 }); Object.assign(window.__ecu.fields, { RNOISE: 'AMBIG' }); });
    await sleep(600);
    await clearToasts(page);
    await page.evaluate(() => window.__ecu.trip('E06', 'RPM=171234|LIMIT=160000'));
    await sleep(700);
    const tripText = await page.textContent('#tripText');
    T.check('E06 with RNOISE=AMBIG: banner says the RPM signal may be noise, with the trip RPM and RNOISE',
      /QUÁ TỐC ĐỘ/.test(tripText) && /Tín hiệu RPM không đáng tin - có thể do nhiễu, kiểm tra mạch RPM \(RPM lúc ngắt 171234, RNOISE=AMBIG, SIG=OK\)/.test(tripText), tripText);
    ts = await toasts(page);
    T.check('E06 with noise: the E06 toast carries the same hint', ts.some(t => /LỖI E06/.test(t) && /có thể do nhiễu/.test(t)), ts);
    const a = await page.evaluate(() => ({ badge: $('assistantStateBadge').textContent, text: $('assistantMessage').textContent + ' ' + document.getElementById('assistantCard').textContent }));
    T.check('assistant (E06 with noise) mentions the RPM circuit check', /có thể do nhiễu, kiểm tra mạch RPM/.test(a.text), a.badge);
    await P.close();
  }
  if (want('9')) {
    // E06 with a clean signal: plain over-speed text
    const P = await openPage({ ecu: { teleMs: 250 } });
    const { page } = P;
    await connect(page);
    await page.evaluate(() => { Object.assign(window.__ecu.st, { v1: 1, pump: 1200, ign: 1, start: 1300, egt: 500 }); });
    await sleep(700);
    await page.evaluate(() => window.__ecu.trip('E06', 'RPM=171234|LIMIT=160000'));
    await sleep(700);
    const tripText = await page.textContent('#tripText');
    T.check('E06 with RNOISE=CLEAN, SIG=OK: no noise hint', /QUÁ TỐC ĐỘ/.test(tripText) && !/nhiễu/.test(tripText), tripText);
    await P.close();
  }
  if (want('9')) {
    // NO_ROTATION refusal -> assistant rule
    const P = await openPage({ ecu: { teleMs: 250 } });
    const { page } = P;
    await connect(page);
    await page.evaluate(() => { window.__ecu.noRotationCheck = true; });
    await sleep(600);
    await clearToasts(page);
    await page.evaluate(() => sendCmd('ign on'));
    await sleep(900);
    const ts = await toasts(page);
    // the advice changes after the assistant's dwell time (no jumping between hints)
    await page.waitForFunction(() => astMem.shown && astMem.shown.key === 'NO_ROTATION', null, { timeout: 6000 }).catch(() => {});
    const a = await page.evaluate(() => ({ badge: $('assistantStateBadge').textContent, key: astMem.shown && astMem.shown.key, text: document.getElementById('assistantCard').textContent }));
    T.check('NO_ROTATION refusal text', ts.some(t => /TỪ CHỐI "ign".*chưa có bằng chứng trục quay \(đề ≤ 1000 µs và RPM chưa hợp lệ \/ chưa đáng tin\)/.test(t)), ts);
    T.check('assistant: NO_ROTATION rule ("CHƯA QUAY", run the starter first)', a.key === 'NO_ROTATION' && /CHƯA QUAY/.test(a.badge) && /Chạy đề/.test(a.text), a);
    await P.close();
  }
});
