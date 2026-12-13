// s36: (1) site data blocked by the browser (real Chromium profile setting "block cookies / site data": localStorage
// throws SecurityError): the page loads without errors, connects, the auto-scroll toggles work and Space sends estop.
// (2) header chips (BUILD, build match, Serial Rx, OTA, Wi-Fi) never break inside a chip at 1366x768 and 1280x720, in
// demo mode and connected (longest texts), and stay inside the window. SHOT_DIR=<dir> saves header screenshots.
const fs = require('fs'), path = require('path'), os = require('os');
const { pw, startServer, harnessInit, openPage, connect, ecuSet, Tester, sleep } = require('./lib');

const CHIPS = ['ecuBuild', 'buildMatch', 'rxHzBadge', 'otaBadge', 'wifiBadge'];

new Tester('s36').run(async (T) => {
  // ---------------- (1) storage blocked ----------------
  {
    const srv = await startServer({ csp: 'task' });
    const ud = fs.mkdtempSync(path.join(os.tmpdir(), 's36-profile-'));
    fs.mkdirSync(path.join(ud, 'Default'), { recursive: true });
    fs.writeFileSync(path.join(ud, 'Default', 'Preferences'), JSON.stringify({ profile: { default_content_setting_values: { cookies: 2 } } }));
    // the full Chromium build ("chromium" channel) applies the profile's content settings in headless mode
    const ctx = await pw.chromium.launchPersistentContext(ud, { headless: true, channel: 'chromium', viewport: { width: 1366, height: 768 } });
    try {
      await ctx.route('**/*', (route) => route.request().url().startsWith(srv.origin + '/') ? route.continue() : route.abort('blockedbyclient'));
      const page = ctx.pages()[0] || await ctx.newPage();
      const perr = [], cerr = [];
      page.on('pageerror', (e) => perr.push(String(e).slice(0, 200)));
      page.on('console', (m) => { if (m.type() === 'error') cerr.push(m.text().slice(0, 200)); });
      await page.addInitScript(harnessInit, {});
      await page.goto(srv.origin + '/');
      await page.waitForFunction(() => document.readyState === 'complete');
      await page.waitForTimeout(800);
      const probe = await page.evaluate(() => { try { localStorage.getItem('x'); return 'ok'; } catch (e) { return e.name; } });
      T.check('precondition: the browser blocks localStorage (SecurityError)', probe === 'SecurityError', probe);
      T.check('page loads without page errors', perr.length === 0, perr);
      await connect(page);
      T.check('connect works (PROTO=2 telemetry)', await page.evaluate(() => link.protoV2 && tele.fresh));
      await page.evaluate(() => { const t = document.getElementById('autoScrollSerialToggle'); t.click(); t.click(); });
      await page.mouse.click(5, 300);
      const n = await page.evaluate(() => window.__ecu.tx.length);
      await page.keyboard.press('Space');
      await sleep(300);
      const after = await page.evaluate((k) => window.__ecu.tx.slice(k).map(e => e.cmd).filter(c => c !== 'hb'), n);
      T.check('Space sends estop', after[0] === 'estop', after);
      T.check('no page errors after toggles / connect / STOP', perr.length === 0 && cerr.filter(e => !/favicon/i.test(e)).length === 0, perr.concat(cerr));
    } finally {
      await ctx.close();
      await srv.close();
      fs.rmSync(ud, { recursive: true, force: true });
    }
  }

  // ---------------- (2) header chips ----------------
  const shotDir = process.env.SHOT_DIR;
  for (const vp of [{ width: 1366, height: 768 }, { width: 1280, height: 720 }]) {
    for (const mode of ['demo', 'connected']) {
      const tag = `${vp.width}x${vp.height} ${mode}`;
      const P = await openPage({ viewport: vp, server: { csp: 'task' } });
      const { page } = P;
      if (mode === 'demo') {
        await page.click('#simBtn');
        await sleep(2500);
      } else {
        await connect(page);
        await ecuSet(page, `ecu.emit('WIFI: connect timeout'); ecu.fields.WIFI = 'OFF'; ecu.fields.OTA = 'READY';`);
        await sleep(1500);
      }
      // one line = the chip's height is that of the same chip holding a single character (shallow clone next to it)
      const r = await page.evaluate((ids) => ids.map(id => {
        const el = document.getElementById(id);
        const rects = Array.from(el.getClientRects()).filter(x => x.width > 0);
        const b = el.getBoundingClientRect();
        const one = el.cloneNode(false);
        one.removeAttribute('id');
        one.textContent = 'X';
        el.parentNode.insertBefore(one, el.nextSibling);
        const h1 = one.getBoundingClientRect().height;
        one.remove();
        return { id, text: el.textContent.trim().slice(0, 40), lines: rects.length, h: Math.round(b.height * 10) / 10, h1: Math.round(h1 * 10) / 10, right: Math.round(b.right), w: innerWidth };
      }), CHIPS);
      const shown = r.filter(c => c.text);
      T.check(`[${tag}] every header chip on one line (no break inside a chip: height < 1.5 x the height of one line)`,
        shown.length >= 3 && shown.every(c => c.lines === 1 && c.h1 > 0 && c.h < 1.5 * c.h1), r);
      T.check(`[${tag}] chips inside the window`, shown.every(c => c.right <= c.w), r.map(c => [c.id, c.right, c.w]));
      if (shotDir) {
        const h = await page.evaluate(() => { const b = document.querySelector('.header').getBoundingClientRect(); return { x: 0, y: Math.max(0, b.top), width: innerWidth, height: Math.min(innerHeight, b.height + 10) }; });
        await page.screenshot({ path: path.join(shotDir, `header-${vp.width}x${vp.height}-${mode}.png`), clip: h });
      }
      await P.close();
    }
  }
});
