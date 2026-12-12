// s34: firmware lines -> operator texts, AI payload, CSV events, CONFIG_DATA, file drops, demo rules:
//  - AI payload built from the console lines the firmware really prints (format strings read from ECU_ManualV1.ino):
//    no SSID, password, OTA URL / host or IP address leaves the page; ERR:/EV: lines are kept;
//  - EV:A03|EGT=ERR / EGT=<c> / START=<us>, SD=OFF / SD=-, "-> [BUTTON]", "-> WARNING: engine may be hot",
//    "-> [RX DROPPED] <n>", E03 FAULT=UNCONFIRMED, status rxdrop=<n>, RPM_DETAIL shape=PAIR -> operator texts;
//    RNOISE=AMBIG chip title and help entry (E06 still on the pair value: 2 pulses/rev at once, 1 pulse/rev when lasting);
//  - CSV Events cell: more than 8 events between two telemetry frames are kept; trips / stops first, duplicates as
//    TOKEN×n, refusals last; at most 64 entries per cell and 512 events per row, the rest counted as "+N dropped";
//  - CONFIG_DATA only fills the editable fields when the line is complete (all keys incl. PROTO=2): a partial line
//    (e.g. carried by an old firmware's raw Wi-Fi name, or one with PROTO=2 but a key missing) changes nothing, a
//    complete line does;
//  - a file dropped outside the file inputs does not navigate the page (the file inputs still take files);
//  - demo: CONFIG_DATA RPM_FILTER=40; E02 like the firmware (sample over AND at least 2 of the last 3 over).
const os = require('os');
const { openPage, connect, ecuSet, tx, Tester, sleep, toasts, fs, path, REPO } = require('./lib');
const { ADMIN_TOKEN } = require('./server');

