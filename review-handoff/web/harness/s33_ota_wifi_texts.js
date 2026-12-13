// s33: OTA / Wi-Fi texts and paths against the firmware's lines:
//  - every EV:OTA_ERR token of the firmware explained (NO_MD5, CHANGED, NETWORK, TOO_BIG, NOT_FIRMWARE, FLASH,
//    HTTP_<code>); an unknown token is shown as "Lỗi OTA: <TOKEN>"; "HTTP OTA: SUCCESS ..." -> success toast;
//  - EV:OTA_NEW_VER (MD5 checked) / EV:OTA_NEW_VER|UNVERIFIED / PENDING without a seen check -> distinct dialog texts,
//    the announcement never claims "newer";
//  - "ota check" / "ota confirm" refused EGT_INVALID while telemetry shows EGT invalid -> the next click warns, the one
//    after sends "... force"; ENGINE_HOT never leads to "force"; the page never sends anything on its own;
//  - ECU without OTA URL -> hint box; "Dùng máy chủ này" sends "set ota url <this server>/firmware.bin" only on click
//    (never while LIVE=1, also when called directly); page served from a loopback host -> warning that the ECU cannot
//    reach that address;
//  - WIFISCAN names with %XX (PROTO=2) decoded for display and sent byte-exact by "set wifi"; names outside ASCII or
//    with '"' are not taken; old firmware: names shown as received;
//  - "set wifi" with a double space in the quoted SSID / password is sent unchanged (CRC over the exact text), the
//    password never appears in the console; non-ASCII SSID / password not sent;
//  - "WIFI: connect timeout" -> Wi-Fi chip "KHÔNG KẾT NỐI ĐƯỢC" with the reason; CONNECTING / OFF shown in Vietnamese;
//    that state ends with a new attempt, with "WIFI: Disconnected" (set wifi off) and with EV:BOOT;
//  - restart (RST=SW) after a confirmed OTA update with the engine stopped but hot: same red banner and cooling button,
//    the cause names the confirmed update; only for that restart, not after "No update pending", not for RST=POWERON;
//    a USB-flash request ends with a connect made by the operator; the update button names the requested update, a
//    refusal / EV:OTA_ERR / EV:OTA_CANCELED / EV:OTA_NO_NEW_VER or a request older than 3 minutes gives the general
//    cause list, the "EGT after the restart above 100 C" banner names the cause too.
const { openPage, connect, tx, Tester, sleep, visible, toasts } = require('./lib');

const OTA_CHECK_BTN = '#wifiTabContent_ota button:has-text("Kiểm Tra Bản Mới (HTTP OTA)")';

