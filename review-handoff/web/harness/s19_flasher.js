// s19: USB flasher with the REAL vendored esptool-js 0.4.3 against a fake ESP32 (auto-reset circuit, ROM bootloader,
// flasher stub with deflate + MD5, baud change), page served with the exact task CSP.
//  - module loads from vendor/ (no CDN), image checks happen before the port is touched (magic, size, chip, app desc),
//  - refusal while LIVE=1 / outputs on / stale telemetry / demo,
//  - happy path: reuses the open port (no 2nd picker), writes app @0x10000 + boot_app0 @0xE000, MD5 verified,
//    resets the ECU into the app, reconnects telemetry and confirms the new BUILD,
//  - engine stopped but hot: second click needed; the boot banner after the flash names the flash as the cause,
//  - failures (bad MD5, stall, wrong chip, silent board, chatty board without auto-reset, cancel) -> clear error,
//    never a success line, telemetry restored or the operator told what to do.
const { openPage, connect, tx, Tester, sleep, toasts, fs } = require('./lib');
const { REAL_FW } = require('./server');
const crypto = require('crypto');
const path = require('path');

const FW = fs.readFileSync(REAL_FW);
const FW_MD5 = crypto.createHash('md5').update(FW).digest('hex');
// boot_app0.bin of the ESP32 Arduino core 3.3.11 (tools/partitions/boot_app0.bin); override with ECU_BOOT_APP0.
const BOOT_APP0_PATH = process.env.ECU_BOOT_APP0 ||
  require('path').join(require('os').homedir(), '.arduino15/packages/esp32/hardware/esp32/3.3.11/tools/partitions/boot_app0.bin');
if (!fs.existsSync(BOOT_APP0_PATH)) throw new Error('boot_app0.bin not found: set ECU_BOOT_APP0 to tools/partitions/boot_app0.bin of the ESP32 Arduino core 3.3.11');
const BOOT_APP0 = fs.readFileSync(BOOT_APP0_PATH);
const SUCCESS_RE = /MD5 trên flash khớp|esptool-js báo: đã ghi|Nạp firmware xong|THÀNH CÔNG/;

const fwLog = (page) => page.evaluate(() => Array.from(document.getElementById('fwConsoleLog').childNodes).map(n => n.textContent.trim()).filter(Boolean).join('\n'));
const portState = (page) => page.evaluate(() => ({ opens: window.__openOpts.length, signals: window.__signals.length, picks: window.__requestPortCalls, open: window.__port.isOpen }));
async function useCustom(page, buf) {
  await page.evaluate(() => { document.querySelector('input[name="fwSource"][value="custom"]').checked = true; toggleFwSourceInput(); });
  await page.setInputFiles('#fwFileInput', { name: 'fw.bin', mimeType: 'application/octet-stream', buffer: buf });
}
async function prepare(page) {
  await page.evaluate(async () => { openFirmwareModal(); await startWebSerialFlash(); });
  return page.evaluate(() => getComputedStyle(document.getElementById('flashConfirmModal')).display !== 'none');
}
async function flash(page, timeout = 90000) {
  await page.evaluate(() => { window.__flashP = executeWebSerialFlash(); });
  await page.waitForFunction(() => isFlashingInProgess, null, { timeout: 5000 }).catch(() => {});
  await page.waitForFunction(() => !isFlashingInProgess, null, { timeout, polling: 200 });
}

