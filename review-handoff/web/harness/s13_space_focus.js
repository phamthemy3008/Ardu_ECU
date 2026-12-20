// s13: Space = E-stop from every focus target except text-entry fields; key auto-repeat ignored; focused buttons /
// checkboxes / sliders never act on Space; works inside modals and with the link-lost banner; '[' ']' and End keys.
const { openPage, connect, tx, Tester, sleep } = require('./lib');

new Tester('s13').run(async (T) => {
  const P = await openPage({});
  const { page } = P;
  await connect(page);
  await sleep(300);
  const ESTOP_TARGETS = [
    ['body', null],
    ['pump slider', '#pumpSlider'],
    ['starter slider', '#starterSlider'],
    ['IGN toggle button', 'button[onclick="toggleCmd(\'ign\')"]'],
    ['ramp checkbox', '#pumpRampToggle'],
    ['number input (step)', '#pumpStepVal'],
    ['safety-bar ALL-OFF button', '#sbAllOff'],
    ['connect button', '#connectBtn'],
  ];
  for (const [name, sel] of ESTOP_TARGETS) {
    const before = await page.evaluate(() => ({ n: window.__ecu.tx.length, ramp: document.getElementById('pumpRampToggle').checked, pump: document.getElementById('pumpSlider').value }));
    if (sel) await page.focus(sel); else await page.evaluate(() => document.activeElement && document.activeElement.blur());
    await page.keyboard.press('Space');
    await sleep(350);
    const after = await page.evaluate(() => ({ ramp: document.getElementById('pumpRampToggle').checked, pump: document.getElementById('pumpSlider').value }));
    const cmds = (await tx(page)).slice(before.n).map(e => e.cmd).filter(c => c !== 'hb');
    T.check(`focus on ${name}: Space -> exactly one estop and nothing else`, cmds.length === 1 && cmds[0] === 'estop', cmds);
    T.check(`focus on ${name}: focused control did not act`, after.ramp === before.ramp && after.pump === before.pump, { before, after });
    await sleep(1300);
  }
  // Text-entry fields keep Space for typing
  await page.evaluate(() => { document.getElementById('wifiConfigModal').style.display = 'flex'; switchWifiTab('wifi'); });
  for (const sel of ['#wifiSsidInput', '#wifiPassInput']) {
    const n = await page.evaluate(() => window.__ecu.tx.length);
    await page.fill(sel, 'ab');
    await page.focus(sel);
    await page.keyboard.press('Space');
    await page.keyboard.type('c');
    await sleep(300);
    const cmds = (await tx(page)).slice(n).map(e => e.cmd).filter(c => c !== 'hb');
    T.check(`text field ${sel}: Space types a space, no estop`, cmds.length === 0 && (await page.inputValue(sel)) === 'ab c', { cmds, v: await page.inputValue(sel) });
  }
  // Inside an open modal (focus on a modal button) -> estop
  {
    const n = await page.evaluate(() => window.__ecu.tx.length);
    await page.focus('#wifiConfigModal button');
    await page.keyboard.press('Space');
    await sleep(300);
    const cmds = (await tx(page)).slice(n).map(e => e.cmd).filter(c => c !== 'hb');
    T.check('modal open, focus on a modal button: Space -> estop only', cmds.length === 1 && cmds[0] === 'estop', cmds);
    await page.evaluate(() => closeWifiModal());
    await sleep(1300);
  }
  // Auto-repeat: holding Space sends one estop
  {
    await page.evaluate(() => document.activeElement && document.activeElement.blur());
    const n = await page.evaluate(() => window.__ecu.tx.length);
    await page.keyboard.down('Space');
    for (let i = 0; i < 6; i++) { await sleep(40); await page.keyboard.down('Space'); }
    await page.keyboard.up('Space');
    await sleep(400);
    const reps = await page.evaluate(() => window.__keys.filter(k => k.code === 'Space' && k.repeat).length);
    const cmds = (await tx(page)).slice(n).map(e => e.cmd).filter(c => c === 'estop');
    T.check('held Space (auto-repeat) -> exactly one estop', reps >= 6 && cmds.length === 1, { reps, estops: cmds.length });
    await sleep(1300);
  }
  // Link-lost banner visible -> Space still works (writes estop if port still writable)
  {
    await page.evaluate(() => { window.__ecu.telemetry = false; });
    await sleep(2400);
    const n = await page.evaluate(() => window.__ecu.tx.length);
    await page.keyboard.press('Space');
    await sleep(200);
    const cmds = (await tx(page)).slice(n).map(e => e.cmd);
    T.check('link-lost banner shown: Space still writes estop', (await page.evaluate(() => document.getElementById('disconnectOverlay').classList.contains('show'))) && cmds.includes('estop'), cmds);
    await page.evaluate(() => { window.__ecu.telemetry = true; });
    await sleep(1500);
  }
  // '[' in a number field does not adjust; End on a focused slider does not jump to 2000
  {
    await page.evaluate(() => { window.__ecu.st.v1 = 1; });
    await sleep(2300);
    const n = await page.evaluate(() => window.__ecu.tx.length);
    await page.focus('#pumpStepVal');
    await page.keyboard.press('[');
    await page.focus('#pumpSlider');
    await page.keyboard.press('End');
    await page.keyboard.press('PageUp');
    await sleep(300);
    const cmds = (await tx(page)).slice(n).map(e => e.cmd).filter(c => c !== 'hb');
    T.check("'[' in a number field and End/PageUp on a slider send nothing", cmds.length === 0 && (await page.inputValue('#pumpSlider')) !== '2000', cmds);
    await page.evaluate(() => document.activeElement.blur());
    await page.keyboard.press(']');
    await sleep(300);
    const c2 = (await tx(page)).slice(n).map(e => e.cmd).filter(c => c !== 'hb');
    T.check("']' outside inputs adjusts starter and pump one step", c2.some(c => /^starter /.test(c)) && c2.some(c => /^pump /.test(c)), c2);
  }
  T.check('no console errors', P.log.errors.length === 0 && P.log.pageErrors.length === 0, P.log.errors.concat(P.log.pageErrors));
  await P.close();
});