new Tester('s33').run(async (T) => {
  const P = await openPage({ server: { csp: 'task' } });
  const { page, log, srv } = P;
  await connect(page);
  await sleep(600);
  const mark = async () => (await tx(page)).length;
  const since = async (n) => (await tx(page)).slice(n).map(e => e.cmd).filter(c => c !== 'hb');
  const sinceRaw = async (n) => (await tx(page)).slice(n).filter(e => e.cmd !== 'hb').map(e => ({ raw: e.raw, crcOk: e.crcOk }));
  const last = async (re) => (await toasts(page)).filter(t => re.test(t)).pop() || '';
  const emit = (lines) => page.evaluate((ls) => ls.forEach(l => window.__ecu.emit(l)), [].concat(lines));
  const clearToasts = () => page.evaluate(() => { document.getElementById('toastContainer').textContent = ''; });
  const otaOff = async () => { await page.evaluate(() => { const e = window.__ecu; e.otaPending = false; e.fields.OTA = 'OFF'; e.otaCheck = ''; }); await sleep(400); };

  // ---------------- OTA_ERR tokens (firmware writes "HTTP OTA: <msg>" and the EV line together) ----------------
  const errs = [
    ['NO_MD5', /OTA: server không gửi mã kiểm tra \(x-MD5\).*có thể là bản CŨ hơn.*firmware đang chạy không đổi/],
    ['CHANGED', /OTA: file trên server đã đổi so với lúc kiểm tra.*Kiểm Tra Bản Mới.*firmware đang chạy không đổi/],
    ['NETWORK', /OTA: lỗi mạng: không kết nối được server OTA hoặc tải file bị ngắt/],
    ['TOO_BIG', /OTA: file firmware lớn hơn vùng OTA của ECU \(không đủ chỗ\)/],
    ['NOT_FIRMWARE', /OTA: server trả về thứ không phải file firmware ESP32/],
    ['FLASH', /OTA: lỗi ghi \/ xóa \/ đọc \/ kích hoạt bộ nhớ flash của ECU.*nạp qua USB/],
    ['HTTP_404', /OTA: server trả mã HTTP 404 \(không có file ở URL này\) — không cập nhật/],
    ['HTTP_503', /OTA: server trả mã HTTP 503 — không cập nhật, firmware đang chạy không đổi/],
    ['SOMETHING_NEW', /Lỗi OTA: SOMETHING_NEW \(mã lạ từ ECU\)/],
  ];
  for (const [tok, re] of errs) {
    await emit(['HTTP OTA: update FAILED - running firmware unchanged.', 'EV:OTA_ERR|' + tok]);
    await sleep(200);
    T.check('EV:OTA_ERR|' + tok + ' explained', re.test(await last(/OTA/)), await last(/OTA/));
  }
  await emit('HTTP OTA: SUCCESS - new firmware written and verified (MD5 0123456789abcdef0123456789abcdef). Rebooting...');
  await sleep(200);
  T.check('success line with MD5 -> "đã ghi và kiểm tra đúng MD5 (01234567…)"', /✅ OTA: firmware mới đã ghi và kiểm tra đúng MD5 \(01234567…\) — ECU đang khởi động lại/.test(await last(/✅ OTA/)), await last(/OTA/));
  await emit('HTTP OTA: SUCCESS - new firmware written and verified (MD5 none, image checks only). Rebooting...');
  await sleep(200);
  T.check('success line without MD5 -> "chỉ kiểm tra cấu trúc file"', /✅ OTA: firmware mới đã ghi \(chỉ kiểm tra cấu trúc file — server không gửi MD5\)/.test(await last(/✅ OTA/)), await last(/OTA/));

  // ---------------- pending dialog: verified / unverified / unknown ----------------
  await page.click('#wifiConfigBtn');
  await sleep(500);
  await page.click('#wifiTabBtn_ota');
  await page.evaluate(() => { window.__ecu.otaCheck = 'new'; });
  await clearToasts();
  await page.click(OTA_CHECK_BTN);
  await sleep(700);
  const dlg = async () => page.evaluate(() => ({ shown: document.getElementById('otaPendingModal').style.display === 'flex', title: $('otaPendingTitle').textContent, text: $('otaPendingText').textContent, btn: $('otaConfirmBtn').textContent }));
  let d = await dlg();
  T.check('EV:OTA_NEW_VER: dialog says the server file DIFFERS (MD5 checked), not "newer"', d.shown && /KHÁC BẢN ĐANG CHẠY/.test(d.title) && /đã kiểm MD5/.test(d.text) && /không biết file đó mới hơn hay cũ hơn/.test(d.text) && !/MỚI/.test(d.title), d);
  T.check('EV:OTA_NEW_VER toast: "KHÁC bản ECU đang chạy", no "FIRMWARE MỚI"', /Server có file firmware KHÁC bản ECU đang chạy \(đã kiểm MD5/.test(await last(/firmware/)) && !(await toasts(page)).some(t => /FIRMWARE MỚI/.test(t)), await last(/firmware/));
  let n = await mark();
  await page.click('button[onclick="cancelOtaCmd()"]');
  await sleep(300);
  T.check('cancel sends "ota cancel"', JSON.stringify(await since(n)) === '["ota cancel"]', await since(n));
  await otaOff();
  await page.evaluate(() => { window.__ecu.otaCheck = 'unverified'; });
  await clearToasts();
  await page.click(OTA_CHECK_BTN);
  await sleep(700);
  d = await dlg();
  T.check('EV:OTA_NEW_VER|UNVERIFIED: dialog "CHƯA XÁC MINH", may be OLDER', d.shown && /CHƯA XÁC MINH/.test(d.title) && /CÓ THỂ LÀ BẢN CŨ HƠN/.test(d.text), d);
  T.check('UNVERIFIED toast warns (no x-MD5, may be older)', /CHƯA XÁC MINH \(không gửi mã kiểm tra x-MD5\).*CÓ THỂ LÀ BẢN CŨ HƠN/.test(await last(/CHƯA XÁC MINH/)), await last(/firmware/));
  await page.click('button[onclick="cancelOtaCmd()"]');
  await sleep(200);
  await otaOff();
  // PENDING reported by telemetry without a check result seen by the page (e.g. the ECU's automatic check)
  await page.evaluate(() => { window.__ecu.otaPending = true; window.__ecu.fields.OTA = 'PENDING_25S'; });
  await sleep(500);
  d = await dlg();
  T.check('PENDING without a seen check: neutral dialog (not known whether MD5-verified)', d.shown && /CHỜ XÁC NHẬN/.test(d.title) && /không biết file đã được xác minh MD5 hay chưa/.test(d.text), d);
  await page.click('button[onclick="cancelOtaCmd()"]');
  await sleep(200);
  await otaOff();

  // ---------------- force: only after EGT_INVALID, second click, never automatic ----------------
  await page.evaluate(() => { window.__ecu.egtInvalid = true; window.__ecu.otaCheck = 'new'; });
  await sleep(500);
  n = await mark();
  await clearToasts();
  await page.click(OTA_CHECK_BTN);
  await sleep(1500);
  T.check('EGT invalid: "ota check" refused EGT_INVALID, explained with the force hint; nothing else sent',
    JSON.stringify(await since(n)) === '["ota check"]' && /TỪ CHỐI "ota check".*EGT không hợp lệ.*"ota check force"/.test(await last(/TỪ CHỐI/)), { cmds: await since(n), t: await last(/TỪ CHỐI/) });
  n = await mark();
  await page.click(OTA_CHECK_BTN);
  await sleep(300);
  T.check('next click only warns (EGT KHÔNG HỢP LỆ, bấm lại), nothing sent', (await since(n)).length === 0 && /EGT KHÔNG HỢP LỆ: ECU không biết động cơ đã nguội chưa.*bấm lại lần nữa trong 5 giây/.test(await last(/EGT KHÔNG HỢP LỆ/)), await since(n));
  await page.click(OTA_CHECK_BTN);
  await sleep(700);
  T.check('second click sends exactly "ota check force"', JSON.stringify(await since(n)) === '["ota check force"]', await since(n));
  d = await dlg();
  T.check('pending dialog after the forced check', d.shown, d);
  n = await mark();
  await page.click('#otaConfirmBtn');
  await sleep(700);
  d = await dlg();
  T.check('"ota confirm" refused EGT_INVALID -> dialog back with the force button label', JSON.stringify(await since(n)) === '["ota confirm"]' && d.shown && /ota confirm force/.test(d.btn), { cmds: await since(n), d });
  n = await mark();
  await page.click('#otaConfirmBtn');
  await sleep(300);
  T.check('force confirm: first click only warns', (await since(n)).length === 0 && /EGT KHÔNG HỢP LỆ/.test(await last(/EGT KHÔNG HỢP LỆ/)), await since(n));
  await page.click('#otaConfirmBtn');
  await sleep(500);
  T.check('second click sends exactly "ota confirm force"', JSON.stringify(await since(n)) === '["ota confirm force"]', await since(n));
  await sleep(1200);
  T.check('nothing sent on its own after the force sequence', (await since(n)).length === 1, await since(n));
  await page.evaluate(() => { const e = window.__ecu; e.egtInvalid = false; e.fields.OTA = 'OFF'; e.otaPending = false; e.otaCheck = ''; });
  await sleep(400);
  // ENGINE_HOT (EGT valid > 100 C): never "force"
  await page.evaluate(() => { window.__ecu.st.egt = 150; });
  await sleep(400);
  n = await mark();
  await page.click(OTA_CHECK_BTN);
  await sleep(500);
  T.check('ENGINE_HOT refusal of ota check explained (wait until EGT <= 100 °C)', /TỪ CHỐI "ota check".*còn nóng.*EGT ≤ 100 °C/.test(await last(/TỪ CHỐI/)), await last(/TỪ CHỐI/));
  await page.click(OTA_CHECK_BTN);
  await sleep(500);
  await page.click(OTA_CHECK_BTN);
  await sleep(500);
  T.check('hot engine: repeated clicks send plain "ota check" only, never "force"', (await since(n)).every(c => c === 'ota check') && (await since(n)).length === 3, await since(n));
  await page.evaluate(() => { window.__ecu.st.egt = 25; });
  await sleep(400);

  // ---------------- ECU without OTA URL ----------------
  await page.evaluate(() => { window.__ecu.otaUrl = ''; });
  await page.click('button[onclick="closeWifiModal()"]').catch(() => page.evaluate(() => closeWifiModal()));
  await sleep(200);
  n = await mark();
  await page.click('#wifiConfigBtn');
  await sleep(600);
  await page.click('#wifiTabBtn_ota');
  const thisUrl = srv.origin + '/firmware.bin';
  T.check('empty OTA_URL: hint box asks for YOUR server (x-MD5), button "Dùng máy chủ này" shown', await visible(page, '#otaNoUrlBox') && await visible(page, '#otaUseServerBtn') &&
    /máy chủ <?b?>?của bạn/i.test(await page.textContent('#otaNoUrlBox')) && /x-MD5/.test(await page.textContent('#otaNoUrlBox')) && (await page.textContent('#otaThisServerUrl')) === thisUrl, await page.textContent('#otaNoUrlBox'));
  T.check('placeholder names no host ("<máy chủ của bạn>")', /<máy chủ của bạn>/.test(await page.getAttribute('#otaHostInput', 'placeholder')));
  T.check('opening the dialog sent only getcfg (no URL written on its own)', JSON.stringify(await since(n)) === '["getcfg"]', await since(n));
  await page.click(OTA_CHECK_BTN);
  await sleep(500);
  T.check('EV:OTA_ERR|NO_URL: asks for YOUR server and points at "Dùng máy chủ này"', /OTA: ECU chưa có URL OTA — nhập URL file firmware trên máy chủ CỦA BẠN \(máy chủ cần gửi header x-MD5.*Dùng máy chủ này/.test(await last(/URL OTA/)), await last(/OTA/));
  const lbBox = await page.evaluate(() => { const e = document.getElementById('otaLoopbackWarn'); return { shown: !!e && e.offsetParent !== null, text: e ? e.textContent : '' }; });
  n = await mark();
  await page.click('#otaUseServerBtn');
  await sleep(500);
  const useCmds = await since(n);
  T.check('"Dùng máy chủ này" sends exactly "set ota url <this server>/firmware.bin"', useCmds[0] === 'set ota url ' + thisUrl && useCmds.length >= 1 && !useCmds.some(c => /ota (check|confirm)/.test(c)), useCmds);
  T.check('ECU stored that URL', await page.evaluate(() => window.__ecu.otaUrl) === thisUrl);
  // the harness serves the page from 127.0.0.1: the ECU cannot reach that address -> clear warning next to the button
  // (shown with the hint box, before the click) and in the toast
  T.check('page served from a loopback address: warning next to "Dùng máy chủ này" (ECU cannot reach localhost / 127.x / ::1)',
    lbBox.shown && /ECU KHÔNG truy cập được địa chỉ đó/.test(lbBox.text) && /ECU KHÔNG truy cập được địa chỉ đó/.test(await last(/Đã gửi URL OTA/)),
    { box: lbBox, toast: await last(/Đã gửi URL OTA/) });
  const lb = await page.evaluate(() => typeof isLoopbackHost !== 'function' ? 'isLoopbackHost missing' : ['localhost', '127.0.0.1', '127.8.9.10', '[::1]', 'app.localhost', '[::ffff:7f00:1]', 'ecu.example', '192.168.1.20', '10.0.0.5', '[fe80::1]', 'localhost.example.com', '128.0.0.1', 'localhost.', 'LocalHost.', 'app.localhost.', '0.0.0.0', '127.0.0.1.', 'localhost.example.com.', '0.0.0.1', 'ecu.example.'].map(isLoopbackHost));
  T.check('loopback hosts recognised (localhost, 127.0.0.0/8, ::1, also with a trailing dot, 0.0.0.0), LAN / public hosts not', JSON.stringify(lb) === JSON.stringify([true, true, true, true, true, true, false, false, false, false, false, false, true, true, true, true, true, false, false, false]), lb);
  // the function itself refuses while the engine is live (not only the locked button)
  await page.evaluate(() => { window.__ecu.st.start = 1300; });
  await sleep(500);
  n = await mark();
  await page.evaluate(() => useThisServerOta());
  await sleep(400);
  T.check('useThisServerOta() called directly while LIVE=1 -> nothing sent, live-lock text', (await since(n)).length === 0 && /Đặt URL OTA/.test(await last(/Đặt URL OTA/)), { sent: await since(n), t: await last(/Đặt URL OTA/) });
  await page.evaluate(() => { window.__ecu.st.start = 1000; window.__ecu.st.purge = 0; });
  await sleep(1800);

  // ---------------- WIFISCAN %XX (PROTO=2) ----------------
  await page.click('#wifiTabBtn_wifi').catch(() => {});
  await page.evaluate(() => { window.__ecu.wifiScan = 'WIFISCAN: Caf%C3%A9,-60,SEC|My%25Net%7C2%2C5G,-70,OPEN| Lab  Net ,-80,SEC|Quo"te,-75,SEC|Bell%07,-82,SEC'; });
  await page.click('button[onclick="scanWifiCmd()"]');
  await sleep(500);
  const names = await page.evaluate(() => Array.from(document.querySelectorAll('#wifiScanList > div b')).map(b => b.textContent));
  T.check('scan list decoded: Café, My%Net|2,5G, " Lab  Net ", Quo"te, Bell + U+FFFD (control byte)', JSON.stringify(names) === JSON.stringify(['Café', 'My%Net|2,5G', ' Lab  Net ', 'Quo"te', 'Bell�']), names);
  const pick = async (i) => { await page.evaluate((k) => document.querySelectorAll('#wifiScanList > div')[k].click(), i); await sleep(200); };
  await page.fill('#wifiSsidInput', '');
  await pick(0);
  T.check('non-ASCII name (Café) not taken, warning shown', (await page.inputValue('#wifiSsidInput')) === '' && /ngoài ASCII/.test(await last(/Tên Wi-Fi/)), await last(/Wi-Fi/));
  await pick(3);
  T.check('name with " not taken, warning shown', (await page.inputValue('#wifiSsidInput')) === '' && /dấu "/.test(await last(/Tên Wi-Fi/)), await last(/Wi-Fi/));
  await pick(1);
  T.check('decoded name filled byte-exact', (await page.inputValue('#wifiSsidInput')) === 'My%Net|2,5G');
  await page.fill('#wifiPassInput', 'pa  ss');
  n = await mark();
  await page.click('button[onclick="saveWifiConfig()"]');
  await sleep(500);
  let raws = await sinceRaw(n);
  T.check('"set wifi" sends the decoded name and the password unchanged, CRC ok', raws.length >= 1 && /^set wifi My%Net\|2,5G pa {2}ss#[0-9A-F]{2}$/.test(raws[0].raw) && raws[0].crcOk === true, raws);
  await pick(2);
  T.check('name with leading / double / trailing spaces filled exactly', (await page.inputValue('#wifiSsidInput')) === ' Lab  Net ');
  await page.fill('#wifiPassInput', 'a b  c');
  n = await mark();
  await page.click('button[onclick="saveWifiConfig()"]');
  await sleep(500);
  raws = await sinceRaw(n);
  T.check('picked name sent quoted with every space, password with its double space', raws.length >= 1 && /^set wifi " Lab  Net " a b {2}c#[0-9A-F]{2}$/.test(raws[0].raw) && raws[0].crcOk === true, raws);
  // typed name (not picked): trimmed, inner spaces kept
  await page.fill('#wifiSsidInput', '  Home  AP ');
  await page.fill('#wifiPassInput', 'x  y');
  n = await mark();
  await page.click('button[onclick="saveWifiConfig()"]');
  await sleep(500);
  raws = await sinceRaw(n);
  T.check('typed SSID "Home  AP" + password "x  y" sent unchanged inside (CRC ok)', raws.length >= 1 && /^set wifi "Home {2}AP" x {2}y#[0-9A-F]{2}$/.test(raws[0].raw) && raws[0].crcOk === true, raws);
  const cons = await page.evaluate(() => consoleText('console'));
  T.check('passwords never shown in the console (page log and ECU echo masked)', !/pa {2}ss|a b {2}c|x {2}y/.test(cons) && /set wifi "Home {2}AP" \*\*\*\*/.test(cons), cons.split('\n').filter(l => /set wifi/.test(l)).slice(-4));
  for (const [ssid, pass] of [['Café', 'pw'], ['Home', 'mật khẩu']]) {
    await page.fill('#wifiSsidInput', ssid);
    await page.fill('#wifiPassInput', pass);
    n = await mark();
    await page.click('button[onclick="saveWifiConfig()"]');
    await sleep(300);
    T.check(`non-ASCII ${ssid === 'Café' ? 'SSID' : 'password'} -> nothing sent, warning`, (await since(n)).length === 0 && /ngoài ASCII/.test(await last(/ASCII/)), await since(n));
  }

  // ---------------- Wi-Fi chip ----------------
  await page.evaluate(() => { window.__ecu.fields.WIFI = 'CONNECTING'; });
  await sleep(400);
  T.check('WIFI=CONNECTING -> "ĐANG KẾT NỐI…"', (await page.textContent('#wifiVal')) === 'ĐANG KẾT NỐI…');
  // the firmware is in the OFF state when it prints the time-out line (no CONNECTING frame after it)
  await page.evaluate(() => { window.__ecu.fields.WIFI = 'OFF'; window.__ecu.emit('WIFI: connect timeout'); });
  await sleep(400);
  T.check('"WIFI: connect timeout" -> chip "KHÔNG KẾT NỐI ĐƯỢC" + reason in the title and a toast',
    (await page.textContent('#wifiVal')) === 'KHÔNG KẾT NỐI ĐƯỢC' && /ngừng thử lại/.test(await page.getAttribute('#wifiBadge', 'title')) && /Wi-Fi: ECU không kết nối được Wi-Fi trong thời gian chờ/.test(await last(/Wi-Fi:/)),
    { chip: await page.textContent('#wifiVal'), title: await page.getAttribute('#wifiBadge', 'title') });
  await page.evaluate(() => { window.__ecu.fields.WIFI = 'CONNECTING'; });
  await sleep(300);
  await page.evaluate(() => { window.__ecu.fields.WIFI = 'OFF'; });
  await sleep(300);
  T.check('after a new attempt, plain OFF -> "TẮT"', (await page.textContent('#wifiVal')) === 'TẮT');
  // the "could not connect" state ends when the operator switches Wi-Fi off and when the ECU boots again
  await emit('WIFI: connect timeout');
  await sleep(400);
  T.check('time-out again -> "KHÔNG KẾT NỐI ĐƯỢC"', (await page.textContent('#wifiVal')) === 'KHÔNG KẾT NỐI ĐƯỢC');
  // other WIFI: lines of the firmware ("wifi scan", "wifi status") do not end that state
  await emit('WIFI: Starting async scan...');
  await emit('WIFI: DISCONNECTED');
  await sleep(400);
  T.check('other "WIFI: ..." lines (scan start, "wifi status" -> "WIFI: DISCONNECTED") keep "KHÔNG KẾT NỐI ĐƯỢC" and its reason', (await page.textContent('#wifiVal')) === 'KHÔNG KẾT NỐI ĐƯỢC' && /ngừng thử lại/.test(await page.getAttribute('#wifiBadge', 'title')),
    { chip: await page.textContent('#wifiVal'), title: await page.getAttribute('#wifiBadge', 'title') });
  await emit('WIFI: Disconnected & saved.');
  await sleep(400);
  T.check('"WIFI: Disconnected & saved." (set wifi off) with WIFI=OFF -> "TẮT", no time-out reason', (await page.textContent('#wifiVal')) === 'TẮT' && !/ngừng thử lại/.test(await page.getAttribute('#wifiBadge', 'title')),
    { chip: await page.textContent('#wifiVal'), title: await page.getAttribute('#wifiBadge', 'title') });
  await emit('WIFI: connect timeout');
  await sleep(400);
  await emit('EV:BOOT|RST=POWERON|VER=8.0|PROTO=2|BUILD=deadbeef');
  await sleep(600);
  T.check('EV:BOOT after a time-out, WIFI=OFF -> "TẮT"', (await page.textContent('#wifiVal')) === 'TẮT', await page.textContent('#wifiVal'));
  T.check('no page errors, no blocking dialogs', log.pageErrors.length === 0 && log.errors.length === 0 && log.dialogs.length === 0, log.pageErrors.concat(log.errors));
  await P.close();

  // ---------------- old firmware: WIFISCAN names shown as received ----------------
  const Q = await openPage({ server: { csp: 'task' }, ecu: { oldFw: true } });
  await connect(Q.page, { waitProto: false });
  await sleep(800);
  await Q.page.evaluate(() => { window.__ecu.emit('WIFISCAN: Caf%C3%A9,-60,SEC|Lab,-70,OPEN'); });
  await sleep(300);
  const oldNames = await Q.page.evaluate(() => Array.from(document.querySelectorAll('#wifiScanList > div b')).map(b => b.textContent));
  T.check('old firmware (no PROTO=2): %XX not decoded', JSON.stringify(oldNames) === JSON.stringify(['Caf%C3%A9', 'Lab']), oldNames);
  await Q.close();

  // ---------------- restart after "ota confirm" with the engine stopped but hot ----------------
  // The firmware restarts with ESP.restart() (EV:BOOT RST=SW) after "HTTP OTA: SUCCESS"; the boot banner and the cooling
  // button stay as for any hot restart, the cause names the update the operator confirmed.
  const R = await openPage({ server: { csp: 'task' } });
  const rp = R.page;
  await connect(rp);
  const bootUi = () => rp.evaluate(() => ({ shown: document.getElementById('bootBanner').classList.contains('show'), text: document.getElementById('bootText').textContent,
    cool: getComputedStyle(document.getElementById('bootCoolBtn')).display !== 'none' }));
  const rEmit = (lines) => rp.evaluate((ls) => ls.forEach(l => window.__ecu.emit(l)), [].concat(lines));
  const OTA_OK = 'HTTP OTA: SUCCESS - new firmware written and verified (MD5 0123456789abcdef0123456789abcdef). Rebooting...';
  await rp.click('#advCmdBox > summary');
  await rp.evaluate(() => { const e = window.__ecu; e.st.egt = 150; e.otaPending = true; e.fields.OTA = 'PENDING_30S'; });
  await sleep(800);
  const r0 = (await tx(rp)).length;
  await rp.fill('#advCmdInput', 'ota confirm force');
  await rp.press('#advCmdInput', 'Enter');
  await sleep(200);
  await rp.press('#advCmdInput', 'Enter');
  await sleep(400);
  T.check('hot engine: typed "ota confirm force" sent after the second Enter', (await tx(rp)).slice(r0).filter(e => e.cmd === 'ota confirm force').length === 1);
  await rEmit([OTA_OK, 'EV:BOOT|RST=SW|VER=8.0|PROTO=2|BUILD=deadbeef']);
  await sleep(400);
  let bu = await bootUi();
  T.check('restart after the confirmed update, engine hot: red banner (RST=SW, last state) and cooling button as before', bu.shown && /RST=SW/.test(bu.text) && /EGT 150/.test(bu.text) && bu.cool, bu);
  T.check('cause: restart asked by the operator ("ota confirm force"), not signal lines / supply / reset button',
    /Nguyên nhân: khởi động lại theo yêu cầu \(lệnh "ota confirm force" lúc /.test(bu.text) && !/DTR\/RTS|nguồn chập chờn|Kiểm tra nguồn/.test(bu.text), bu.text);
  // the request counts once: the next restart gets the general cause list
  await rEmit('EV:BOOT|RST=SW|VER=8.0|PROTO=2|BUILD=deadbeef');
  await sleep(300);
  bu = await bootUi();
  T.check('next restart without a request: general cause list again', /Nguyên nhân có thể: mạch tự reset DTR\/RTS/.test(bu.text) && /Kiểm tra nguồn \/ nhiễu/.test(bu.text), bu.text);
  // "ota confirm" answered "No update pending to confirm." (nothing restarts): a later restart is not the requested one
  await rp.evaluate(() => { const e = window.__ecu; e.otaPending = false; e.fields.OTA = 'OFF'; });
  await rp.fill('#advCmdInput', 'ota confirm force');
  await rp.press('#advCmdInput', 'Enter');
  await sleep(200);
  await rp.press('#advCmdInput', 'Enter');
  await sleep(400);
  await rEmit('EV:BOOT|RST=SW|VER=8.0|PROTO=2|BUILD=deadbeef');
  await sleep(300);
  bu = await bootUi();
  T.check('"ota confirm" answered "No update pending": the next restart gets the general cause list', /Nguyên nhân có thể: mạch tự reset DTR\/RTS/.test(bu.text) && !/theo yêu cầu/.test(bu.text), bu.text);
  // a reset of another kind (power / EN pin) after a confirmed update is not the update's restart
  await rp.evaluate(() => { const e = window.__ecu; e.otaPending = true; e.fields.OTA = 'PENDING_30S'; });
  await sleep(300);
  const r1 = (await tx(rp)).length;
  await rp.fill('#advCmdInput', 'ota confirm force');
  await rp.press('#advCmdInput', 'Enter');
  await sleep(200);
  await rp.press('#advCmdInput', 'Enter');
  await sleep(400);
  const accepted = (await tx(rp)).slice(r1).some(e => e.cmd === 'ota confirm force') && (await rp.evaluate(() => window.__ecu.fields.OTA)) === 'BUSY';
  await rEmit('EV:BOOT|RST=POWERON|VER=8.0|PROTO=2|BUILD=deadbeef');
  await sleep(300);
  bu = await bootUi();
  T.check('confirmed update, then a POWERON reset: general cause list', accepted && /RST=POWERON/.test(bu.text) && /Nguyên nhân có thể: mạch tự reset DTR\/RTS/.test(bu.text) && !/theo yêu cầu/.test(bu.text), bu.text);
  // a pending USB-flash request does not carry over a connect made by the operator (that connect can reset the board)
  await rp.evaluate(() => noteAskedReboot('usb', 'nạp firmware qua USB'));
  await rp.evaluate(() => disconnectSerial(true));
  await sleep(400);
  await rp.evaluate(() => connectSerial());
  await rp.waitForFunction(() => tele.fresh, null, { timeout: 5000 }).catch(() => {});
  await rEmit('EV:BOOT|RST=POWERON|VER=8.0|PROTO=2|BUILD=deadbeef');
  await sleep(300);
  bu = await bootUi();
  T.check('USB-flash request, then a connect by the operator and a POWERON restart: general cause list', /RST=POWERON/.test(bu.text) && /Nguyên nhân có thể: mạch tự reset DTR\/RTS/.test(bu.text) && !/theo yêu cầu/.test(bu.text), bu.text);
  T.check('[restart after OTA] no page errors, no blocking dialogs', R.log.pageErrors.length === 0 && R.log.dialogs.length === 0, R.log.pageErrors);
  await R.close();

  // ---------------- cause of the restart: update button, answers that end the request, 3-minute limit ----------------
  {
    const S = await openPage({ server: { csp: 'task' }, ecu: { teleMs: 200 } });
    const sp = S.page;
    await connect(sp);
    const sEmit = (lines) => sp.evaluate((ls) => ls.forEach(l => window.__ecu.emit(l)), [].concat(lines));
    const sBoot = () => sp.evaluate(() => ({ shown: document.getElementById('bootBanner').classList.contains('show'), text: document.getElementById('bootText').textContent }));
    const clearBoot = () => sp.evaluate(() => { document.getElementById('bootBanner').classList.remove('show'); document.getElementById('bootText').textContent = ''; });
    const GENERAL = /Nguyên nhân có thể: mạch tự reset DTR\/RTS/;
    // update pending, engine stopped at 95 C (the ECU accepts "ota confirm"); the button needs a second click (hot warning)
    const request = async () => {
      await sp.evaluate(() => { const e = window.__ecu; e.st.egt = 95; e.otaPending = true; e.fields.OTA = 'PENDING_30S'; });
      await sleep(700);
      const k = (await tx(sp)).length;
      await sp.evaluate(() => document.getElementById('otaConfirmBtn').click());
      await sleep(150);
      await sp.evaluate(() => document.getElementById('otaConfirmBtn').click());
      await sleep(500);
      return (await tx(sp)).slice(k).filter(e => e.cmd === 'ota confirm').length === 1 && (await sp.evaluate(() => window.__ecu.fields.OTA)) === 'BUSY';
    };
    // restart with the engine hot (kept state EGT 150 C -> red banner with the last state)
    const hotRestart = async (pre) => {
      await sp.evaluate(() => { window.__ecu.st.egt = 150; });
      await sleep(600);
      await clearBoot();
      await sEmit([].concat(pre || [], 'EV:BOOT|RST=SW|VER=8.0|PROTO=2|BUILD=deadbeef'));
      await sleep(400);
      return sBoot();
    };
    let ok = await request();
    let b = await hotRestart(OTA_OK);
    T.check('"Cập Nhật Firmware Ngay" button, "HTTP OTA: SUCCESS", RST=SW: cause names the requested update ("xác nhận cập nhật OTA")',
      ok && b.shown && /RST=SW/.test(b.text) && /Nguyên nhân: khởi động lại theo yêu cầu \(xác nhận cập nhật OTA lúc /.test(b.text) && !GENERAL.test(b.text), { ok, b });
    for (const [label, answer] of [['ERR:REFUSED|ENGINE_HOT|ota confirm', 'ERR:REFUSED|ENGINE_HOT|ota confirm'], ['EV:OTA_ERR|NETWORK', 'EV:OTA_ERR|NETWORK'],
      ['EV:OTA_CANCELED', 'EV:OTA_CANCELED'], ['EV:OTA_NO_NEW_VER', 'EV:OTA_NO_NEW_VER']]) {
      await sleep(300);
      ok = await request();
      await sEmit(answer);
      await sleep(300);
      b = await hotRestart();
      T.check(`request answered "${label}", then RST=SW: general cause list`, ok && b.shown && /RST=SW/.test(b.text) && GENERAL.test(b.text) && !/theo yêu cầu/.test(b.text), { ok, b });
    }
    // engine not kept hot, EGT above 100 C in the first telemetry after the restart: the cause is named in that branch too
    await sleep(300);
    ok = await request();
    await clearBoot();
    await sp.evaluate((ok) => { const e = window.__ecu; e.emit(ok); e.emit('EV:BOOT|RST=SW|VER=8.0|PROTO=2|BUILD=deadbeef'); e.st.egt = 150; }, OTA_OK);
    await sleep(800);
    b = await sBoot();
    T.check('"EGT after the restart above 100 C" banner: names the requested update as the cause',
      ok && b.shown && /nhưng EGT sau khởi động là 150 °C/.test(b.text) && /Nguyên nhân: khởi động lại theo yêu cầu \(xác nhận cập nhật OTA lúc /.test(b.text), { ok, b });
    // request older than 3 minutes (page clock moved forward by 3 min + 1 s; last part of this page)
    await sleep(300);
    ok = await request();
    await sp.evaluate(() => { const real = performance.now.bind(performance); const off = 3 * 60 * 1000 + 1000; performance.now = () => real() + off; });
    b = await hotRestart();
    await sp.evaluate(() => { delete performance.now; });
    T.check('request older than 3 minutes, then RST=SW: general cause list', ok && b.shown && GENERAL.test(b.text) && !/theo yêu cầu/.test(b.text), { ok, b });
    T.check('[restart causes] no page errors, no blocking dialogs', S.log.pageErrors.length === 0 && S.log.dialogs.length === 0, S.log.pageErrors);
    await S.close();
  }
});
