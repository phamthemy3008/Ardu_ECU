// s01: page loads with zero console errors (network blocked except the local origin); the E-STOP / ALL-OFF bar
// stays visible and clickable above every modal, banner and toast at 1366x768 and phone size.
const { openPage, visible, Tester, toasts } = require('./lib');

const MODALS = ['aiAnalysisModal', 'firmwareModal', 'flashConfirmModal', 'otaPendingModal', 'wifiConfigModal', 'adminTokenModal'];
const BANNERS = ['estopAlarm', 'tripBanner', 'bootBanner', 'oldFwBanner', 'disconnectOverlay', 'hotBanner'];

async function hitTest(page, sel) {
  return page.evaluate((s) => {
    const el = document.querySelector(s);
    const r = el.getBoundingClientRect();
    const inView = r.top >= 0 && r.left >= 0 && r.bottom <= innerHeight && r.right <= innerWidth && r.width > 20 && r.height > 20;
    const x = r.left + r.width / 2, y = r.top + r.height / 2;
    const top = document.elementFromPoint(x, y);
    return { inView, onTop: !!top && (top === el || el.contains(top)), rect: [Math.round(r.left), Math.round(r.top), Math.round(r.width), Math.round(r.height)], topId: top && (top.id || top.className) };
  }, sel);
}

new Tester('s01').run(async (T) => {
  for (const vp of [{ width: 1366, height: 768 }, { width: 390, height: 844 }]) {
    const tag = vp.width + 'x' + vp.height;
    const P = await openPage({ viewport: vp, server: { csp: 'server' }, settleMs: 1800 });
    const { page, log } = P;
    T.check(`[${tag}] no console errors on load`, log.errors.length === 0, log.errors);
    T.check(`[${tag}] no page errors on load`, log.pageErrors.length === 0, log.pageErrors);
    T.check(`[${tag}] no request left the local origin`, log.blocked.length === 0, log.blocked);
    T.check(`[${tag}] Chart.js loaded from vendor/ and chart created`, await page.evaluate(() => typeof Chart === 'function' && !!ecuChart));
    T.check(`[${tag}] heartbeat worker running (no main-thread fallback)`, await page.evaluate(() => !!tickWorker && tickSeen && !tickFallback));
    T.check(`[${tag}] Web UI version label kept`, /Web UI v\d+\.\d+/.test(await page.textContent('#webUiVerLabel')));
    const bar = await page.evaluate(() => { const b = document.getElementById('safetyBar').getBoundingClientRect(); const h = document.querySelector('h2').getBoundingClientRect(); return { barBottom: b.bottom, h2Top: h.top, overflowX: document.documentElement.scrollWidth > innerWidth + 1 }; });
    T.check(`[${tag}] safety bar does not cover the page header`, bar.h2Top >= bar.barBottom - 1, bar);

    const states = [['no overlay', async () => {}]];
    for (const m of MODALS) states.push([`modal ${m}`, async () => page.evaluate((id) => { document.querySelectorAll('.ecu-modal').forEach(e => e.style.display = 'none'); document.getElementById(id).style.display = 'flex'; }, m)]);
    states.push(['all banners + 6 toasts + all modals', async () => page.evaluate(([ms, bs]) => {
      ms.forEach(id => document.getElementById(id).style.display = 'flex');
      bs.forEach(id => document.getElementById(id).classList.add('show'));
      for (let i = 0; i < 8; i++) showToast('toast ' + i + ' — một thông báo dài để chiếm chỗ trên màn hình', 'danger', 60000);
    }, [MODALS, BANNERS])]);
    for (const [name, setup] of states) {
      await setup();
      await page.waitForTimeout(80);
      for (const sel of ['#sbEstop', '#sbAllOff']) {
        const h = await hitTest(page, sel);
        T.check(`[${tag}] ${sel} visible+on top with ${name}`, h.inView && h.onTop, h);
      }
    }
    // Real clicks with everything open (Playwright refuses to click an obscured element)
    const before = (await toasts(page)).length;
    await page.click('#sbEstop', { timeout: 2000 });
    await page.click('#sbAllOff', { timeout: 2000 });
    const after = await toasts(page);
    T.check(`[${tag}] E-STOP/ALL-OFF clickable over all overlays (not connected -> warning toast)`, after.some(t => t.includes('CHƯA KẾT NỐI ECU')), after.slice(-3));
    T.check(`[${tag}] no horizontal overflow from the safety bar`, !bar.overflowX);
    T.check(`[${tag}] banner text reachable: alarm text present`, (await page.textContent('#estopAlarm')).includes('KHÔNG NHẬN ĐƯỢC XÁC NHẬN DỪNG KHẨN CẤP'));
    T.check(`[${tag}] no dialogs`, log.dialogs.length === 0 && (await page.evaluate(() => window.__dialogs.length)) === 0);
    T.check(`[${tag}] still no console errors after interaction`, log.errors.length === 0 && log.pageErrors.length === 0, log.errors.concat(log.pageErrors));
    await P.close();
  }
});
