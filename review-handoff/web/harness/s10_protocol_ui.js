// s10: protocol-v2 UI: TRIP banner + ACK, E03..E07 texts, EV:BOOT abnormal reset banner + cooling button,
// ERR:REFUSED texts (incl. NO_ROTATION), SIG OK/STALE/LOST/NONE, EGT fault, chart gaps instead of 0,
// event texts (A03/A04/A06/OTA_ERR REDIRECT), and no ECU-provided string reaching innerHTML.
const { openPage, connect, tx, Tester, sleep, visible, toasts } = require('./lib');

new Tester('s10').run(async (T) => {
  const P = await openPage({});
  const { page } = P;
  await connect(page);
  await sleep(300);
  const setF = (f) => page.evaluate((x) => { Object.assign(window.__ecu.fields, x); }, f);
  const clrF = () => page.evaluate(() => { window.__ecu.fields = {}; });
  const st = (x) => page.evaluate((y) => Object.assign(window.__ecu.st, y), x);

  // TRIP banner + ACK
  await st({ v1: 1, pump: 1200 });
  await page.evaluate(() => window.__ecu.trip('E04', 'LINK_LOST'));
  await st({ v1: 1 });   // still live (fuel valve open) right after the trip
  await sleep(400);
  T.check('TRIP=E04 -> trip banner visible', await visible(page, '#tripBanner'));
  T.check('E04 explained in Vietnamese', (await page.textContent('#tripText')).includes('MẤT LIÊN KẾT'));
  T.check('ACK disabled while LIVE=1', await page.evaluate(() => document.getElementById('tripAckBtn').disabled));
  T.check('safety bar shows the latched trip', (await page.textContent('#sbTrip')).includes('E04'));
  await st({ v1: 0 });
  await sleep(400);
  T.check('ACK enabled when LIVE=0', await page.evaluate(() => !document.getElementById('tripAckBtn').disabled));
  await page.click('#tripAckBtn');
  await sleep(500);
  T.check('ACK button sends "ack"', (await tx(page)).some(e => e.cmd === 'ack'));
  T.check('trip cleared by ECU -> banner hides', !(await visible(page, '#tripBanner')));
  T.check('EV:ACK shown', (await toasts(page)).some(t => t.includes('ECU đã xóa chốt lỗi E04')));
  const texts = {};
  for (const code of ['E02', 'E03', 'E05', 'E06', 'E07']) {
    await st({ trip: code });
    await sleep(250);
    texts[code] = await page.textContent('#tripText');
  }
  T.check('E02..E07 each have their own Vietnamese explanation', /QUÁ NHIỆT/.test(texts.E02) && /EGT KHÔNG HỢP LỆ/.test(texts.E03) && /TREO/.test(texts.E05) && /QUÁ TỐC ĐỘ/.test(texts.E06) && /MẤT TÍN HIỆU RPM/.test(texts.E07), texts);
  await st({ trip: 'NONE' });

  // EV:BOOT
  await st({ egt: 150 });
  await sleep(300);
  await page.evaluate(() => window.__ecu.emit('EV:BOOT|RST=BROWNOUT|VER=8.1|PROTO=2|BUILD=deadbeef'));
  await sleep(300);
  T.check('EV:BOOT RST=BROWNOUT -> red boot banner', (await visible(page, '#bootBanner')) && (await page.textContent('#bootText')).includes('RST=BROWNOUT'));
  T.check('EGT 150 C -> cooling button offered', await visible(page, '#bootCoolBtn'));
  await page.click('#bootCoolBtn');
  await sleep(300);
  T.check('cooling button sends coolstop', (await tx(page)).some(e => e.cmd === 'coolstop'));
  await page.click('#bootDismissBtn');
  await st({ egt: 25, purge: 0, start: 1000 });   // the purge started by coolstop has ended, engine cold
  await sleep(300);   // the page must have seen the cold, idle state: a POWERON boot right after hot / purging telemetry is reported as abnormal
  await page.evaluate(() => window.__ecu.emit('EV:BOOT|RST=POWERON|VER=8.1|PROTO=2|BUILD=deadbeef'));
  await sleep(300);
  T.check('EV:BOOT RST=POWERON -> no red banner, info only', !(await visible(page, '#bootBanner')) && (await toasts(page)).some(t => t.includes('RST=POWERON')));
  await page.evaluate(() => window.__ecu.emit('EV:BOOT|RST=TASK_WDT|VER=8.1|PROTO=2|BUILD=deadbeef'));
  await sleep(300);
  T.check('EV:BOOT RST=TASK_WDT, EGT cold -> banner without cooling button', (await visible(page, '#bootBanner')) && !(await visible(page, '#bootCoolBtn')));
  await page.click('#bootDismissBtn');

  // ERR:REFUSED texts
  const reasons = ['TRIP_LATCHED', 'ESTOP_HOLD', 'EGT_INVALID', 'ENGINE_LIVE', 'ENGINE_HOT', 'RANGE', 'DISABLED', 'NO_ROTATION'];
  for (const r of reasons) await page.evaluate((x) => window.__ecu.emit('ERR:REFUSED|' + x + '|ign'), r);
  await sleep(300);
  const tt = (await toasts(page)).filter(t => t.includes('ECU TỪ CHỐI'));
  T.check('ERR:REFUSED shown as Vietnamese toasts', tt.length >= 6, tt.length);
  T.check('NO_ROTATION has its own text', tt.some(t => t.includes('chưa có bằng chứng trục quay')), tt.slice(-1));
  T.check('raw REASON tokens are not shown as the explanation', !tt.some(t => /lý do [A-Z_]+\./.test(t)));

  // SIG / EGT / chart
  const rpmUi = () => page.evaluate(() => ({ num: document.getElementById('rpmNum').textContent, stale: document.getElementById('rpmVal').classList.contains('rpm-stale'), inval: document.getElementById('rpmVal').classList.contains('rpm-invalid'), why: document.getElementById('rpmValidity').textContent, lastRpm: ecuChart.data.datasets[1].data.slice(-1)[0], lastEgt: ecuChart.data.datasets[0].data.slice(-1)[0] }));
  await setF({ RPM: 42000, SIG: 'OK' }); await sleep(300);
  let r = await rpmUi();
  T.check('SIG=OK -> number shown, chart has the value', r.num === '42,000' && !r.stale && !r.inval && r.lastRpm === 42000, r);
  await setF({ RPM: 41000, SIG: 'STALE' }); await sleep(300);
  r = await rpmUi();
  T.check('SIG=STALE -> number shown dimmed', r.num === '41,000' && r.stale && /STALE/.test(r.why), r);
  await setF({ RPM: 0, SIG: 'LOST' }); await sleep(300);
  r = await rpmUi();
  T.check('SIG=LOST -> "---" + "no valid RPM", chart gap (null, not 0)', r.num === '---' && r.inval && /Không có RPM hợp lệ/.test(r.why) && r.lastRpm === null, r);
  await setF({ RPM: 0, SIG: 'NONE' }); await sleep(300);
  r = await rpmUi();
  T.check('SIG=NONE -> "---"', r.num === '---' && r.lastRpm === null, r);
  await setF({ EGT: 'ERR(OPEN)' }); await sleep(300);
  r = await rpmUi();
  const egt = await page.evaluate(() => ({ n: document.getElementById('egtNum').textContent, f: document.getElementById('egtFault').textContent }));
  T.check('EGT=ERR(OPEN) -> "LỖI" + fault text, chart gap', egt.n === 'LỖI' && egt.f.includes('ERR(OPEN)') && r.lastEgt === null, egt);
  await clrF();

  // Event texts
  let all = '';
  for (const batch of [['EV:A04', 'EV:A03|EGT=250.0', 'EV:A06|COOL_DONE|EGT=70.0'], ['EV:A06|COOL_TIMEOUT', 'EV:OTA_ERR|REDIRECT', 'EV:W07|RPM_UNVERIFIED']]) {
    await page.evaluate((b) => b.forEach(l => window.__ecu.emit(l)), batch);
    await sleep(300);
    all += (await toasts(page)).join('\n');
  }
  T.check('EV:A04 exact text', all.includes('Đã dừng — máy nguội, không cần thổi làm mát'));
  T.check('EV:A03 says the ECU is purging (from ECU, not assumed)', all.includes('ECU đang thổi làm mát buồng đốt') && all.includes('250.0'));
  T.check('EV:A06 COOL_DONE / COOL_TIMEOUT texts', all.includes('Thổi làm mát xong') && all.includes('Hết thời gian thổi làm mát'));
  T.check('EV:OTA_ERR|REDIRECT exact text', all.includes('URL OTA đang bị chặn bởi trang đăng nhập — cần rule bypass cho /firmware.bin'));
  T.check('EV:W07 shown', all.includes('RPM chưa xác minh'));
  // PURGE/LIVE chips come from telemetry only
  await st({ purge: 1, start: 1300 }); await sleep(300);
  T.check('PURGE=1 -> "ĐANG THỔI LÀM MÁT" chip from telemetry', (await page.textContent('#sbPurge')).includes('ĐANG THỔI LÀM MÁT'));
  T.check('LIVE=1 -> engine live chip', (await page.textContent('#sbLive')).includes('ĐANG HOẠT ĐỘNG'));
  await st({ purge: 0, start: 1000 }); await sleep(300);
  T.check('PURGE=0 -> chip hidden', !(await visible(page, '#sbPurge')));

  // Injection attempts: nothing ECU-provided may become markup
  await page.evaluate(() => {
    const e = window.__ecu.emit;
    e('EV:BOOT|RST=<img src=x onerror=window.__xss=1>|VER=<b>x</b>|PROTO=2|BUILD=<img src=x onerror=window.__xss=6>');
    e('ERR:REFUSED|<img src=x onerror=window.__xss=2>|pump');
    e('WIFISCAN:<img src=x onerror=window.__xss=3>,-40,WPA2|net2,-70,<svg onload=window.__xss=7>');
    e('CONFIG_DATA|WIFI_SSID=<img src=x onerror=window.__xss=4>|PEGT_MAX=740|PROTO=2');
    e('RANDOM <img src=x onerror=window.__xss=8> line');
    e('ERR:E02|<img src=x onerror=window.__xss=10>');
  });
  await setF({ VER: '<img src=x onerror=window.__xss=5>', OTA: '<img src=x onerror=window.__xss=11>' });
  await sleep(500);
  await clrF();
  const inj = await page.evaluate(() => ({ xss: window.__xss, imgs: document.querySelectorAll('#console img, #webStatusConsole img, #toastContainer img, #bannerStack img, #wifiScanList img, #wifiScanList svg, h2 img').length }));
  T.check('no injected markup executed or rendered', inj.xss === undefined && inj.imgs === 0, inj);
  T.check('no console errors', P.log.errors.length === 0 && P.log.pageErrors.length === 0, P.log.errors.concat(P.log.pageErrors));
  await P.close();
});
