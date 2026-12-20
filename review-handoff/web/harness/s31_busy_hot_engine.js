// (1) The page's own command sequences never trigger the firmware's serial gate (fake ECU with the firmware's numbers:
// 4096-byte TX ring, RX_EXEC_RESERVE 1536 bytes, 28-byte ring item per write, a confirmation line per command): boot + getcfg, threshold send (3 setters + getcfg), SD save
// (4 setters + savecfg), both sliders at the maximum rate, telemetry running -> no ERR:REFUSED|BUSY, no EV:RX_BUSY.
// Negative control: a burst written past the page's queue -> ERR:REFUSED|BUSY text, EV:RX_BUSY warning + console line,
// STOP still executed. ERR:REFUSED|OTA_BUSY text.
// (2) Hot-engine warning: ALL-OFF / button hold (EV:A05) / "Tắt Bơm" on a hot engine leave PURGE=0 -> persistent
// "Máy còn nóng, chưa thổi nguội" with the cooling button (coolstop only on click), toasts mention it, gone when a purge
// runs or EGT < 80 C; EGT invalid after a live phase also counts; cold stop -> nothing. Hot engine: USB flash, OTA
// confirm and SD config import need a second click with the reason.
// (3) Purge decisions of the firmware (fake follows emergencyStop / allOffReport): 80-100 C band (ALL-OFF -> ECU warning
// line + page hot warning, cooling button -> purge), 79 C -> no purge, 95 C E-STOP -> purge; operator stop of a cold
// cranking engine keeps the starter (PURGE=0); EGT invalid after fuel -> purge (EGT=ERR).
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

  // ---------------- (1b) both-controls step ("]") inside a BUSY episode ----------------
  // The firmware answers only the FIRST dropped line of an episode; starter / pump dropped later in the same episode get
  // no answer, so the page must not report the step as done.
  {
    const P = await openPage({ ecu: { teleMs: 500, txGate: { replyPad: 32 } } });
    const { page } = P;
    await connect(page);
    await ecuSet(page, `ecu.st.ign = 1; ecu.st.start = 1300; ecu.st.pump = 1100; ecu.st.v1 = 1; ecu.fields.RPM = 20000; ecu.fields.SIG = 'OK'; ecu.fields.RNOISE = 'CLEAN';`);
    await page.evaluate(() => { document.getElementById('starterSlider').value = 1300; document.getElementById('pumpSlider').value = 1100; });
    await sleep(1500);
    // an unrelated command opens the episode (slow drain keeps it open)
    await ecuSet(page, `ecu.baud = 300; ecu.gate.used = 3900; ecu.gate.t = performance.now();`);
    await page.evaluate(() => sendCmd('getcfg'));
    await sleep(400);
    const st0 = await page.evaluate(() => ({ start: window.__ecu.st.start, pump: window.__ecu.st.pump }));
    await clearToasts(page);
    await page.keyboard.press(']');
    await sleep(1200);
    const st1 = await page.evaluate(() => ({ start: window.__ecu.st.start, pump: window.__ecu.st.pump, dropped: window.__ecu.gate.dropped }));
    const rx = await rxLines(page);
    let ts = (await toasts(page)).join(' || ');
    T.check('fake gate like the firmware: only "ERR:REFUSED|BUSY|getcfg" answered, starter / pump dropped without an answer',
      st1.start === st0.start && st1.pump === st0.pump && st1.dropped >= 3 && rx.filter(l => /^ERR:REFUSED\|BUSY/.test(l)).join() === 'ERR:REFUSED|BUSY|getcfg', { st0, st1, busy: rx.filter(l => /BUSY/.test(l)) });
    T.check('step inside an open BUSY episode: no "Đã TĂNG", busy text instead', !/ĐỒNG BỘ: Đã TĂNG/.test(ts) && /ĐỒNG BỘ: cổng serial ECU đang bận - lệnh Đề \/ Bơm có thể CHƯA được thực hiện/.test(ts), ts.slice(-400));
    await ecuSet(page, `ecu.baud = 115200;`);
    await sleep(1500);
    ts = (await toasts(page)).join(' || ');
    T.check('EV:RX_BUSY warning follows when room returns', /ECU đã bỏ qua \d+ lệnh do cổng serial bận/.test(ts), ts.slice(-300));
    // episode closed by EV:RX_BUSY: the next step is reported as done again
    await clearToasts(page);
    await page.keyboard.press(']');
    await sleep(1200);
    const st2 = await page.evaluate(() => ({ start: window.__ecu.st.start, pump: window.__ecu.st.pump }));
    ts = (await toasts(page)).join(' || ');
    T.check('after EV:RX_BUSY: next step executed and reported "Đã TĂNG"', st2.start > st0.start && st2.pump > st0.pump && /ĐỒNG BỘ: Đã TĂNG/.test(ts) && !/cổng serial ECU đang bận/.test(ts), { st2, ts: ts.slice(-300) });
    // short episodes (about 0.5 s) that end before the toast: (A) already open when the step is sent, (B) opened by a
    // command queued just before the step. ECU ring: room < 1536 while more than 2560 bytes are queued (11.5 bytes/ms)
    for (const [label, startEpisodeFirst] of [['A: episode open when the step is sent, closed before the toast', true], ['B: episode opened just after the step was sent, closed before the toast', false]]) {
      await sleep(1500);
      await clearToasts(page);
      const e0 = await page.evaluate(() => ({ start: window.__ecu.st.start, pump: window.__ecu.st.pump, rx: window.__ecu.rx.length }));
      await page.evaluate((first) => {
        const g = window.__ecu.gate; g.used = 2560 + 11.52 * 500; g.t = performance.now();
        sendCmd('getcfg');
        if (first) window.__RT.setTimeout(() => adjustDual(1), 60); else adjustDual(1);
      }, startEpisodeFirst);
      await sleep(1400);
      const e1 = await page.evaluate((n) => ({ start: window.__ecu.st.start, pump: window.__ecu.st.pump, rx: window.__ecu.rx.slice(n).map(e => e.line).filter(l => /BUSY/.test(l)) }), e0.rx);
      ts = (await toasts(page)).join(' || ');
      T.check(`${label}: starter / pump dropped, no "Đã TĂNG", busy text`, e1.start === e0.start && e1.pump === e0.pump && e1.rx[0] === 'ERR:REFUSED|BUSY|getcfg' && /^EV:RX_BUSY/.test(e1.rx[1] || '') &&
        !/ĐỒNG BỘ: Đã TĂNG/.test(ts) && /ĐỒNG BỘ: cổng serial ECU đang bận/.test(ts), { e0, e1, ts: ts.slice(-300) });
    }
    // an episode reported but not closed because the ECU restarted (no EV:RX_BUSY): EV:BOOT ends it
    await sleep(1500);
    await page.evaluate(() => { window.__ecu.emit('ERR:REFUSED|BUSY|getcfg'); window.__ecu.emit('EV:BOOT|RST=POWERON|VER=8.0|PROTO=2|BUILD=deadbeef'); });
    await sleep(300);
    await clearToasts(page);
    const r0 = await page.evaluate(() => ({ start: window.__ecu.st.start, pump: window.__ecu.st.pump }));
    await page.keyboard.press(']');
    await sleep(1200);
    const r1 = await page.evaluate(() => ({ start: window.__ecu.st.start, pump: window.__ecu.st.pump }));
    ts = (await toasts(page)).join(' || ');
    T.check('episode left open by an ECU restart: after EV:BOOT the next step is executed and reported "Đã TĂNG"', (r1.start > r0.start || r1.pump > r0.pump) && /ĐỒNG BỘ: Đã TĂNG/.test(ts) && !/cổng serial ECU đang bận/.test(ts), { r0, r1, ts: ts.slice(-300) });

    // start sequence (IGN on, starter and pump at 1000): "]" raises only the starter; inside a BUSY episode the page must
    // not say "chỉ tăng Đề"
    const starterOnlyState = async () => {
      await ecuSet(page, `ecu.baud = 115200; Object.assign(ecu.st, { ign: 1, v1: 0, start: 1000, pump: 1000 });`);
      await page.evaluate(() => { document.getElementById('starterSlider').value = 1000; document.getElementById('pumpSlider').value = 1000; });
      await sleep(1500);
    };
    const BUSY_STARTER = /ĐỒNG BỘ: cổng serial ECU đang bận - lệnh Đề có thể CHƯA được thực hiện/;
    await starterOnlyState();
    await ecuSet(page, `ecu.baud = 300; ecu.gate.used = 3900; ecu.gate.t = performance.now();`);
    await page.evaluate(() => sendCmd('getcfg'));
    await sleep(400);
    await clearToasts(page);
    let q0 = await page.evaluate(() => ({ start: window.__ecu.st.start, busyOpen: link.busyOpen }));
    await page.keyboard.press(']');
    await sleep(1200);
    let q1 = await page.evaluate(() => ({ start: window.__ecu.st.start, cmds: window.__ecu.tx.slice(-6).map(e => e.cmd) }));
    ts = (await toasts(page)).join(' || ');
    T.check('start sequence, step inside an open BUSY episode: starter dropped, no "chỉ tăng Đề", busy text for the starter',
      q0.busyOpen && q1.start === 1000 && q1.cmds.includes('starter 1010') && !/chỉ tăng Đề/.test(ts) && BUSY_STARTER.test(ts), { q0, q1, ts: ts.slice(-300) });
    await ecuSet(page, `ecu.baud = 115200;`);
    await sleep(1500);
    // episode opened by a command queued just before the step and closed before the toast
    await starterOnlyState();
    await clearToasts(page);
    q0 = await page.evaluate(() => ({ start: window.__ecu.st.start, busyOpen: link.busyOpen, rx: window.__ecu.rx.length }));
    await page.evaluate(() => { const g = window.__ecu.gate; g.used = 2560 + 11.52 * 500; g.t = performance.now(); sendCmd('getcfg'); adjustDual(1); });
    await sleep(1400);
    q1 = await page.evaluate((n) => ({ start: window.__ecu.st.start, rx: window.__ecu.rx.slice(n).map(e => e.line).filter(l => /BUSY/.test(l)) }), q0.rx);
    ts = (await toasts(page)).join(' || ');
    T.check('start sequence, episode opened just after the step: starter dropped, no "chỉ tăng Đề", busy text for the starter',
      !q0.busyOpen && q1.start === 1000 && q1.rx[0] === 'ERR:REFUSED|BUSY|getcfg' && !/chỉ tăng Đề/.test(ts) && BUSY_STARTER.test(ts), { q0, q1, ts: ts.slice(-300) });
    // episode already open when the step is sent and closed (EV:RX_BUSY) before the toast
    await sleep(1500);
    await starterOnlyState();
    await clearToasts(page);
    q0 = await page.evaluate(() => ({ start: window.__ecu.st.start, rx: window.__ecu.rx.length }));
    await page.evaluate(() => {
      const g = window.__ecu.gate; g.used = 2560 + 11.52 * 500; g.t = performance.now();
      sendCmd('getcfg');
      window.__RT.setTimeout(() => { window.__busyAtStep = link.busyOpen; adjustDual(1); }, 60);
    });
    await sleep(1400);
    q1 = await page.evaluate((n) => ({ start: window.__ecu.st.start, busyAtStep: window.__busyAtStep, busyNow: link.busyOpen,
      rx: window.__ecu.rx.slice(n).map(e => e.line).filter(l => /BUSY/.test(l)) }), q0.rx);
    ts = (await toasts(page)).join(' || ');
    T.check('start sequence, episode open when the step is sent and closed before the toast: starter dropped, no "chỉ tăng Đề", busy text for the starter',
      q1.busyAtStep && !q1.busyNow && q1.start === 1000 && q1.rx[0] === 'ERR:REFUSED|BUSY|getcfg' && /^EV:RX_BUSY/.test(q1.rx[1] || '') &&
      !/chỉ tăng Đề/.test(ts) && BUSY_STARTER.test(ts), { q0, q1, ts: ts.slice(-300) });
    // no episode: the starter is raised and reported as before
    await sleep(1500);
    await starterOnlyState();
    await clearToasts(page);
    await page.keyboard.press(']');
    await sleep(1200);
    q1 = await page.evaluate(() => ({ start: window.__ecu.st.start }));
    ts = (await toasts(page)).join(' || ');
    T.check('start sequence without an episode: starter raised, "chỉ tăng Đề (1010µs)" with the reason, no busy text',
      q1.start === 1010 && /ĐỒNG BỘ: chỉ tăng Đề \(1010µs\)\. Bơm chưa tăng: đề chưa chạy/.test(ts) && !/cổng serial ECU đang bận/.test(ts), { q1, ts: ts.slice(-300) });
    // the ECU refuses the starter within the confirmation time: only the refusal is shown, no "chỉ tăng Đề"
    await sleep(1500);
    await starterOnlyState();
    await clearToasts(page);
    await page.evaluate(() => { adjustDual(1); window.__RT.setTimeout(() => window.__ecu.emit('ERR:REFUSED|ESTOP_HOLD|starter'), 150); });
    await sleep(1200);
    ts = (await toasts(page)).join(' || ');
    T.check('start sequence, starter refused by the ECU: refusal shown, no "chỉ tăng Đề"', /ECU TỪ CHỐI "starter"/.test(ts) && !/chỉ tăng Đề/.test(ts), ts.slice(-300));
    // an episode reported but not closed when the operator disconnects: a new connection starts without it
    await page.evaluate(() => { window.__ecu.emit('ERR:REFUSED|BUSY|getcfg'); });
    await sleep(300);
    const openBefore = await page.evaluate(() => link.busyOpen);
    await page.evaluate(() => disconnectSerial(true));
    await sleep(400);
    await page.evaluate(() => connectSerial());
    await page.waitForFunction(() => link.protoV2 && tele.fresh, null, { timeout: 5000 }).catch(() => {});
    await starterOnlyState();
    await clearToasts(page);
    await page.keyboard.press(']');
    await sleep(1200);
    q1 = await page.evaluate(() => ({ start: window.__ecu.st.start, busyOpen: link.busyOpen }));
    ts = (await toasts(page)).join(' || ');
    T.check('episode open at disconnect: after connect the next step is reported "chỉ tăng Đề", no busy text',
      openBefore && !q1.busyOpen && q1.start === 1010 && /ĐỒNG BỘ: chỉ tăng Đề \(1010µs\)/.test(ts) && !/cổng serial ECU đang bận/.test(ts), { openBefore, q1, ts: ts.slice(-300) });
    // USB link lost in the start sequence: the step reaches no ECU -> "chưa được gửi", never "chỉ tăng Đề"
    await starterOnlyState();
    await page.evaluate(() => window.__serialDisconnect());
    await sleep(500);
    await clearToasts(page);
    const so = await page.evaluate(() => ({ ign: tele.ign, start: tele.start, pump: tele.pump, writer: !!writer }));
    await page.keyboard.press(']');
    await sleep(1200);
    ts = (await toasts(page)).join(' || ');
    T.check('start sequence, USB link lost: "Chưa kết nối ECU — lệnh ... chưa được gửi", no "chỉ tăng Đề"',
      so.ign && so.start <= 1000 && so.pump <= 1000 && !so.writer && /Chưa kết nối ECU — lệnh "starter 1010" chưa được gửi/.test(ts) && !/chỉ tăng Đề/.test(ts), { so, ts: ts.slice(-300) });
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
    T.check('EV:A05 toast points to the cooling button of the warning (like EV:A01 / A02 with the starter off)', /không thổi làm mát\. Máy còn nóng \(EGT 450 °C\), chưa thổi nguội — bấm "🌀 Thổi làm mát" trên cảnh báo/.test(ts), ts);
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
    T.check('"Tắt Bơm" at 380 C, starter off: the toast points to the cooling button of the warning', /Máy còn nóng \(EGT 380 °C\), chưa thổi nguội — bấm "🌀 Thổi làm mát" trên cảnh báo/.test(ta), ta);
    // starter still running: no warning (LIVE=1) -> the toast only says the engine is hot
    await ecuSet(page, `ecu.st.v1 = 1; ecu.st.pump = 1200; ecu.st.start = 1300;`);
    await sleep(1700);
    await clearToasts(page);
    await page.evaluate(() => stopPump());
    await sleep(500);
    const tb = (await toasts(page)).join(' || ');
    T.check('"Tắt Bơm" at 380 C with the starter running: short "Máy còn nóng (EGT 380 °C)." note, no pointer to a warning, warning not shown',
      /Đã Tắt Bơm.*Máy còn nóng \(EGT 380 °C\)\./.test(tb) && !/trên cảnh báo/.test(tb) && !(await hot(page)).shown, tb);
    await ecuSet(page, `ecu.st.start = 1000;`);
    await sleep(500);
    // a purge running (PURGE=1, starter not yet up): no warning will be shown -> no pointer to the cooling button
    await ecuSet(page, `ecu.st.v1 = 1; ecu.st.pump = 1200; ecu.st.start = 1000; ecu.st.purge = 1;`);
    await sleep(1700);
    await clearToasts(page);
    await page.evaluate(() => stopPump());
    await sleep(500);
    const tc = (await toasts(page)).join(' || ');
    T.check('"Tắt Bơm" at 380 C with a purge running: short "Máy còn nóng (EGT 380 °C)." note, no pointer to the cooling button',
      /Đã Tắt Bơm.*Máy còn nóng \(EGT 380 °C\)\./.test(tc) && !/trên cảnh báo/.test(tc) && !(await hot(page)).shown, tc);
    await ecuSet(page, `ecu.st.purge = 0;`);
    await sleep(500);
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

  // ---------------- (3) 80-100 C band and the other purge decisions of the firmware (emergencyStop / allOffReport) ----------------
  {
    const P = await openPage({ ecu: { teleMs: 100 } });
    const { page } = P;
    await connect(page);
    const last = async (re) => (await toasts(page)).filter(t => re.test(t)).pop() || '';
    const shift = async () => { await page.keyboard.down('Shift'); await page.keyboard.press('Space'); await page.keyboard.up('Shift'); };
    // running at 90 C, ALL-OFF: no purge; firmware warns (engine may be hot); page: hot warning with the cooling button
    await ecuSet(page, `ecu.st.start = 1300; ecu.st.v1 = 1; ecu.st.pump = 1300; ecu.st.ign = 1; ecu.st.egt = 90;`);
    await sleep(500);
    await clearToasts(page);
    let n0 = (await rxLines(page)).length;
    await shift();
    await sleep(500);
    let rx = (await rxLines(page)).slice(n0);
    let h = await hot(page);
    T.check('90 C, ALL-OFF: EV:A05 + "-> WARNING: engine may be hot (EGT=90.0)", PURGE=0', rx.includes('EV:A05') && rx.some(l => /^-> WARNING: engine may be hot \(EGT=90\.0\)/.test(l)) && !(await page.evaluate(() => tele.purge)), rx);
    T.check('90 C, ALL-OFF: hot-engine warning (EGT 90 °C) with the cooling button, ECU warning toast', h.shown && /EGT 90 °C/.test(h.text) && await visible(page, '#hotCoolBtn') && /ECU CẢNH BÁO: máy có thể còn nóng \(EGT 90\.0 °C\)/.test(await last(/ECU CẢNH BÁO/)), h);
    await sleep(1700);
    n0 = (await rxLines(page)).length;
    const t0 = await page.evaluate(() => window.__ecu.tx.length);
    await page.click('#hotCoolBtn');
    await sleep(600);
    rx = (await rxLines(page)).slice(n0);
    h = await hot(page);
    const st = await page.evaluate(() => ({ purge: tele.purge, start: tele.start }));
    T.check('90 C: cooling button -> coolstop -> EV:A03|EGT=90.0, purge (PURGE=1, starter 1300 µs), warning gone, purge text',
      (await page.evaluate((k) => window.__ecu.tx.slice(k).map(e => e.cmd).filter(c => c !== 'hb'), t0))[0] === 'coolstop' && rx.includes('EV:A03|EGT=90.0') && st.purge && st.start === 1300 && !h.shown &&
      /thổi làm mát buồng đốt bằng mô-tơ đề \(EGT 90\.0 °C\)/.test(await last(/DỪNG KHẨN CẤP/)), { rx, st: { purge: st.purge, start: st.start }, h });
    // purge ends below 80 C -> no warning
    await ecuSet(page, `ecu.st.purge = 0; ecu.st.start = 1000; ecu.st.egt = 79; ecu.emit('EV:A06|COOL_DONE|EGT=79.0');`);
    await sleep(500);
    T.check('purge done at 79 C: no hot-engine warning', !(await hot(page)).shown);
    // E-STOP at 79 C after the engine ran (starter off): no thermal reason -> EV:A04, no purge, no warning
    await sleep(1200);
    n0 = (await rxLines(page)).length;
    await page.keyboard.press('Space');
    await sleep(500);
    rx = (await rxLines(page)).slice(n0);
    T.check('79 C, starter off: E-STOP -> EV:A04, PURGE=0, no warning', rx.includes('EV:A04') && !(await page.evaluate(() => tele.purge)) && !(await hot(page)).shown, rx);
    // E-STOP at 95 C, starter off -> EV:A03|EGT=95.0 + purge (firmware: > 80 C)
    await sleep(1700);
    await ecuSet(page, `ecu.st.egt = 95;`);
    await sleep(400);
    n0 = (await rxLines(page)).length;
    await page.keyboard.press('Space');
    await sleep(500);
    rx = (await rxLines(page)).slice(n0);
    T.check('95 C, starter off: E-STOP -> EV:A03|EGT=95.0, PURGE=1, starter 1300 µs, no hot warning', rx.includes('EV:A03|EGT=95.0') && await page.evaluate(() => tele.purge && tele.start === 1300) && !(await hot(page)).shown, rx);
    await P.close();
  }
  {
    const P = await openPage({ ecu: { teleMs: 100 } });
    const { page } = P;
    await connect(page);
    const last = async (re) => (await toasts(page)).filter(t => re.test(t)).pop() || '';
    // cold engine cranked by the starter (no fuel, no igniter since boot): operator E-STOP keeps the starter, PURGE=0
    await ecuSet(page, `ecu.st.start = 1200;`);
    await sleep(500);
    let n0 = (await rxLines(page)).length;
    await page.keyboard.press('Space');
    await sleep(600);
    let rx = (await rxLines(page)).slice(n0);
    const st = await page.evaluate(() => ({ purge: tele.purge, start: tele.start, live: tele.live }));
    T.check('cold cranking, operator E-STOP: EV:A03|START=1200, PURGE=0, starter keeps running (1200 µs), no hot warning',
      rx.includes('EV:A03|START=1200') && !st.purge && st.start === 1200 && !(await hot(page)).shown, { rx, st });
    T.check('cold cranking stop: the A03|START toast explains both outcomes', /mô-tơ đề vẫn chạy \(1200 µs\)/.test(await last(/DỪNG KHẨN CẤP/)), await last(/DỪNG/));
    await page.click('button[onclick="stopStarter()"]').catch(() => page.evaluate(() => sendCmd('starter off')));
    await sleep(1800);
    // fuel was on, EGT now invalid (thermocouple lost) -> purge (thermal history)
    await ecuSet(page, `ecu.st.v1 = 1; ecu.st.pump = 1100;`);
    await sleep(400);
    await ecuSet(page, `ecu.st.v1 = 0; ecu.st.pump = 1000; ecu.st.start = 1000; ecu.egtInvalid = true;`);
    await sleep(400);
    n0 = (await rxLines(page)).length;
    await page.keyboard.press('Space');
    await sleep(500);
    rx = (await rxLines(page)).slice(n0);
    T.check('EGT invalid after fuel was on, starter off: E-STOP -> EV:A03|EGT=ERR, PURGE=1 (thermal history)', rx.includes('EV:A03|EGT=ERR') && await page.evaluate(() => tele.purge), rx);
    T.check('EV:A03|EGT=ERR text', /EGT không hợp lệ - thổi làm mát để an toàn/.test(await last(/DỪNG KHẨN CẤP/)), await last(/DỪNG/));
    await P.close();
  }
});
