// s17: hostile strings from the ECU (SSID list, console lines, version/build/config fields, refusal codes), from the
// server (firmware version, AI markdown) and from storage never execute script, never create markup and never make
// the page write a command to the ECU. Served with the exact CSP of the task.
const { openPage, connect, tx, Tester, sleep } = require('./lib');
const { ADMIN_TOKEN } = require('./server');

const P_IMG = '<img src=x onerror="window.__xss=1">';
const P_SCRIPT = '<script>window.__xss=2</script>';
const P_ATTR = '"><svg onload="window.__xss=3"><b x="';
const P_SQ = "' onmouseover='window.__xss=4' x='";
const P_IFR = '</div><iframe srcdoc="<script>parent.__xss=5</script>"></iframe>';
const PAYLOADS = [P_IMG, P_SCRIPT, P_ATTR, P_SQ, P_IFR];

const domState = (page) => page.evaluate(() => ({
  xss: window.__xss,
  bad: document.querySelectorAll('img[onerror], svg, iframe, [onmouseover]').length,
  inlineScripts: document.querySelectorAll('script:not([src])').length,
  scripts: document.querySelectorAll('script').length,
  csp: window.__csp.slice()
}));

new Tester('s17').run(async (T) => {
  const md = [
    '## Kết luận ' + P_IMG,
    '**' + P_SCRIPT + '** và *' + P_ATTR + '*',
    '- mục ' + P_SQ,
    '> trích ' + P_IFR,
    '`' + P_IMG + '`',
    '[bấm](javascript:window.__xss=6) <a href="javascript:window.__xss=7">x</a>',
    '### ' + '&lt;img src=x onerror=window.__xss=8&gt;'
  ].join('\n');
  const P = await openPage({ server: { csp: 'task', fwInfoVersion: P_IMG + 'v9', webVersion: P_SCRIPT, analysis: md }, settleMs: 800 });
  const { page, log } = P;
  const base = await domState(page);
  await connect(page);
  await page.evaluate((t) => sessionStorage.setItem('ecuAdminToken', t), ADMIN_TOKEN);
  const n0 = (await tx(page)).length;

  // 1. ECU-provided strings
  await page.evaluate((pl) => {
    const e = window.__ecu;
    // WiFi scan list (SSID, RSSI, security), with separators the parser uses
    e.emit('WIFISCAN:' + pl.map((p, i) => p.replace(/[|,]/g, ' ') + ',' + (-40 - i) + ',' + p.replace(/[|,]/g, ' ')).join('|'));
    for (const p of pl) e.emit(p);                                   // raw console lines
    e.emit('ERR:REFUSED|' + pl[0] + '|' + pl[1]);
    e.emit('EV:BOOT|RST=' + pl[0] + '|VER=' + pl[2] + '|PROTO=2|BUILD=' + pl[1]);
    e.emit('EV:' + pl[4]);
    e.emit('CONFIG_DATA|START_SET=1200|PUMP_SET=1150|START_STEP=10|PUMP_STEP=5|PEGT_MAX=740|EGT_MAX=800|MAX_RPM=160000|WIFI_SSID=' + pl[2] +
      '|OTA_URL=' + pl[0] + '|PPR=1|RPM_FILTER=60|RPM_EDGE=' + pl[3] + '|LINK_TO=3000|PROTO=2|BUILD=' + pl[0]);
    e.fields = { VER: pl[0], SD: pl[1], OTA: pl[2], WIFI: pl[4], SIG: pl[3], TRIP: pl[0], LINK: pl[1] };
  }, PAYLOADS);
  await sleep(1200);
  await page.evaluate(() => { window.__ecu.fields = {}; });
  // operator clicks SSIDs from the hostile list: a name "set wifi" can carry fills the input only (as text); a name
  // with '"' (cannot be sent) is not taken at all
  await page.evaluate(() => openWifiModal());
  await sleep(200);
  const items = await page.$$('#wifiScanList > div');
  const ssidBefore = await page.inputValue('#wifiSsidInput');
  if (items.length) await items[0].click();
  await sleep(200);
  const ssidQuote = await page.inputValue('#wifiSsidInput');
  if (items.length > 1) await items[1].click();
  await sleep(300);
  let st = await domState(page);
  T.check('ECU strings: no script ran', st.xss === undefined, st.xss);
  T.check('ECU strings: no markup element created (img/svg/iframe/handlers)', st.bad === base.bad, { before: base.bad, after: st.bad });
  T.check('ECU strings: no script element added', st.scripts === base.scripts && st.inlineScripts === base.inlineScripts, st);
  const ssidItems = await page.$$eval('#wifiScanList > div b', (bs) => bs.map(b => b.textContent));
  T.check('SSID list shows the hostile names as plain text', ssidItems.length === PAYLOADS.length && ssidItems[0].includes('<img'), ssidItems.slice(0, 2));
  const consoleText = await page.evaluate(() => consoleText('console') + consoleText('webStatusConsole'));
  T.check('console shows the hostile lines as text', consoleText.includes(P_SCRIPT) && consoleText.includes(P_IFR));
  const ssidVal = await page.inputValue('#wifiSsidInput');
  T.check('clicking a hostile SSID only fills the input', ssidVal === P_SCRIPT, ssidVal);
  T.check('a hostile SSID with \'"\' is not taken (set wifi cannot carry it)', ssidQuote === ssidBefore, ssidQuote);
  const cmds = (await tx(page)).slice(n0).map(e => e.cmd).filter(c => c !== 'hb');
  T.check('no command written to the ECU because of the hostile strings (only getcfg re-read after EV:BOOT allowed)',
    cmds.every(c => c === 'getcfg'), cmds);

  // 2. server strings: firmware version + AI markdown
  await page.evaluate(() => { document.getElementById('wifiConfigModal').style.display = 'none'; openFirmwareModal(); });
  await sleep(500);
  const verTxt = await page.textContent('#fwModalVerBadge');
  T.check('server firmware version shown as text', verTxt.includes('<img'), verTxt);
  const webVer = await page.textContent('#webUiVerLabel');
  T.check('invalid /api/version string ignored ("Web UI vX.Y" marker kept)', /^Web UI v\d+\.\d+$/.test(webVer), webVer);
  await page.evaluate(() => closeFirmwareModal());
  await page.evaluate(async () => { await analyzeConsoleData(false); });
  await sleep(500);
  const ai = await page.evaluate(() => {
    const r = document.getElementById('aiResult');
    const tags = Array.from(r.querySelectorAll('*')).map(e => e.tagName.toLowerCase());
    const attrs = Array.from(r.querySelectorAll('*')).flatMap(e => Array.from(e.attributes).map(a => a.name)).filter(a => a !== 'class');
    return { tags: Array.from(new Set(tags)), attrs, text: r.textContent };
  });
  T.check('AI markdown: only formatting tags, no attributes from the server',
    ai.tags.every(t => ['div', 'h1', 'h2', 'h3', 'strong', 'em', 'code', 'li', 'br', 'blockquote', 'ul', 'p'].includes(t)) && ai.attrs.length === 0, ai);
  T.check('AI markdown: payloads visible as text, formatting kept', ai.text.includes('<img src=x onerror') && ai.text.includes('<script>') && ai.tags.includes('strong') && ai.tags.includes('h2'), ai.text.slice(0, 200));
  T.check('AI markdown: entity text not decoded into markup', ai.text.includes('&lt;img'), ai.text.slice(-80));
  st = await domState(page);
  T.check('server strings: no script ran / no markup created', st.xss === undefined && st.bad === base.bad, st);
  T.check('AI request carried the Bearer token', P.srv.auth.some(a => a.path === '/api/analyze-logs' && a.authorization === 'Bearer ' + ADMIN_TOKEN), P.srv.auth);
  const body = (P.srv.bodies.find(b => b.path === '/api/analyze-logs') || {}).body || '';
  T.check('AI request body: WiFi scan lines and IPs not sent', !/WIFISCAN/.test(body), body.length);

  // 3. storage: poisoned localStorage keys do not inject anything
  await page.evaluate((p) => { localStorage.setItem('autoScrollSerial', p); localStorage.setItem('ecu_safety_thresholds_v1', p); }, P_IMG);
  await page.reload();
  await page.waitForFunction(() => document.readyState === 'complete');
  await sleep(500);
  st = await domState(page);
  T.check('poisoned localStorage: page loads, nothing injected', st.xss === undefined && st.bad === base.bad, st);

  T.check('zero CSP violations under the task CSP', log.csp.length === 0 && st.csp.length === 0, log.csp.concat(st.csp));
  T.check('no dialogs, no page errors', log.dialogs.length === 0 && log.pageErrors.length === 0, log.pageErrors.concat(log.dialogs));
  await P.close();
});