const INO = fs.readFileSync(path.join(REPO, 'PROJECT_CURRENT/Firmware/ECU_ManualV1/ECU_ManualV1.ino'), 'utf8');
// a C string literal of the firmware that starts with `prefix` (without its CR LF)
function fwLit(prefix) {
  const esc = prefix.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
  const m = new RegExp('"(' + esc + '(?:[^"\\\\]|\\\\.)*)"').exec(INO);
  if (!m) throw new Error('firmware string not found: ' + prefix);
  return m[1].replace(/\\r|\\n/g, '').replace(/\\"/g, '"');
}
const fill = (f, args) => { let i = 0; return f.replace(/%(?:\.\d+)?(?:lu|ld|u|d|s|f)/g, () => String(args[i++])); };
const SSID = 'OwnerHome Net', PASS = 'pw  secret9', URL_ = 'https://owner-host.example/secret-path/firmware.bin', IP = [192, 168, 1, 77];
// RNOISE=AMBIG: chip title and help entry
const AMBIG_HELP = 'AMBIG: tín hiệu RPM mập mờ (xung đôi hoặc nhiễu ngắn) - số RPM không hợp lệ; bảo vệ quá tốc E06 vẫn tính theo giá trị cặp xung (cài đặt 2 xung/vòng: ngay từ lần xuất hiện đầu; 1 xung/vòng: khi xung đôi kéo dài).';

async function exportCsv(page) {
  const dlP = page.waitForEvent('download', { timeout: 60000 });
  await page.evaluate(() => exportTelemetryCSV());
  const dl = await dlP;
  return fs.readFileSync(await dl.path(), 'utf8');
}

new Tester('s34').run(async (T) => {
  // ---------------- AI payload from real firmware lines ----------------
  {
    const P = await openPage({ server: { csp: 'task', admin: 'ok' } });
    const { page, srv } = P;
    await connect(page);
    await sleep(500);
    // the operator saves Wi-Fi + OTA URL from the page (page log + ECU echo of both commands)
    await page.click('#wifiConfigBtn');
    await sleep(400);
    await page.fill('#wifiSsidInput', SSID);
    await page.fill('#wifiPassInput', PASS);
    await page.click('#wifiTabBtn_ota');
    await page.fill('#otaHostInput', URL_);
    await page.evaluate(() => { $('otaHostInput').dataset.dirty = '1'; });
    await page.click('#wifiTabBtn_wifi');
    await page.click('button[onclick="saveWifiConfig()"]');
    await sleep(600);
    await page.evaluate(() => closeWifiModal());
    const ipS = IP.join('.');
    const lines = [
      fill(fwLit("WIFI: Connecting to '"), [SSID]),
      fill(fwLit('WIFI: Connected! Local IP: '), IP),
      'WIFI: ' + fwLit('CONNECTED | IP=') + ipS + fwLit(' | RSSI=') + '-61' + fwLit(' dBm'),
      fill(fwLit('HTTP OTA: %s%s'), [fwLit('checking '), URL_]),
      fill(fwLit('HTTP OTA: %s%s'), [fwLit('outputs safe - downloading and flashing '), URL_]),
      fwLit('HTTP OTA: Host URL set to -> ') + URL_,
      'wifi ssid=' + SSID + ' | ota url=' + URL_,
      fill(fwLit('CONFIG_DATA|START_SET='), [1200, 1150, 10, 5, '700.0', '780.0', '150000']) + fill(fwLit(' | WIFI_SSID='), [SSID, URL_, 1, 40, 'RISING', 3000, 'deadbeef']),
      'EGT=25.0 | RPM=0 | TRIP=NONE | LINK=ARMED | PURGE=0 | LIVE=0 | WIFI=' + ipS + fill(fwLit(' | BUILD=%s | txmin='), ['deadbeef', 1800, 0]),
      'ERR:E02|PEGT=800|EGT=750',
      'EV:OTA_ERR|NETWORK',
    ];
    T.check('firmware formats found in ECU_ManualV1.ino (WIFI / HTTP OTA / showcfg / CONFIG_DATA / status)', /wifi ssid=%s \| ota url=%s/.test(INO) && lines.length === 11, lines);
    await page.evaluate((ls) => ls.forEach(l => window.__ecu.emit(l)), lines);
    await page.evaluate((ip) => { window.__ecu.fields.WIFI = ip; }, ipS);
    await sleep(600);
    await page.evaluate((t) => sessionStorage.setItem('ecuAdminToken', t), ADMIN_TOKEN);
    await page.evaluate(async () => { await analyzeConsoleData(false); closeAiModal(); });
    const body = (srv.bodies.filter(b => b.path === '/api/analyze-logs').pop() || {}).body || '';
    const leaks = ['OwnerHome', 'owner-host', 'secret-path', ipS, 'secret9', 'pw  '].filter(s => body.includes(s));
    T.check('AI request sent', body.length > 100, body.length);
    T.check('AI payload: no SSID / password / OTA URL / host / IP from the real firmware lines', leaks.length === 0, leaks);
    const j = JSON.parse(body || '{}');
    const logs = String(j.logs || '');
    T.check('AI payload keeps the lines (masked) and the ERR:/EV: lines', /WIFI: Connecting to '<ssid>'/.test(logs) && /HTTP OTA: checking <url>/.test(logs) && /ERR:E02\|PEGT=800/.test(logs) && /EV:OTA_ERR\|NETWORK/.test(logs) && /set wifi <ssid> \*\*\*\*/.test(logs),
      logs.split('\n').filter(l => /WIFI|OTA|wifi|ERR:E02/.test(l)).slice(-12));
    await P.close();
  }

  // ---------------- AI payload: Wi-Fi name with "|" picked from the scan list ----------------
  {
    const P = await openPage({ server: { csp: 'task', admin: 'ok' } });
    const { page, srv } = P;
    await page.evaluate(() => { window.__ecu.wifiScan = 'WIFISCAN: Home%7CLab Secret,-50,SEC|Plain,-60,SEC'; });
    await connect(page);
    await sleep(500);
    await page.click('#wifiConfigBtn');
    await sleep(300);
    await page.evaluate(() => sendCmd('wifi scan'));
    await sleep(800);
    await page.click('#wifiScanList > div:first-child');
    await sleep(200);
    T.check('scan name "Home|Lab Secret" picked into the SSID field', (await page.inputValue('#wifiSsidInput')) === 'Home|Lab Secret', await page.inputValue('#wifiSsidInput'));
    await page.fill('#wifiPassInput', 'pw9secret');
    await page.click('button[onclick="saveWifiConfig()"]');
    await sleep(800);
    await page.evaluate(() => { disconnectWifiCmd(); closeWifiModal(); });
    await sleep(500);
    await page.evaluate((l) => window.__ecu.emit(l), fill(fwLit("WIFI: Connecting to '"), ['Home|Lab Secret']));
    // "showcfg" line: this firmware prints "|" in a name as "?", an older firmware prints the name unchanged
    await page.evaluate(() => ['wifi ssid=Home?Lab Secret | ota url=-', 'wifi ssid=Home|Lab Secret | ota url=-'].forEach(l => window.__ecu.emit(l)));
    await sleep(300);
    const cons = await page.evaluate(() => consoleText('console'));
    T.check('console: page TX line and ECU echo of "set wifi" carry the "|" name', /TX -> set wifi "Home\|Lab Secret" \*\*\*\*/.test(cons) && /\[RX OK\]: set wifi "Home\|Lab Secret" \*\*\*\*/.test(cons), cons.split('\n').filter(l => /set wifi/.test(l)));
    await page.evaluate((t) => sessionStorage.setItem('ecuAdminToken', t), ADMIN_TOKEN);
    await page.evaluate(async () => { await analyzeConsoleData(false); closeAiModal(); });
    const body = (srv.bodies.filter(b => b.path === '/api/analyze-logs').pop() || {}).body || '';
    const logs = String(JSON.parse(body || '{}').logs || '');
    T.check('AI payload: no part of a Wi-Fi name with "|" ("Lab", "Secret", also from the showcfg line) and no password', body.length > 100 && !/Lab|Secret|pw9secret/.test(body), (body.match(/.{0,40}(Lab|Secret).{0,20}/g) || []).concat(body.length));
    T.check('AI payload: "set wifi" lines masked to the end of the line, "set wifi off" readable', /TX -> set wifi <ssid> \*\*\*\*$/m.test(logs) && /\[RX OK\]: set wifi <ssid> \*\*\*\*$/m.test(logs) && /TX -> set wifi off$/m.test(logs) && /\[RX OK\]: set wifi off$/m.test(logs),
      logs.split('\n').filter(l => /set wifi|Connecting/.test(l)));
    // masking of single lines: whatever the name contains; only exactly "off" / "disconnect" stays readable
    const red = await page.evaluate(() => [
      'TX -> set wifi "Ho|me \\"x\\" y" ****', '-> [RX OK]: set wifi "A | B" ****', 'TX -> set wifi off-grid ****', 'TX -> set wifi Off|Net ****',
      'TX -> set wifi off', 'TX -> set wifi disconnect  [LỖI GHI]', '-> [RX Received]: set wifi OFF', 'ERR:REFUSED|RANGE|set wifi',
      'wifi ssid=Home|Lab Secret | ota url=-', 'wifi ssid=bench | ota url=-', 'CONFIG_DATA|PUMP_STEP=5 | WIFI_SSID=Home|Lab Secret | OTA_URL=- | PPR=1',
    ].map(aiRedact));
    T.check('aiRedact: names with | " spaces / starting with "off" masked to the end; set wifi off / disconnect / refusal readable; showcfg / CONFIG_DATA name up to the next field',
      JSON.stringify(red) === JSON.stringify(['TX -> set wifi <ssid> ****', '-> [RX OK]: set wifi <ssid> ****', 'TX -> set wifi <ssid> ****', 'TX -> set wifi <ssid> ****',
        'TX -> set wifi off', 'TX -> set wifi disconnect  [LỖI GHI]', '-> [RX Received]: set wifi OFF', 'ERR:REFUSED|RANGE|set wifi',
        'wifi ssid=<ssid> | ota url=-', 'wifi ssid=<ssid> | ota url=-', 'CONFIG_DATA|PUMP_STEP=5 | WIFI_SSID=<đã ẩn> | OTA_URL=<đã ẩn>| PPR=1']), red);
    await P.close();
  }

  // ---------------- texts for firmware lines ----------------
  {
    const P = await openPage({ server: { csp: 'task' } });
    const { page, log } = P;
    await connect(page);
    await sleep(500);
    const last = async (re) => (await toasts(page)).filter(t => re.test(t)).pop() || '';
    const emit = (ls) => page.evaluate((a) => a.forEach(l => window.__ecu.emit(l)), [].concat(ls));
    await emit('EV:A03|EGT=ERR');
    await sleep(200);
    T.check('EV:A03|EGT=ERR -> "EGT không hợp lệ - thổi làm mát để an toàn" (no "ERR °C")', /ĐÃ DỪNG KHẨN CẤP — EGT không hợp lệ - thổi làm mát để an toàn/.test(await last(/DỪNG KHẨN CẤP/)) && !(await toasts(page)).some(t => /ERR °C/.test(t)), await last(/DỪNG/));
    await emit('EV:A03|EGT=612.0');
    await sleep(200);
    T.check('EV:A03|EGT=612.0 -> cooling purge with EGT 612.0 °C', /thổi làm mát buồng đốt bằng mô-tơ đề \(EGT 612\.0 °C\)/.test(await last(/DỪNG KHẨN CẤP/)), await last(/DỪNG/));
    await emit(fill(fwLit('EV:A03|START='), [1300]));
    await sleep(200);
    T.check('EV:A03|START=1300 -> starter keeps running; hot or automatic stop = purge (PURGE=1), cold + operator stop = runs until switched off (PURGE=0)',
      /mô-tơ đề vẫn chạy \(1300 µs\)\. Máy nóng hoặc ECU tự ngắt \(TRIP, mất liên kết\): ECU thổi làm mát và tự tắt đề khi xong \(PURGE=1\)\. Máy nguội và bạn tự dừng: đề chạy tiếp tới khi bạn tắt \(PURGE=0\)/.test(await last(/DỪNG KHẨN CẤP/)), await last(/DỪNG/));
    for (const [sd, txt, re] of [['OFF', 'TẮT (set sdlog off)', /set sdlog on/], ['-', 'KHÔNG GHI', /không có thẻ.*sdstatus/], ['OK', 'OK', /Đang ghi/]]) {
      await ecuSet(page, `ecu.fields.SD = arg;`, sd);
      await sleep(350);
      const s = await page.evaluate(() => ({ t: $('sdStatus').textContent, title: $('sdStatus').title }));
      T.check(`SD=${sd} -> "${txt}" with an explanation`, s.t === txt && re.test(s.title), s);
    }
    await emit(fwLit('-> [BUTTON]: EMERGENCY STOP'));
    await sleep(200);
    T.check('"-> [BUTTON]" line -> toast: hardware button pressed (DỪNG KHẨN, hold 3 s = TẮT TOÀN BỘ)', /Nút DỪNG cứng trên ECU vừa được nhấn: DỪNG KHẨN.*Giữ 3 s = TẮT TOÀN BỘ/.test(await last(/Nút DỪNG cứng/)), await last(/Nút/));
    const warnFmt = fwLit('-> WARNING: engine may be hot (EGT=');
    await emit([fill(warnFmt, ['412.5'])]);
    await sleep(200);
    T.check('"-> WARNING: engine may be hot (EGT=412.5)" -> danger toast naming the cooling button', /ECU CẢNH BÁO: máy có thể còn nóng \(EGT 412\.5 °C\).*Thổi làm mát/.test(await last(/ECU CẢNH BÁO/)), await last(/CẢNH BÁO/));
    await emit([fill(warnFmt, ['ERR'])]);
    await sleep(200);
    T.check('WARNING with EGT=ERR -> "EGT không hợp lệ"', /ECU CẢNH BÁO: máy có thể còn nóng \(EGT không hợp lệ\)/.test(await last(/ECU CẢNH BÁO/)), await last(/CẢNH BÁO/));
    await emit([fill(fwLit('-> [RX DROPPED] '), [5])]);
    await sleep(200);
    T.check('"-> [RX DROPPED] 5 ..." -> warning toast', /ECU bỏ một dòng lệnh.*RX DROPPED\] 5/.test(await last(/ECU bỏ/)), await last(/ECU bỏ/));
    await emit('ERR:E03|EGT_INVALID|FAULT=UNCONFIRMED');
    await sleep(300);
    T.check('E03 FAULT=UNCONFIRMED explained (no confirmed EGT sample in 1.8 s)', /LỖI E03:.*không có mẫu EGT nào được xác nhận trong 1,8 s.*FAULT=UNCONFIRMED: số đo EGT có nhưng không mẫu nào được xác nhận/.test(await last(/LỖI E03/)), await last(/E03/));
    const statusFmt = fwLit(' | BUILD=%s | txmin=');
    await emit(['EGT=25.0 | RPM=0 | TRIP=NONE | LINK=OFF | PURGE=0 | LIVE=0 | WIFI=OFF' + fill(statusFmt, ['deadbeef', 2020, 0])]);
    await emit(['EGT=25.0 | RPM=0 | TRIP=NONE | LINK=OFF | PURGE=0 | LIVE=0 | WIFI=OFF' + fill(statusFmt, ['deadbeef', 1210, 3])]);
    const detail = 'RPM_DETAIL= state=RUN SIG=AMBIG RNOISE=AMBIG shape=PAIR RPM=0 FRPM=0 RRPM=0 | trainA=40000 trainB=80000';
    T.check('RPM_DETAIL format has "shape=%s"', /RPM_DETAIL= state=%s SIG=%s RNOISE=%s shape=%s/.test(INO));
    await emit([detail, detail]);
    await sleep(300);
    const cons = await page.evaluate(() => consoleText('console'));
    T.check('status rxdrop=3 -> console note (txmin explained); rxdrop=0 -> none', (cons.match(/ECU đã không thực hiện \d+ dòng lệnh/g) || []).length === 1 && /không thực hiện 3 dòng lệnh.*txmin=1210/.test(cons), cons.split('\n').filter(l => /rxdrop|status:/.test(l)));
    T.check('RPM_DETAIL shape=PAIR -> one console note (RPM never valid, E06 still active)', (cons.match(/rpmdetail shape=PAIR/g) || []).length === 1 && /ECU vẫn ngắt quá tốc \(E06\)/.test(cons));
    await ecuSet(page, `ecu.fields.RNOISE = 'AMBIG'; ecu.fields.SIG = 'NOISY';`);
    await sleep(350);
    const ambigTitle = await page.getAttribute('#rpmNoise', 'title');
    T.check('RNOISE=AMBIG chip title: ambiguous signal (double pulse or short noise), E06 still on the pair value, when (2 / 1 pulse per rev)', ambigTitle.startsWith(AMBIG_HELP), ambigTitle);
    await ecuSet(page, `delete ecu.fields.RNOISE; delete ecu.fields.SIG;`);
    const help = await page.evaluate(() => document.body.textContent);
    T.check('help: RPM / AMBIG entry with the same text', help.includes('"---" = không có RPM hợp lệ, kể cả khi RNOISE=AMBIG. ' + AMBIG_HELP) && !/hai xung không đều mỗi vòng — số không bao giờ hợp lệ/.test(help));
    T.check('help: E-STOP table (hot -> purge at 1300 µs, cold with starter running -> keeps running, automatic stop -> purge timer)',
      /nâng lên 1300 µs/.test(help) && /Máy nguội mà đề đang chạy → đề VẪN CHẠY tới khi bạn tắt/.test(help) && /khi ECU tự ngắt \(TRIP, mất liên kết\) thì đề tự tắt sau thời gian thổi/.test(help));
    T.check('no page errors', log.pageErrors.length === 0 && log.errors.length === 0 && log.dialogs.length === 0, log.pageErrors.concat(log.errors));
    await P.close();
  }

  // ---------------- CSV Events cell ----------------
  {
    const P = await openPage({ server: { csp: 'task' }, ecu: { teleMs: 500 } });
    const { page } = P;
    await connect(page);
    await ecuSet(page, 'ecu.telemetry = false;');
    await sleep(700);
    await page.evaluate(() => {
      const L = [];
      for (let i = 0; i < 30; i++) L.push('ERR:REFUSED|ESTOP_HOLD|pump');
      for (let i = 1; i <= 70; i++) L.push('EV:OTA_ERR|X' + i);
      L.push('ERR:E06|RPM=171000|LIMIT=160000', 'EV:A03|EGT=612.0', 'EV:TRIP2|E02');
      L.push(window.__ecu.teleLine());
      window.__port.feed(L.join('\n') + '\n');
    });
    await sleep(600);
    await page.evaluate(() => {
      const L = [];
      for (let i = 0; i < 20; i++) L.push('ERR:REFUSED|ESTOP_HOLD|pump');
      L.push('EV:A04', window.__ecu.teleLine());
      window.__port.feed(L.join('\n') + '\n');
    });
    await sleep(600);
    await page.evaluate(() => {
      const L = [];
      for (let i = 0; i < 600; i++) L.push('EV:ZZ_PROBE');
      L.push(window.__ecu.teleLine());
      window.__port.feed(L.join('\n') + '\n');
    });
    await sleep(900);
    const text = await exportCsv(page);
    const cells = text.split('\r\n').map(l => { const m = /,"?([^,"]*)"?$/.exec(l); return m ? m[1] : ''; });
    const c1 = cells.find(c => /ERR:E06/.test(c)) || '';
    const e1 = c1.split(' ');
    T.check('row with 103 events: trip / stop / TRIP2 first', e1[0] === 'ERR:E06' && e1[1] === 'EV:A03' && e1[2] === 'EV:TRIP2:E02', e1.slice(0, 4));
    // 103 events fed (+ any event the connection itself produced in the same row, e.g. EV:LINK:ARMED)
    const extra = e1.slice(0, 64).filter(t => !/^(ERR:E06|EV:A03|EV:TRIP2:E02|EV:OTA_ERR:X\d+|REFUSED:ESTOP_HOLD.*)$/.test(t)).length;
    T.check('row with 103 events: 64 entries kept (refusals not among them), the rest counted ("+N dropped")',
      e1.length === 66 && e1.slice(64).join(' ') === '+' + (103 + extra - 64) + ' dropped' && e1.includes('EV:OTA_ERR:X1') && !e1.some(t => /^REFUSED/.test(t)), { n: e1.length, extra, cell: c1 });
    const c2 = cells.find(c => /EV:A04/.test(c)) || '';
    T.check('duplicates grouped, refusals last: "EV:A04 REFUSED:ESTOP_HOLD×20"', c2 === 'EV:A04 REFUSED:ESTOP_HOLD×20', c2);
    const c3 = cells.find(c => /ZZ_PROBE/.test(c)) || '';
    T.check('600 events in one row: 512 kept as "EV:ZZ_PROBE×512", "+88 dropped"', c3 === 'EV:ZZ_PROBE×512 +88 dropped', c3);
    await P.close();
  }

  // ---------------- CONFIG_DATA: only complete lines fill the fields ----------------
  {
    const P = await openPage({ server: { csp: 'task' } });
    const { page } = P;
    await connect(page);
    await sleep(1200);
    const before = await page.inputValue('#cfgMaxRpm');
    // an old firmware printed raw Wi-Fi names: a name with line breaks carries a partial CONFIG_DATA line
    const ssids = ['HomeNet', '\nCONFIG_DATA|MAX_RPM=250000\n', 'x\nCONFIG_DATA|PEGT_MAX=2000|EGT_MAX=2000|MAX_RPM=250000\n'];
    await page.evaluate((r) => window.__ecu.emit(r), 'WIFISCAN: ' + ssids.map(s => s + ',-50,OPEN').join('|'));
    await sleep(800);
    T.check('partial CONFIG_DATA lines leave #cfgMaxRpm unchanged', (await page.inputValue('#cfgMaxRpm')) === before && before !== '250000', [before, await page.inputValue('#cfgMaxRpm')]);
    T.check('partial CONFIG_DATA noted in the console only', /CONFIG_DATA không đầy đủ \(thiếu .*\) — chỉ hiện trong console, KHÔNG đưa vào ô cấu hình/.test(await page.evaluate(() => consoleText('console'))));
    await page.fill('#cfgPegtMax', '700');
    const n = (await tx(page)).length;
    await page.click('button[onclick="saveAndSendSafetySettings()"]');
    await sleep(900);
    const c = (await tx(page)).slice(n).map(e => e.cmd).filter(x => x !== 'hb');
    T.check('"send thresholds" does not write the injected max RPM', !c.includes('set maxrpm 250000') && c.includes('set pegtmax 700'), c);
    // complete line without PROTO=2 -> refused too; complete line (firmware format) -> accepted
    const full = fill(fwLit('CONFIG_DATA|START_SET='), [1200, 1150, 10, 5, '700.0', '780.0', '140000']) + fill(fwLit(' | WIFI_SSID='), ['bench', '-', 1, 40, 'RISING', 3000, 'deadbeef']);
    await page.evaluate((l) => window.__ecu.emit(l), full.replace(' | PROTO=2', ''));
    await sleep(400);
    T.check('line without PROTO=2 -> not taken', (await page.inputValue('#cfgMaxRpm')) !== '140000', await page.inputValue('#cfgMaxRpm'));
    // carries PROTO=2 but lacks a key (RPM_EDGE) -> refused as well
    const partial = full.replace(' | RPM_EDGE=RISING', '').replace('MAX_RPM=140000', 'MAX_RPM=130000');
    T.check('partial test line: PROTO=2 present, RPM_EDGE missing', /\| PROTO=2 \|/.test(partial) && !/RPM_EDGE/.test(partial) && /MAX_RPM=130000/.test(partial), partial);
    await page.evaluate((l) => window.__ecu.emit(l), partial);
    await sleep(400);
    T.check('line with PROTO=2 but a missing key (RPM_EDGE) -> not taken', (await page.inputValue('#cfgMaxRpm')) !== '130000', await page.inputValue('#cfgMaxRpm'));
    await page.evaluate((l) => window.__ecu.emit(l), full);
    await sleep(400);
    T.check('complete CONFIG_DATA line (firmware format) -> #cfgMaxRpm = 140000', (await page.inputValue('#cfgMaxRpm')) === '140000', await page.inputValue('#cfgMaxRpm'));
    await P.close();
  }

  // ---------------- file dropped on the page ----------------
  {
    const P = await openPage({ server: { csp: 'task' }, ecu: { teleMs: 100 } });
    const { page, log } = P;
    await connect(page);
    await ecuSet(page, 'ecu.st.pump = 1300; ecu.st.v1 = 1; ecu.st.egt = 600; ecu.fields.RPM = 90000;');
    await sleep(1000);
    const url0 = page.url();
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 's34-'));
    const file = path.join(dir, 'ECU999.TXT');
    fs.writeFileSync(file, 'log line\n');
    const cdp = await page.context().newCDPSession(page);
    for (const type of ['dragEnter', 'dragOver', 'drop']) {
      await cdp.send('Input.dispatchDragEvent', { type, x: 640, y: 420, data: { items: [], files: [file], dragOperationsMask: 1 } }).catch(() => {});
    }
    await sleep(1500);
    T.check('file dropped on the live dashboard: no navigation, no dialog', page.url() === url0 && log.navigations.length <= 1 && log.dialogs.length === 0, { url: page.url(), navs: log.navigations, dialogs: log.dialogs });
    const pv = await page.evaluate(() => {
      const ev = (t, type) => { const e = new DragEvent(type, { bubbles: true, cancelable: true, dataTransfer: new DataTransfer() }); t.dispatchEvent(e); return e.defaultPrevented; };
      return { bodyOver: ev(document.body, 'dragover'), bodyDrop: ev(document.body, 'drop'), fileOver: ev($('binFileInput'), 'dragover'), fileDrop: ev($('fwFileInput'), 'drop') };
    });
    T.check('drop / dragover prevented outside, not on the file inputs', pv.bodyOver && pv.bodyDrop && !pv.fileOver && !pv.fileDrop, pv);
    const bin = path.join(dir, 'fw.bin');
    fs.writeFileSync(bin, Buffer.alloc(64, 0xE9));
    await page.setInputFiles('#binFileInput', bin);
    T.check('file input still takes a file', await page.evaluate(() => $('binFileInput').files.length === 1 && $('binFileInput').files[0].name === 'fw.bin'));
    await ecuSet(page, 'ecu.st.pump = 1000; ecu.st.v1 = 0; ecu.st.egt = 25; delete ecu.fields.RPM;');
    fs.rmSync(dir, { recursive: true, force: true });
    await P.close();
  }

  // ---------------- demo: RPM_FILTER=40, E02 = sample over AND 2 of the last 3 ----------------
  {
    const P = await openPage({ server: { csp: 'task' } });
    const { page } = P;
    await page.evaluate(() => {
      const orig = window.setInterval;
      window.__simFns = [];
      window.setInterval = function (fn, d, ...a) { const id = orig.call(this, fn, d, ...a); if (typeof fn === 'function' && /simState\.simTick\+\+/.test(String(fn))) window.__simFns.push(fn); return id; };
    });
    await page.click('#simBtn');
    await sleep(1500);
    await page.evaluate(() => sendCmd('getcfg'));
    await sleep(600);
    T.check('demo CONFIG_DATA: RPM_FILTER=40 µs', /RPM_FILTER=40 µs/.test(await page.textContent('#cfgExtra')), await page.textContent('#cfgExtra'));
    const run = (seq) => page.evaluate((s) => {
      clearInterval(simTimer);
      const f = window.__simFns[window.__simFns.length - 1];
      const out = [];
      for (const over of s) {
        Object.assign(simState, { v1: true, pumpTargetUs: 1100, pumpCurrentUs: 1100, ign: false, rpm: 0, starterTargetUs: 1000, starterCurrentUs: 1000, egtMax: 300, pegtMax: 5000, holdUntil: 0 });
        simState.egt = over ? 400 : 30;
        f();
        out.push(simState.trip || '-');
      }
      return out;
    }, seq);
    await page.evaluate(() => { simState.trip = ''; simState.e02Votes = 0; });
    const a = await run([1, 0, 0, 1, 0, 0, 1, 0]);
    T.check('single samples over the limit (1 of 3) never trip E02', a.every(x => x === '-'), a);
    await page.evaluate(() => { simState.trip = ''; simState.e02Votes = 0; });
    const b = await run([1, 0, 1]);
    T.check('over, under, over -> E02 on the third sample', JSON.stringify(b) === '["-","-","E02"]', b);
    await page.evaluate(() => { simState.trip = ''; simState.e02Votes = 0; });
    const c = await run([1, 1]);
    T.check('two samples over in a row -> E02 on the second', JSON.stringify(c) === '["-","E02"]', c);
    await page.evaluate(() => { simState.trip = ''; simState.e02Votes = 0; });
    const d = await run([0, 1, 1]);
    T.check('under, over, over -> E02 on the third sample', JSON.stringify(d) === '["-","-","E02"]', d);
    await P.close();
  }
});
