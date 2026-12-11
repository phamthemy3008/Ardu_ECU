// s02: after connecting to a protocol-v2 ECU the page only sends getcfg (once) and hb; DTR/RTS are released;
// a poisoned localStorage threshold is never pushed; the form shows what CONFIG_DATA says; BUILD vs server md5.
const { openPage, connect, tx, Tester, sleep } = require('./lib');

new Tester('s02').run(async (T) => {
  // Server md5 starts with the ECU BUILD -> "đúng bản"
  let P = await openPage({ ecu: { poisonLocalStorage: true }, server: { md5: 'deadbeef99999999aaaaaaaaaaaaaaaa' } });
  let { page } = P;
  await connect(page);
  await sleep(4000);
  const t = await tx(page);
  const cmds = t.map(e => e.cmd);
  const uniq = [...new Set(cmds)];
  T.check('only getcfg/hb were sent in the first 4 s', uniq.every(c => c === 'getcfg' || c === 'hb'), uniq);
  T.check('getcfg sent exactly once', cmds.filter(c => c === 'getcfg').length === 1, cmds.filter(c => c === 'getcfg').length);
  T.check('no loadcfg / set / savecfg ever sent', !cmds.some(c => /^(loadcfg|savecfg|set )/.test(c)));
  T.check('hb is being sent (>= 6 in 4 s)', cmds.filter(c => c === 'hb').length >= 6, cmds.filter(c => c === 'hb').length);
  T.check('every frame carries a valid CRC', t.every(e => e.crcOk === true), t.filter(e => e.crcOk !== true).slice(0, 3));
  const firstTele = await page.evaluate(() => window.__ecu.rx.find(r => r.line.startsWith('WEB_DATA|')).t);
  T.check('no hb before the first PROTO=2 telemetry line', t.filter(e => e.cmd === 'hb').every(e => e.t >= firstTele));
  const sig = await page.evaluate(() => window.__signals);
  T.check('DTR and RTS released with two calls, RTS first (never both in one call)', JSON.stringify(sig) === JSON.stringify([{ requestToSend: false }, { dataTerminalReady: false }]), sig);
  const oo = await page.evaluate(() => window.__openOpts[0]);
  T.check('port opened at 115200', oo && oo.baudRate === 115200, oo);
  const vals = await page.evaluate(() => ({ p: document.getElementById('cfgPegtMax').value, e: document.getElementById('cfgEgtMax').value, r: document.getElementById('cfgMaxRpm').value, src: document.getElementById('cfgSource').textContent, extra: document.getElementById('cfgExtra').textContent, ls: localStorage.getItem('ecu_safety_thresholds_v1') }));
  T.check('threshold inputs show the ECU values (740/800/160000), not localStorage 2000', vals.p === '740' && vals.e === '800' && vals.r === '160000', vals);
  T.check('config source line says the values come from CONFIG_DATA', vals.src.includes('ECU báo về'), vals.src);
  T.check('extra config shown (PPR/RPM_FILTER/LINK_TO)', /PPR=1/.test(vals.extra) && /LINK_TO=3000/.test(vals.extra), vals.extra);
  T.check('page never rewrote the poisoned localStorage key', vals.ls && vals.ls.includes('2000'));
  const b = await page.evaluate(() => ({ build: document.getElementById('ecuBuild').textContent, match: document.getElementById('buildMatch').textContent, ver: document.getElementById('ecuVersion').textContent }));
  T.check('BUILD shown next to VER', b.build.includes('deadbeef') && b.ver === '8.1', b);
  T.check('BUILD matches server md5 -> "ECU đang chạy đúng bản trên server"', b.match.includes('ECU đang chạy đúng bản trên server'), b.match);
  const chips = await page.evaluate(() => ({ link: document.getElementById('sbLink').textContent, live: document.getElementById('sbLive').textContent }));
  T.check('safety bar shows connected + ARMED link and safe outputs', chips.link.includes('ĐÃ KẾT NỐI') && chips.link.includes('ARMED') && chips.live.includes('AN TOÀN'), chips);
  T.check('no console errors', P.log.errors.length === 0 && P.log.pageErrors.length === 0, P.log.errors.concat(P.log.pageErrors));
  await P.close();

  // Server md5 differs -> "KHÁC"
  P = await openPage({ server: { md5: '0123456789abcdef0123456789abcdef' } });
  page = P.page;
  await connect(page);
  await sleep(800);
  const m2 = await page.textContent('#buildMatch');
  T.check('BUILD differs from server md5 -> warns "KHÁC"', m2.includes('KHÁC'), m2);
  // A reboot (EV:BOOT) re-reads the configuration once
  await page.evaluate(() => window.__ecu.emit('EV:BOOT|RST=POWERON|VER=8.1|PROTO=2|BUILD=deadbeef'));
  await sleep(600);
  const g = (await tx(page)).filter(e => e.cmd === 'getcfg').length;
  T.check('EV:BOOT triggers exactly one more getcfg', g === 2, g);
  await P.close();
});
