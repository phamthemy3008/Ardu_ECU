// s15: the dashboard never changes ECU configuration on its own: poisoned localStorage is ignored, "Mặc Định" only fills
// the form, invalid values are refused locally, a manual send is verified against CONFIG_DATA, loadcfg needs 2 clicks.
const { openPage, connect, tx, Tester, sleep, toasts } = require('./lib');

new Tester('s15').run(async (T) => {
  const P = await openPage({ ecu: { poisonLocalStorage: true } });
  const { page } = P;
  await connect(page);
  await sleep(1500);
  const cmdsNow = async () => (await tx(page)).map(e => e.cmd).filter(c => c !== 'hb');
  T.check('connect: no set/loadcfg/savecfg sent', !(await cmdsNow()).some(c => /^(set |loadcfg|savecfg)/.test(c)), await cmdsNow());
  // "Mặc Định" only fills
  const n0 = (await tx(page)).length;
  await page.click('button[onclick="resetDefaultSafetySettings()"]');
  await sleep(300);
  const after = (await tx(page)).slice(n0).map(e => e.cmd).filter(c => c !== 'hb');
  T.check('"Mặc Định" fills the form but sends nothing', after.length === 0 && (await page.inputValue('#cfgPegtMax')) === '740', after);
  T.check('form says the defaults are not sent yet', (await page.textContent('#cfgSource')).includes('chưa gửi'));
  // invalid values refused locally
  for (const [id, v] of [['#cfgPegtMax', '99999'], ['#cfgEgtMax', ''], ['#cfgMaxRpm', '1e9'], ['#cfgPegtMax', '-5']]) {
    await page.evaluate(() => { document.getElementById('cfgPegtMax').value = '700'; document.getElementById('cfgEgtMax').value = '780'; document.getElementById('cfgMaxRpm').value = '150000'; });
    await page.fill(id, v);
    const n = (await tx(page)).length;
    await page.click('button[onclick="saveAndSendSafetySettings()"]');
    await sleep(250);
    const c = (await tx(page)).slice(n).map(e => e.cmd).filter(x => x !== 'hb');
    T.check(`invalid ${id}="${v}" -> nothing sent`, c.length === 0, c);
  }
  // valid send -> set x3 + getcfg, verified
  await page.evaluate(() => { document.getElementById('cfgPegtMax').value = '700'; document.getElementById('cfgEgtMax').value = '780'; document.getElementById('cfgMaxRpm').value = '150000'; });
  let n = (await tx(page)).length;
  await page.click('button[onclick="saveAndSendSafetySettings()"]');
  await sleep(700);
  let c = (await tx(page)).slice(n).map(e => e.cmd).filter(x => x !== 'hb');
  T.check('manual send: set pegtmax/egtmax/maxrpm then getcfg', JSON.stringify(c) === JSON.stringify(['set pegtmax 700', 'set egtmax 780', 'set maxrpm 150000', 'getcfg']), c);
  T.check('ECU confirmation reported', (await toasts(page)).some(t => t.includes('ECU đã xác nhận ngưỡng mới')));
  T.check('localStorage not used for thresholds', (await page.evaluate(() => localStorage.getItem('ecu_safety_thresholds_v1'))).includes('2000'));
  // ECU ignores the set -> mismatch reported, form shows the ECU's real values
  await page.evaluate(() => { window.__ecu.ignoreSet = true; document.getElementById('cfgPegtMax').value = '650'; });
  await page.click('button[onclick="saveAndSendSafetySettings()"]');
  await sleep(700);
  T.check('ECU kept old values -> "KHÁC" warning', (await toasts(page)).some(t => t.includes('ECU báo ngưỡng KHÁC')));
  T.check('form shows the ECU value again (700), not the unsent 650', (await page.inputValue('#cfgPegtMax')) === '700');
  // ECU answers nothing -> timeout warning
  await page.evaluate(() => { window.__ecu.ignoreSet = false; window.__ecu.dropConfig = true; });
  await page.click('button[onclick="saveAndSendSafetySettings()"]');
  await sleep(3800);
  T.check('no CONFIG_DATA within 3 s -> "chưa xác nhận" warning', (await toasts(page)).some(t => t.includes('ECU chưa xác nhận ngưỡng an toàn')));
  await page.evaluate(() => { window.__ecu.dropConfig = false; });
  // loadcfg needs two clicks
  n = (await tx(page)).length;
  await page.click('button[onclick="loadSdConfig()"]');
  await sleep(300);
  c = (await tx(page)).slice(n).map(e => e.cmd).filter(x => x !== 'hb');
  T.check('"Tải Config SD" first click sends nothing (asks to confirm)', c.length === 0 && (await toasts(page)).some(t => t.includes('GHI ĐÈ')), c);
  await page.click('button[onclick="loadSdConfig()"]');
  await sleep(300);
  c = (await tx(page)).slice(n).map(e => e.cmd).filter(x => x !== 'hb');
  T.check('second click sends loadcfg then re-reads config', c[0] === 'loadcfg' && c.includes('getcfg'), c);
  T.check('no console errors', P.log.errors.length === 0 && P.log.pageErrors.length === 0, P.log.errors.concat(P.log.pageErrors));
  await P.close();
});
