// s25: RPM trust states and the new events (SPEC A11):
//  - RNOISE=UNTRUSTED (and the alias TONE) with SIG=OK: number shown but visibly marked + the exact text, not plotted,
//    not used by the assistant; RNOISE=AMBIG: "---" + the exact text;
//  - EV:W08|RPM_UNTRUSTED|RPM=<n>: non-blocking warning, at most one toast per 30 s (every line still in the log);
//  - EV:TRIP2|<code>: exactly one console line "Thêm lỗi <code> trong lúc đã ngắt", trip banner unchanged, no toast.
const { openPage, connect, Tester, sleep, toasts } = require('./lib');
const UNTRUSTED = 'RPM chưa đáng tin (không tăng lên từ tốc độ thấp / không giảm khi dừng)';
const AMBIG = 'Tín hiệu RPM mập mờ (xung đôi) - chưa dùng được';

new Tester('s25').run(async (T) => {
  const P = await openPage({ server: { csp: 'task' } });
  const { page, log } = P;
  await connect(page);
  const rpmView = () => page.evaluate(() => ({ num: $('rpmNum').textContent, cls: $('rpmVal').className, why: $('rpmValidity').textContent,
    frpm: $('frpmVal').textContent, chart: ecuChart ? ecuChart.data.datasets[1].data.slice(-1)[0] : 'nochart', trusted: tele.rpmTrusted, valid: tele.rpmValid }));

  await page.evaluate(() => { window.__ecu.fields = { RPM: 12000, FRPM: 11900, SIG: 'OK', RNOISE: 'CLEAN' }; });
  await sleep(400);
  const v0 = await rpmView();
  T.check('CLEAN: plain number, trusted, plotted', v0.num === '12,000' && !/untrusted/.test(v0.cls) && v0.trusted && v0.chart === 12000, v0);

  for (const alias of ['UNTRUSTED', 'TONE']) {
    await page.evaluate((a) => { window.__ecu.fields = { RPM: 12000, FRPM: 11900, SIG: 'OK', RNOISE: a }; }, alias);
    await sleep(400);
    const v = await rpmView();
    T.check(`RNOISE=${alias}: number shown and marked ("?", rpm-untrusted class)`, v.num === '12,000 ?' && /rpm-untrusted/.test(v.cls) && v.frpm === '11,900 ?', v);
    T.check(`RNOISE=${alias}: exact explanation text`, v.why === UNTRUSTED, v.why);
    T.check(`RNOISE=${alias}: not plotted, not trusted (assistant ignores it), still a valid measurement`, v.chart === null && !v.trusted && v.valid, v);
  }
  // assistant: spinning on the starter with an untrusted RPM -> no "open V1 / IGN" advice
  await page.evaluate(() => { window.__ecu.st.start = 1250; window.__ecu.fields = { RPM: 4000, SIG: 'OK', RNOISE: 'UNTRUSTED' }; });
  await sleep(4000);
  const adv = await page.evaluate(() => ({ badge: $('assistantStateBadge').textContent, text: $('assistantMessage').textContent }));
  T.check('assistant with UNTRUSTED RPM: "RPM không hợp lệ", no next-step advice', /RPM KHÔNG HỢP LỆ/.test(adv.badge) && /chưa đáng tin/.test(adv.text), adv);
  await page.evaluate(() => { window.__ecu.st.start = 1000; });

  await page.evaluate(() => { window.__ecu.fields = { RPM: 0, FRPM: 0, SIG: 'LOST', RNOISE: 'AMBIG' }; });
  await sleep(400);
  const va = await rpmView();
  T.check('RNOISE=AMBIG: "---" with the exact text, not plotted', va.num === '---' && va.why === AMBIG && /rpm-invalid/.test(va.cls) && va.chart === null && !va.valid, va);
  // AMBIG even if a firmware sent SIG=OK with it: never shown as a number
  await page.evaluate(() => { window.__ecu.fields = { RPM: 20000, SIG: 'OK', RNOISE: 'AMBIG' }; });
  await sleep(400);
  const vb = await rpmView();
  T.check('RNOISE=AMBIG with SIG=OK: still "---"', vb.num === '---' && vb.why === AMBIG, vb);
  await page.evaluate(() => { window.__ecu.fields = {}; });

  // W08: rate-limited toast
  const n0 = (await toasts(page)).filter(t => /W08/.test(t)).length;
  for (let i = 0; i < 5; i++) { await page.evaluate((i) => window.__ecu.emit('EV:W08|RPM_UNTRUSTED|RPM=' + (5000 + i)), i); await sleep(150); }
  await sleep(300);
  const w = (await toasts(page)).filter(t => /W08/.test(t));
  T.check('5 x EV:W08 within 1 s -> exactly one warning toast with the meaning and the RPM', w.length - n0 === 1 && w[w.length - 1].includes(UNTRUSTED) && /RPM=5000/.test(w[w.length - 1]), w);
  const logW = await page.evaluate(() => consoleText('console').split('\n').filter(l => /EV:W08/.test(l)).length);
  T.check('all 5 W08 lines are in the serial log', logW === 5, logW);
  T.check('W08 is non-blocking: no dialog, no banner', log.dialogs.length === 0 && await page.evaluate(() => !document.querySelector('.ecu-banner.show')));
  await page.evaluate(() => { lastW08ToastAt -= 30001; window.__ecu.emit('EV:W08|RPM_UNTRUSTED|RPM=7777'); });
  await sleep(300);
  T.check('after 30 s a new W08 toast is shown again', (await toasts(page)).some(t => /RPM=7777/.test(t)));

  // TRIP2: one log line, banner unchanged
  await page.evaluate(() => { window.__ecu.trip('E02', 'EGT=812.0'); });
  await sleep(500);
  const before = await page.evaluate(() => ({ code: $('tripCode').textContent, text: $('tripText').textContent, toasts: document.querySelectorAll('#toastContainer .toast-banner').length }));
  await page.evaluate(() => { window.__ecu.emit('EV:TRIP2|E06'); });
  await sleep(400);
  const after = await page.evaluate(() => ({ code: $('tripCode').textContent, text: $('tripText').textContent, toasts: document.querySelectorAll('#toastContainer .toast-banner').length,
    lines: consoleText('console').split('\n').filter(l => l === 'Thêm lỗi E06 trong lúc đã ngắt').length }));
  T.check('EV:TRIP2|E06 -> exactly one console line "Thêm lỗi E06 trong lúc đã ngắt"', after.lines === 1, after);
  T.check('EV:TRIP2: trip banner unchanged (still E02), no new toast', after.code === before.code && /E02/.test(after.code) && after.text === before.text && after.toasts <= before.toasts, { before, after });
  await page.evaluate(() => { window.__ecu.emit('EV:TRIP2|<b>X</b>'); });
  await sleep(300);
  T.check('hostile TRIP2 code stays text', await page.evaluate(() => !document.querySelector('#console b')));
  T.check('no page errors', log.pageErrors.length === 0 && log.errors.length === 0, log.pageErrors.concat(log.errors));
  await P.close();
});
