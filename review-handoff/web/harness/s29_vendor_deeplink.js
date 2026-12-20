// s29: dashboard opened through a deep link (server answers index.html for unknown paths without an extension,
// as the repo server does): the relative "vendor/..." files are not reachable there, the page falls back to
// /vendor/ on the same server for Chart.js and esptool-js; API calls are absolute; nothing external is loaded.
const { openPage, Tester, sleep } = require('./lib');

new Tester('s29').run(async (T) => {
  const P0 = await openPage({ server: { csp: 'task', spa: true }, settleMs: 1200 });
  const origin = P0.srv.origin;
  const P = await openPage({ srv: P0.srv, url: origin + '/a/b/c', settleMs: 1500 });
  const { page, log } = P;
  T.check('deep link served the dashboard', await page.evaluate(() => !!document.getElementById('connectBtn')) && page.url() === origin + '/a/b/c');
  T.check('Chart.js loaded from /vendor/ and the chart is initialised', await page.evaluate(() => typeof Chart !== 'undefined' && !!ecuChart), await page.evaluate(() => typeof Chart));
  const esp = await page.evaluate(() => loadEsptool().then(m => typeof m.ESPLoader + '/' + typeof m.Transport, e => 'ERR ' + e.message));
  T.check('esptool-js loads from /vendor/ (flasher usable)', esp === 'function/function', esp);
  T.check('Web UI version label from /api/version (absolute API path)', /Web UI v8\.0/.test(await page.textContent('#webUiVerLabel')));
  const hits = P0.srv.hits.map(h => String(h).replace(/^GET /, '')).filter(u => /vendor\//.test(u));
  T.check('vendor files requested from /vendor/ after the relative attempt', hits.some(u => /^\/vendor\/chart-4\.6\.2/.test(u)) && hits.some(u => /^\/vendor\/esptool-js/.test(u)), hits);
  T.check('only the expected 404s of the relative attempt in the console, no page errors', log.pageErrors.length === 0 && log.errors.every(e => /404|Failed to load resource|Failed to fetch dynamically imported module/.test(e)) && log.errors.length <= 3, log.errors.concat(log.pageErrors));
  T.check('no external request', log.blocked.length === 0, log.blocked);
  await P.close();

  // normal root URL: no fallback needed, no console error at all
  T.check('root URL: Chart initialised, no console errors', await P0.page.evaluate(() => typeof Chart !== 'undefined' && !!ecuChart) && P0.log.errors.length === 0 && P0.log.pageErrors.length === 0, P0.log.errors);
  await P0.close();
});
