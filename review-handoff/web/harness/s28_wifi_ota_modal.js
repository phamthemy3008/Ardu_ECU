// s28: Wi-Fi / OTA modal against the firmware OTA commands:
//  - opening reads the config (getcfg) and fills the URL; nothing is written;
//  - "Kiểm Tra Bản Mới" sends only "ota check" (URL untouched) or "set ota url <url>" then "ota check" (URL edited);
//    invalid / too long URL -> nothing sent;
//  - pending update: confirm sends "ota confirm"; ENGINE_HOT / EGT_INVALID refusals explained;
//    changing the URL while pending warns and the ECU's EV:OTA_CANCELED is explained;
//  - ArduinoOTA buttons send only "set ota on|off" and the default build's DISABLED answer is explained;
//    HTTP controls never send "set ota on";
//  - OTA_ERR reasons (REDIRECT exact text, HTTP_<code>, NOT_FIRMWARE) explained; live lock on the modal buttons.
const { openPage, connect, tx, Tester, sleep, visible, toasts } = require('./lib');

new Tester('s28').run(async (T) => {
  const P = await openPage({ server: { csp: 'task' } });
  const { page, log } = P;
  await connect(page);
  await sleep(600);
  const since = async (n) => (await tx(page)).slice(n).map(e => e.cmd).filter(c => c !== 'hb');
  const last = async (re) => (await toasts(page)).filter(t => re.test(t)).pop() || '';
  const mark = async () => (await tx(page)).length;

  let n = await mark();
  await page.click('#wifiConfigBtn');
  await sleep(500);
  T.check('open modal: only getcfg sent (read only)', JSON.stringify(await since(n)) === '["getcfg"]', await since(n));
  await page.click('#wifiTabBtn_ota');
  T.check('URL field filled from CONFIG_DATA', await page.inputValue('#otaHostInput') === 'https://ecu.example/firmware.bin');
  const labels = await page.evaluate(() => $('wifiConfigModal').textContent);
  T.check('modal texts: ota check / ota confirm / 30 s / 100 °C / 191 chars, no "Core 0"', /ota check/.test(labels) && /ota confirm/.test(labels) && /30 s/.test(labels) && /100 °C/.test(labels) && /191/.test(labels) && !/Core 0/i.test(labels));

  // check without editing the URL -> only "ota check"
  n = await mark();
  await page.click('#wifiTabContent_ota button:has-text("Kiểm Tra Bản Mới (HTTP OTA)")');
  await sleep(500);
  T.check('"Kiểm Tra Bản Mới" with the stored URL -> only "ota check"', JSON.stringify(await since(n)) === '["ota check"]', await since(n));
  T.check('default fake answer EV:OTA_ERR|NO_WIFI explained', /OTA: ECU chưa kết nối Wi-Fi/.test(await last(/^.?.?OTA:/)), await last(/OTA:/));

  // invalid URLs -> nothing sent
  for (const bad of ['ftp://x/firmware.bin', 'https://ecu.example/' + 'a'.repeat(180) + '.bin', 'https://ecu .example/f.bin']) {
    await page.fill('#otaHostInput', bad);
    n = await mark();
    await page.click('#wifiTabContent_ota button:has-text("Kiểm Tra Bản Mới (HTTP OTA)")');
    await sleep(300);
    T.check(`invalid URL (${bad.length} chars) -> nothing sent, warning shown`, (await since(n)).length === 0 && /URL OTA không hợp lệ/.test(await last(/URL OTA/)), await since(n));
  }

  // edited URL -> set ota url first, then ota check (same queue, in order)
  await page.fill('#otaHostInput', 'https://ecu.example/fw2/firmware.bin');
  n = await mark();
  await page.click('#wifiTabContent_ota button:has-text("Kiểm Tra Bản Mới (HTTP OTA)")');
  await sleep(600);
  const ed = await since(n);
  T.check('edited URL -> "set ota url <url>" then "ota check"', ed[0] === 'set ota url https://ecu.example/fw2/firmware.bin' && ed[1] === 'ota check' && ed.length === 2, ed);
  T.check('ECU stored the new URL (CONFIG_DATA echoed it back to the field)', await page.evaluate(() => window.__ecu.otaUrl) === 'https://ecu.example/fw2/firmware.bin' && await page.inputValue('#otaHostInput') === 'https://ecu.example/fw2/firmware.bin');
  n = await mark();
  await page.click('#wifiTabContent_ota button:has-text("Kiểm Tra Bản Mới (HTTP OTA)")');
  await sleep(400);
  T.check('second check with the URL unchanged -> only "ota check" again', JSON.stringify(await since(n)) === '["ota check"]', await since(n));

  // pending update -> confirm
  await page.evaluate(() => { window.__ecu.otaCheck = 'new'; });
  await page.click('#wifiTabContent_ota button:has-text("Kiểm Tra Bản Mới (HTTP OTA)")');
  await sleep(700);
  // verified check: the ECU only knows the file DIFFERS from the running build (never claims "newer")
  T.check('EV:OTA_NEW_VER -> announcement toast "KHÁC bản ECU đang chạy" (not "mới"), status PENDING in the modal',
    /Server có file firmware KHÁC bản ECU đang chạy/.test(await last(/firmware KHÁC/)) && !/FIRMWARE MỚI/.test(await last(/firmware KHÁC/)) && /PENDING/.test(await page.textContent('#otaModalStatus')), await last(/firmware/));
  T.check('pending dialog shown (engine stopped)', await visible(page, '#otaPendingModal'));
  // hot engine: ECU refuses the confirm with ENGINE_HOT
  await page.evaluate(() => { window.__ecu.st.egt = 150; });
  await sleep(300);
  n = await mark();
  await page.click('#otaConfirmBtn');
  await sleep(300);
  T.check('hot engine (EGT 150, PURGE=0): first confirm click only warns with the reason, nothing sent',
    JSON.stringify(await since(n)) === '[]' && /Máy còn nóng - nạp firmware sẽ khởi động lại ECU/.test(await last(/Máy còn nóng/)), await since(n));
  await page.click('#otaConfirmBtn');
  await sleep(500);
  T.check('second click -> exactly "ota confirm"', JSON.stringify(await since(n)) === '["ota confirm"]', await since(n));
  T.check('ENGINE_HOT refusal of ota confirm explained (cool down, 30 s)', /TỪ CHỐI "ota confirm".*còn nóng.*30 s/.test(await last(/TỪ CHỐI/)), await last(/TỪ CHỐI/));
  await page.evaluate(() => { window.__ecu.emit('ERR:REFUSED|EGT_INVALID|ota confirm'); });
  await sleep(300);
  T.check('EGT_INVALID refusal of ota confirm explained', /TỪ CHỐI "ota confirm".*EGT không hợp lệ.*nguội/.test(await last(/TỪ CHỐI/)), await last(/TỪ CHỐI/));
  await page.evaluate(() => { window.__ecu.st.egt = 25; });

  // URL change while pending: warning + ECU cancels
  await page.evaluate(() => { window.__ecu.otaPending = true; window.__ecu.fields.OTA = 'PENDING_25S'; otaPrompt.dismissed = true; });
  await sleep(400);
  await page.fill('#otaHostInput', 'https://ecu.example/fw3/firmware.bin');
  n = await mark();
  await page.click('#wifiTabContent_ota button:has-text("Kiểm Tra Bản Mới (HTTP OTA)")');
  await sleep(700);
  T.check('URL change while PENDING: warning that it cancels the pending update', /HỦY bản cập nhật đang chờ/.test(await last(/HỦY bản cập nhật/)));
  T.check('ECU EV:OTA_CANCELED explained (incl. URL change)', /Cập nhật OTA đã hủy.*URL OTA vừa đổi/.test(await last(/đã hủy/)), await last(/hủy/));
  T.check('commands: set ota url then ota check', (await since(n))[0] === 'set ota url https://ecu.example/fw3/firmware.bin' && (await since(n))[1] === 'ota check', await since(n));
  await page.evaluate(() => { window.__ecu.otaCheck = ''; window.__ecu.otaPending = false; window.__ecu.fields.OTA = 'OFF'; });
  await sleep(400);

  // too long URL echoed by the ECU as RANGE (e.g. other client) -> explained
  await page.evaluate(() => { window.__ecu.emit('ERR:REFUSED|RANGE|set ota host'); });
  await sleep(300);
  T.check('RANGE on set ota host -> "URL OTA quá dài (tối đa 191 ký tự)"', /URL OTA quá dài \(tối đa 191 ký tự\)/.test(await last(/TỪ CHỐI/)), await last(/TỪ CHỐI/));

  // ArduinoOTA
  n = await mark();
  await page.click('button:has-text("Bật ArduinoOTA (LAN)")');
  await sleep(500);
  T.check('ArduinoOTA on -> only "set ota on" (no URL, no check)', JSON.stringify(await since(n)) === '["set ota on"]', await since(n));
  T.check('DISABLED answer -> ArduinoOTA not in this firmware text', /ArduinoOTA .*không có trong bản firmware này/.test(await last(/TỪ CHỐI "set ota"/)), await last(/TỪ CHỐI/));
  n = await mark();
  await page.click('button:has-text("Tắt ArduinoOTA")');
  await sleep(400);
  T.check('ArduinoOTA off -> only "set ota off"', JSON.stringify(await since(n)) === '["set ota off"]', await since(n));
  const all = (await tx(page)).map(e => e.cmd);
  T.check('no "set ota on" except from the ArduinoOTA button, no "set ota check"/"set ota confirm"', all.filter(c => c === 'set ota on').length === 1 && !all.some(c => /^set ota (check|confirm)/.test(c)), all.filter(c => /ota/.test(c)));

  // OTA_ERR reasons
  const errs = [['REDIRECT', 'URL OTA đang bị chặn bởi trang đăng nhập — cần rule bypass cho /firmware.bin'], ['HTTP_404', 'server trả mã HTTP 404'], ['NOT_FIRMWARE', 'không phải file firmware']];
  for (const [why, txt] of errs) {
    await page.evaluate((w) => window.__ecu.emit('EV:OTA_ERR|' + w), why);
    await sleep(250);
    T.check('EV:OTA_ERR|' + why + ' explained', (await last(/^.?.?OTA:/)).includes(txt), await last(/OTA:/));
  }

  // live lock: modal buttons refused locally while LIVE=1
  await page.evaluate(() => { window.__ecu.st.start = 1300; });
  await sleep(500);
  n = await mark();
  await page.click('#wifiTabContent_ota button:has-text("Kiểm Tra Bản Mới (HTTP OTA)")', { force: true });
  await page.click('button:has-text("Bật ArduinoOTA (LAN)")', { force: true });
  await sleep(400);
  T.check('engine live: OTA check / ArduinoOTA buttons send nothing', (await since(n)).every(c => !/ota/.test(c)), await since(n));
  await page.evaluate(() => { window.__ecu.st.start = 1000; });
  T.check('no page errors, no blocking dialogs', log.pageErrors.length === 0 && log.errors.length === 0 && log.dialogs.length === 0, log.pageErrors.concat(log.errors));
  await P.close();
});