new Tester('s19').run(async (T) => {
  // ---------- A. module + happy path (dashboard connected, LIVE=0) ----------
  {
    const P = await openPage({ server: { csp: 'task' } });
    const { page, log, srv } = P;
    const mod = await page.evaluate(() => loadEsptool().then(m => Object.keys(m).sort()));
    T.check('esptool-js 0.4.3 loads from vendor/ as an ES module under the task CSP', mod.includes('ESPLoader') && mod.includes('Transport'), mod);
    T.check('module fetched from the page origin, nothing else requested', srv.hits.includes('GET /vendor/esptool-js-0.4.3.bundle.js') && log.blocked.length === 0, log.blocked);
    await connect(page);
    const ps0 = await portState(page);
    T.check('confirm dialog shown for a valid image', await prepare(page));
    const conf = await page.evaluate(() => ({ md5: document.getElementById('confirmMd5').textContent, note: document.getElementById('confirmLinkNote').textContent, off: document.getElementById('confirmOffset').textContent }));
    T.check('confirm dialog shows the image MD5, the fixed offset and that the open port is reused', conf.md5 === FW_MD5 && /0x10000/.test(conf.off) && /dùng lại cổng COM/.test(conf.note), conf);
    T.check('nothing touched the port before confirmation', JSON.stringify(await portState(page)) === JSON.stringify(ps0));
    const t0 = Date.now();
    await flash(page);
    const dt = Date.now() - t0;
    await page.waitForFunction(() => /ECU đã khởi động bản vừa nạp/.test(document.getElementById('fwConsoleLog').textContent), null, { timeout: 8000 }).catch(() => {});
    const rom = await page.evaluate(() => ({ writes: window.__rom.writes, resets: window.__rom.resets.map(r => r.mode), md5: window.__rom.md5Asked, ops: Array.from(new Set(window.__rom.ops)) }));
    const ps1 = await portState(page);
    const L = await fwLog(page);
    T.check('flash finished (' + (dt / 1000).toFixed(1) + ' s)', !/THẤT BẠI/.test(L), L.split('\n').filter(l => /THẤT BẠI|❌/.test(l)));
    T.check('the open dashboard port was reused (no second port picker)', ps1.picks === ps0.picks, { before: ps0.picks, after: ps1.picks });
    const app = rom.writes.find(w => w.addr === 0x10000), ota = rom.writes.find(w => w.addr === 0xE000);
    T.check('app written at 0x10000, byte-identical (MD5) to the image', app && app.size === FW.length && app.md5 === FW_MD5, app && { size: app.size, md5: app.md5 });
    T.check('otadata at 0xE000 = boot_app0.bin of core 3.3.11 (byte-identical)', ota && Buffer.from(ota.b64, 'base64').equals(BOOT_APP0), ota && ota.size);
    T.check('nothing else written (no bootloader/partition/NVS/erase-all)', rom.writes.length === 2 && !rom.ops.includes(0xd0), rom.writes.map(w => w.addr.toString(16)));
    T.check('flash MD5 checked by the stub for both regions', rom.md5.length === 2, rom.md5);
    T.check('chip went ROM -> reset into app afterwards', rom.resets[0] === 'rom' && rom.resets[rom.resets.length - 1] === 'app', rom.resets);
    T.check('success reported only after the library finished (MD5 line present)', /MD5 trên flash khớp file \(/.test(L) && /esptool: Hash of data verified/.test(L));
    T.check('ECU reported the new BUILD and the page confirmed it', /ECU đã khởi động bản vừa nạp \(BUILD/.test(L) && L.includes(FW_MD5.slice(0, 8)), L.split('\n').slice(-4));
    // the firmware prints EV:BOOT at the end of setup(); its first telemetry frame follows from loop()
    await page.waitForFunction(() => tele.fresh, null, { timeout: 1000 }).catch(() => {});
    const st = await page.evaluate(() => ({ open: !!port, proto: link.protoV2, fresh: tele.fresh, build: ecuBuildId, baud: window.__openOpts[window.__openOpts.length - 1].baudRate }));
    T.check('telemetry connection restored at 115200 with the new build', st.open && st.proto && st.fresh && st.build === FW_MD5.slice(0, 8) && st.baud === 115200, st);
    const bauds = await page.evaluate(() => window.__openOpts.map(o => o.baudRate));
    T.check('port sequence: dashboard 115200 -> ROM 115200 -> stub 921600 -> dashboard 115200', JSON.stringify(bauds) === JSON.stringify([115200, 115200, 921600, 115200]), bauds);
    const hb0 = await page.evaluate(() => link.hbCount);
    await sleep(1200);
    T.check('heartbeat running again', (await page.evaluate(() => link.hbCount)) > hb0);
    const n = (await tx(page)).length;
    await page.keyboard.press('Space');
    await sleep(400);
    T.check('E-stop works after flashing', (await tx(page)).slice(n).some(e => e.cmd === 'estop'));
    T.check('buttons unlocked again after flashing', await page.evaluate(() => !document.getElementById('startFwFlashBtn').disabled && !isFlashingInProgess));
    T.check('[A] no CSP violation, no page error, no dialog', log.csp.length === 0 && log.pageErrors.length === 0 && log.dialogs.length === 0 && (await page.evaluate(() => window.__csp.length)) === 0, log.csp.concat(log.pageErrors));
    await P.close();
  }

  // ---------- A2. engine stopped but hot (EGT 150 C): the restart after the flash is named as the operator's ----------
  {
    const P = await openPage({ server: { csp: 'task' } });
    const { page, log } = P;
    await connect(page);
    await page.evaluate(() => { window.__ecu.st.egt = 150; });
    await sleep(800);
    const first = await prepare(page);
    const second = await prepare(page);
    T.check('[A2] hot engine: the first click only warns, the second opens the confirm dialog', !first && second, { first, second });
    await flash(page);
    await page.waitForFunction(() => document.getElementById('bootBanner').classList.contains('show'), null, { timeout: 8000 }).catch(() => {});
    const bootUi = () => page.evaluate(() => ({ shown: document.getElementById('bootBanner').classList.contains('show'), text: document.getElementById('bootText').textContent,
      cool: getComputedStyle(document.getElementById('bootCoolBtn')).display !== 'none' }));
    let b = await bootUi();
    T.check('[A2] ECU restarted into the new firmware with the engine hot: red banner (last state) and cooling button as before', b.shown && /RST=POWERON/.test(b.text) && /EGT 150/.test(b.text) && b.cool, b);
    T.check('[A2] cause: restart asked by the operator (USB flash), not signal lines / supply / reset button',
      /Nguyên nhân: khởi động lại theo yêu cầu \(nạp firmware qua USB lúc /.test(b.text) && !/DTR\/RTS|nguồn chập chờn|Kiểm tra nguồn/.test(b.text), b.text);
    await page.evaluate(() => window.__ecu.emit('EV:BOOT|RST=POWERON|VER=8.0|PROTO=2|BUILD=' + window.__ecu.build));
    await sleep(300);
    b = await bootUi();
    T.check('[A2] a later restart: general cause list again', /Nguyên nhân có thể: mạch tự reset DTR\/RTS/.test(b.text) && /Kiểm tra nguồn \/ nhiễu/.test(b.text), b.text);
    T.check('[A2] no page error, no dialog', log.pageErrors.length === 0 && log.dialogs.length === 0, log.pageErrors);
    await P.close();
  }

  // ---------- B. invalid images: refused before the port is touched ----------
  {
    const P = await openPage({ server: { csp: 'task' } });
    const { page } = P;
    const bad = {
      'wrong magic': Buffer.concat([Buffer.from([0x00]), FW.subarray(1)]),
      'too small': FW.subarray(0, 60000),
      'too large': Buffer.concat([FW, Buffer.alloc(200000, 0xFF)]),
      'other chip (ESP32-S3 id 9)': (() => { const b = Buffer.from(FW); b[12] = 9; return b; })(),
      'no app descriptor (bootloader-like)': (() => { const b = Buffer.from(FW); b.writeUInt32LE(0x12345678, 32); return b; })(),
      'merged image (starts 0xFF)': Buffer.concat([Buffer.alloc(0x10000, 0xFF), FW]).subarray(0, 1300000)
    };
    for (const [name, buf] of Object.entries(bad)) {
      await page.evaluate(() => clearFwLog());
      const ps0 = await portState(page);
      await useCustom(page, buf);
      const shown = await prepare(page);
      await sleep(100);
      const L = await fwLog(page);
      T.check(`[${name}] refused with a reason, no confirm dialog, port untouched`, !shown && /File KHÔNG hợp lệ/.test(L) && JSON.stringify(await portState(page)) === JSON.stringify(ps0), L.split('\n').slice(-1)[0]);
      await page.evaluate(() => closeFlashConfirmModal());
    }
    // the server image (default source) is checked too
    await page.evaluate(() => { document.querySelector('input[name="fwSource"][value="default"]').checked = true; toggleFwSourceInput(); });
    await P.close();
    const P2 = await openPage({ server: { csp: 'task', fwBin: Buffer.concat([Buffer.from([0xE9]), Buffer.alloc(70000, 0x41)]) } });
    const ps0 = await portState(P2.page);
    const shown = await prepare(P2.page);
    T.check('[server image without app descriptor] refused, port untouched', !shown && /File KHÔNG hợp lệ/.test(await fwLog(P2.page)) && JSON.stringify(await portState(P2.page)) === JSON.stringify(ps0));
    await P2.close();
  }

  // ---------- C. refusal while the engine may be live ----------
  {
    const P = await openPage({ server: { csp: 'task' } });
    const { page } = P;
    await connect(page);
    const cases = [
      ['LIVE=1 (pump on)', () => { window.__ecu.st.pump = 1200; }],
      ['LIVE=1 reported, outputs off', () => { window.__ecu.fields = { LIVE: 1 }; }],
      ['LIVE=0 reported but ignition on', () => { window.__ecu.fields = { LIVE: 0 }; window.__ecu.st.ign = 1; }],
      ['purge running', () => { window.__ecu.fields = { PURGE: 1 }; }],
      ['stale telemetry', () => { window.__ecu.telemetry = false; }]
    ];
    for (const [name, fn] of cases) {
      await page.evaluate(fn);
      await sleep(name === 'stale telemetry' ? 2600 : 400);
      const ps0 = await portState(page);
      const shown = await prepare(page);
      await page.evaluate(async () => { await startWebSerialEraseFlash(); await startWebSerialEraseFlash(); });
      await sleep(200);
      const L = await fwLog(page);
      T.check(`[${name}] flash and erase refused, port untouched`, !shown && /bị từ chối/.test(L) && JSON.stringify(await portState(page)) === JSON.stringify(ps0) && !(await page.evaluate(() => isFlashingInProgess)), L.split('\n').slice(-1)[0]);
      await page.evaluate(() => { const e = window.__ecu; e.st.pump = 1000; e.st.ign = 0; e.fields = {}; e.telemetry = true; });
      await sleep(600);
    }
    // confirmed while stopped, engine starts before "XÁC NHẬN" -> refused at execution
    T.check('confirm dialog shown while stopped', await prepare(page));
    await page.evaluate(() => { window.__ecu.st.v1 = 1; });
    await sleep(400);
    const ps0 = await portState(page);
    T.check('confirm button disabled once LIVE=1', await page.evaluate(() => document.getElementById('flashConfirmGoBtn').disabled));
    await page.evaluate(async () => { await executeWebSerialFlash(); });
    T.check('direct executeWebSerialFlash() refused when LIVE=1, port untouched', JSON.stringify(await portState(page)) === JSON.stringify(ps0) && /bị từ chối/.test(await fwLog(page)));
    await page.evaluate(() => { window.__ecu.st.v1 = 0; });
    // demo mode (wait until telemetry reports LIVE=0, otherwise "Ngắt Kết Nối" asks for a second click)
    await page.waitForFunction(() => tele.fresh && tele.live === false, null, { timeout: 3000 });
    await page.evaluate(() => { closeFlashConfirmModal(); closeFirmwareModal(); });
    await page.click('#disconnectBtn');
    await sleep(300);
    await page.click('#simBtn');
    await sleep(300);
    const shownDemo = await prepare(page);
    T.check('refused in demo mode', !shownDemo && /Demo/.test((await fwLog(page)).split('\n').slice(-1)[0]));
    await P.close();
  }

  // ---------- D. library failures: error text, never a success line ----------
  for (const [beh, extra] of [['badmd5', {}], ['stall', { romStallAfter: 3 }], ['esp32s3', {}]]) {
    const P = await openPage({ server: { csp: 'task' }, ecu: Object.assign({ rom: beh }, extra) });
    const { page, log } = P;
    await connect(page);
    await prepare(page);
    let cancelTried = false;
    if (beh === 'badmd5') {
      // cancel during the write is refused (would corrupt the image)
      await page.evaluate(() => { window.__flashP = executeWebSerialFlash(); });
      await page.waitForFunction(() => fwJob && fwJob.stage === 'write', null, { timeout: 30000 });
      await page.evaluate(() => cancelWebSerialFlash());
      cancelTried = (await toasts(page)).some(t => /KHÔNG hủy được/.test(t));
      await page.waitForFunction(() => !isFlashingInProgess, null, { timeout: 60000, polling: 200 });
    } else await flash(page);
    // the fake chip boots 10 ms after EN rises (its own timer): wait for that event, not for wall-clock luck
    await page.waitForFunction(() => { const r = window.__rom.resets; return r.length && r[r.length - 1].mode === 'app'; }, null, { timeout: 1000 }).catch(() => {});
    const L = await fwLog(page);
    const ts = await toasts(page);
    const rom = await page.evaluate(() => ({ writes: window.__rom.writes.length, resets: window.__rom.resets.map(r => r.mode) }));
    const why = { badmd5: /MD5 trên flash KHÁC file/, stall: /THẤT BẠI: .*Timeout|THẤT BẠI/, esp32s3: /không phải ESP32/ }[beh];
    T.check(`[${beh}] failure reported with the reason`, /Nạp firmware THẤT BẠI/.test(L) && why.test(L), L.split('\n').filter(l => /THẤT BẠI/.test(l)));
    T.check(`[${beh}] no success line / success toast`, !SUCCESS_RE.test(L) && !ts.some(t => /Nạp firmware xong|THÀNH CÔNG/.test(t)), L.split('\n').filter(l => SUCCESS_RE.test(l)));
    if (beh === 'esp32s3') T.check('[esp32s3] nothing written to the wrong chip', rom.writes === 0, rom);
    else T.check(`[${beh}] operator warned the flash may be half-written`, /ghi dở/.test(L));
    if (beh === 'badmd5') T.check('[badmd5] cancel during the write refused with an explanation', cancelTried);
    const st = await page.evaluate(() => ({ open: !!port, busy: isFlashingInProgess }));
    T.check(`[${beh}] chip reset out of the bootloader and dashboard port reopened`, rom.resets[rom.resets.length - 1] === 'app' && st.open && !st.busy, { rom, st });
    T.check(`[${beh}] no page error`, log.pageErrors.length === 0 && log.csp.length === 0, log.pageErrors);
    await P.close();
  }

  // ---------- E. no bootloader answer: silent board (not connected) and chatty board (connected), in parallel; cancel ----------
  {
    const run = async (beh, connectFirst) => {
      const P = await openPage({ server: { csp: 'task' }, ecu: { rom: beh, telemetry: beh === 'chatty' } });
      const { page } = P;
      if (connectFirst) await connect(page);
      await prepare(page);
      const t0 = Date.now();
      await flash(page, 80000);
      const dt = (Date.now() - t0) / 1000;
      const L = await fwLog(page);
      const st = await page.evaluate(() => ({ open: !!port, fresh: tele.fresh, writes: window.__rom.writes.length, sync: window.__rom.ops.length }));
      await P.close();
      return { beh, dt, L, st };
    };
    const res = await Promise.all([run('silent', false), run('chatty', true)]);
    for (const r of res) {
      T.check(`[${r.beh}] clear "no bootloader" error after ${r.dt.toFixed(0)} s (<= 60 s), no success, nothing written`,
        /không vào được ROM bootloader/.test(r.L) && !SUCCESS_RE.test(r.L) && r.st.writes === 0 && r.dt <= 60, r.L.split('\n').filter(l => /THẤT BẠI/.test(l)));
    }
    const ch = res.find(r => r.beh === 'chatty');
    T.check('[chatty] telemetry connection restored afterwards', ch.st.open && ch.st.fresh, ch.st);
    const si = res.find(r => r.beh === 'silent');
    T.check('[silent, not connected] operator not told telemetry was restored', !/Đã mở lại cổng COM/.test(si.L));

    // cancel while waiting for the bootloader
    const P = await openPage({ server: { csp: 'task' }, ecu: { rom: 'silent', telemetry: false } });
    const { page } = P;
    await prepare(page);
    await page.evaluate(() => { window.__flashP = executeWebSerialFlash(); });
    await page.waitForFunction(() => fwJob && fwJob.stage === 'connect', null, { timeout: 10000 });
    await sleep(2500);
    const t0 = Date.now();
    await page.evaluate(() => cancelWebSerialFlash());
    await page.waitForFunction(() => !isFlashingInProgess, null, { timeout: 20000, polling: 100 });
    const dt = (Date.now() - t0) / 1000;
    const L = await fwLog(page);
    T.check(`cancel while connecting stops within ${dt.toFixed(1)} s (< 6 s), reports "đã hủy", no success`, dt < 6 && /đã hủy theo yêu cầu/.test(L) && !SUCCESS_RE.test(L), L.split('\n').slice(-3));
    T.check('cancel: port closed again (not left open by the library)', !(await page.evaluate(() => window.__port.isOpen)));
    await P.close();
  }

  // ---------- F. erase (second click), honest result ----------
  {
    const P = await openPage({ server: { csp: 'task' } });
    const { page } = P;
    await page.evaluate(async () => { await startWebSerialEraseFlash(); });
    T.check('erase needs a second click (nothing touched after the first)', (await portState(page)).opens === 0);
    await page.evaluate(async () => { await startWebSerialEraseFlash(); });
    const L = await fwLog(page);
    const rom = await page.evaluate(() => ({ erased: window.__rom.erased, mode: window.__ecu.mode }));
    T.check('erase done through the library, operator told the ECU now has NO firmware', rom.erased && /KHÔNG có bootloader/.test(L) && !/để nạp code mới|THÀNH CÔNG/.test(L), L.split('\n').slice(-3));
    await P.close();
  }

  // ---------- G. file:// : flasher refuses clearly (module scripts need http) ----------
  {
    const P = await openPage({ url: 'file://' + path.join(require('./lib').TOOLS, 'index.html') });
    const { page } = P;
    await useCustom(page, FW);
    T.check('[file://] valid image still gets to the confirm dialog', await prepare(page));
    await flash(page, 10000);
    const L = await fwLog(page);
    T.check('[file://] flasher refuses with "mở qua máy chủ", port untouched', /file:\/\//.test(L) && /THẤT BẠI/.test(L) && (await portState(page)).opens === 0, L.split('\n').slice(-2));
    await P.close();
  }
});
