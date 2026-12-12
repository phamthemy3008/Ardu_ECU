// s35: "Lệnh nâng cao" command line (one firmware command, only while the engine is not live):
//  - disabled with a reason before connecting, while telemetry is stale and while LIVE=1 (focus leaves the field, so
//    Space is the E-STOP key again);
//  - Enter sends the typed line through the normal queue (CRC): set sdlog on, sdstatus, rpmdetail on; the field clears;
//  - pump / valve1 / valve2 / ign / starter (except "... off") and coolstop are NOT sent; "pump off" is;
//  - a typed estop / alloff goes through the STOP lane (sent at once, "(ưu tiên)"); estop within 2 s of ALL-OFF -> alloff;
//  - a paste with line breaks becomes ONE line; non-ASCII or > 120 characters -> nothing sent; Enter key repeat ignored;
//  - Space inside the field types a space (no STOP); Escape leaves the field, Space then stops;
//  - "set wifi" typed there is masked in the console like everywhere else.
const { openPage, connect, ecuSet, tx, Tester, sleep, toasts } = require('./lib');

new Tester('s35').run(async (T) => {
  const P = await openPage({ server: { csp: 'task' } });
  const { page, log } = P;
  const state = () => page.evaluate(() => ({ disabled: $('advCmdInput').disabled, text: $('advCmdState').textContent, focused: document.activeElement === $('advCmdInput') }));
  const mark = async () => (await tx(page)).length;
  const since = async (n) => (await tx(page)).slice(n).filter(e => e.cmd !== 'hb');
  const last = async (re) => (await toasts(page)).filter(t => re.test(t)).pop() || '';
  const submit = async (text) => { await page.fill('#advCmdInput', text); await page.press('#advCmdInput', 'Enter'); await sleep(300); };

  let s = await state();
  T.check('before connecting: disabled, "Chưa kết nối ECU."', s.disabled && s.text === 'Chưa kết nối ECU.', s);
  await connect(page);
  await sleep(600);
  await page.click('#advCmdBox > summary');
  s = await state();
  T.check('connected, LIVE=0, telemetry fresh: enabled', !s.disabled && /Sẵn sàng/.test(s.text), s);
  T.check('help next to the field: Space types a space, how to stop (button / Escape then Space)', /Space gõ dấu cách, không dừng máy/.test(await page.textContent('#advCmdBox')) && /Escape/.test(await page.textContent('#advCmdBox')));

  for (const cmd of ['set sdlog on', 'sdstatus', 'rpmdetail on']) {
    const n = await mark();
    await submit(cmd);
    const out = await since(n);
    T.check(`"${cmd}" + Enter -> sent once with a valid CRC, field cleared`, out.length === 1 && out[0].raw.replace(/#[0-9A-F]{2}$/, '') === cmd && out[0].crcOk === true && (await page.inputValue('#advCmdInput')) === '', out.map(e => e.raw));
  }
  for (const cmd of ['pump 1200', 'valve1 on', 'valve2 on', 'ign on', 'starter 1300', 'coolstop', 'PUMP 1100']) {
    const n = await mark();
    await submit(cmd);
    T.check(`"${cmd}" -> NOT sent ("dùng các nút điều khiển")`, (await since(n)).length === 0 && /KHÔNG gửi từ ô lệnh nâng cao — dùng các nút điều khiển/.test(await last(/KHÔNG gửi từ ô lệnh/)), (await since(n)).map(e => e.raw));
  }
  for (const cmd of ['pump off', 'ign off']) {
    const n = await mark();
    await submit(cmd);
    T.check(`"${cmd}" (switching off) -> sent`, (await since(n)).map(e => e.cmd).join() === cmd);
  }
  // STOP words: priority lane
  let n = await mark();
  await submit('estop');
  let out = (await since(n)).map(e => e.cmd);
  let cons = await page.evaluate(() => consoleText('console'));
  T.check('typed "estop" -> sent through the STOP lane ("TX -> estop (ưu tiên)")', out[0] === 'estop' && /TX -> estop \(ưu tiên\)/.test(cons), out);
  await sleep(1700);
  n = await mark();
  await submit('alloff');
  out = (await since(n)).map(e => e.cmd);
  cons = await page.evaluate(() => consoleText('console'));
  T.check('typed "alloff" -> STOP lane', out[0] === 'alloff' && /TX -> alloff \(ưu tiên\)/.test(cons), out);
  // "estop" typed within 2 s of ALL-OFF behaves like the Space key: ALL-OFF again (the starter is not restarted)
  await submit('estop');
  out = (await since(n)).map(e => e.cmd);
  T.check('typed "estop" < 2 s after ALL-OFF -> "alloff" again (same rule as Space)', JSON.stringify(out.slice(0, 2)) === '["alloff","alloff"]' && /Vừa TẮT TOÀN BỘ < 2 s/.test(await last(/Vừa TẮT TOÀN BỘ/)), out);
  await sleep(2200);

  // paste with line breaks -> one line
  n = await mark();
  await page.fill('#advCmdInput', '');
  await page.focus('#advCmdInput');
  await page.keyboard.insertText('sdstatus\npump 1200');
  await page.press('#advCmdInput', 'Enter');
  await sleep(400);
  out = await since(n);
  T.check('paste with a line break -> at most one line sent, never "pump 1200" on its own', out.length <= 1 && !out.some(e => e.cmd === 'pump 1200') && !out.some(e => /\n/.test(e.raw)), out.map(e => e.raw));
  // non-ASCII / too long
  for (const bad of ['set sdlog ôn', 'status ' + 'x'.repeat(125)]) {
    n = await mark();
    await page.evaluate((v) => { $('advCmdInput').value = v; }, bad);
    await page.press('#advCmdInput', 'Enter');
    await sleep(300);
    T.check(`${bad.length > 100 ? '> 120 characters' : 'non-ASCII'} -> nothing sent, warning`, (await since(n)).length === 0 && /chỉ ký tự ASCII, tối đa 120 ký tự — KHÔNG gửi/.test(await last(/Lệnh nâng cao/)), (await since(n)).map(e => e.raw));
  }
  // Enter key repeat ignored
  n = await mark();
  await page.fill('#advCmdInput', 'status');
  await page.evaluate(() => $('advCmdInput').dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', repeat: true, bubbles: true, cancelable: true })));
  await sleep(300);
  T.check('Enter with key repeat -> nothing sent', (await since(n)).length === 0);
  await page.press('#advCmdInput', 'Enter');
  await sleep(300);
  T.check('then a normal Enter -> "status" sent once', (await since(n)).map(e => e.cmd).join() === 'status');
  // Space types a space, Escape leaves, then Space stops
  n = await mark();
  await page.focus('#advCmdInput');
  await page.keyboard.type('set sdlog off');
  await sleep(200);
  T.check('Space inside the field types a space, no STOP sent', (await page.inputValue('#advCmdInput')) === 'set sdlog off' && (await since(n)).length === 0, await page.inputValue('#advCmdInput'));
  await page.keyboard.press('Escape');
  s = await state();
  T.check('Escape leaves the field', !s.focused, s);
  await page.keyboard.press('Space');
  await sleep(300);
  T.check('Space after Escape -> estop', (await since(n)).map(e => e.cmd)[0] === 'estop', (await since(n)).map(e => e.cmd));
  await sleep(1700);
  await page.fill('#advCmdInput', '');
  // set wifi masked
  n = await mark();
  await submit('set wifi "Lab" pass  word');
  out = await since(n);
  cons = await page.evaluate(() => consoleText('console'));
  T.check('"set wifi" sent unchanged (CRC ok), password masked in the console', out.length === 1 && /^set wifi "Lab" pass {2}word#[0-9A-F]{2}$/.test(out[0].raw) && out[0].crcOk && !/pass {2}word/.test(cons) && /set wifi "Lab" \*\*\*\*/.test(cons), out.map(e => e.raw));

  // engine live -> disabled, focus released, Space stops
  await page.focus('#advCmdInput');
  await ecuSet(page, 'ecu.st.start = 1300;');
  await sleep(600);
  s = await state();
  T.check('LIVE=1 -> disabled with the reason, focus released', s.disabled && /Động cơ đang hoạt động \(LIVE=1\)/.test(s.text) && !s.focused, s);
  n = await mark();
  await page.keyboard.press('Space');
  await sleep(300);
  T.check('Space while live -> estop', (await since(n)).map(e => e.cmd)[0] === 'estop', (await since(n)).map(e => e.cmd));
  n = await mark();
  await page.evaluate(() => { $('advCmdInput').value = 'sdstatus'; submitAdvCmd(); });
  await sleep(300);
  T.check('submit while live (programmatic) -> nothing sent, reason shown', (await since(n)).filter(e => e.cmd === 'sdstatus').length === 0 && /Lệnh nâng cao bị khóa: Động cơ đang hoạt động/.test(await last(/Lệnh nâng cao bị khóa/)));
  await ecuSet(page, 'ecu.st.start = 1000; ecu.st.purge = 0;');
  await sleep(2200);
  s = await state();
  T.check('LIVE=0 again -> enabled', !s.disabled, s);
  // stale telemetry
  await ecuSet(page, 'ecu.telemetry = false;');
  await sleep(2500);
  s = await state();
  T.check('stale telemetry -> disabled ("Chưa có telemetry mới")', s.disabled && /Chưa có telemetry mới/.test(s.text), s);
  await ecuSet(page, 'ecu.telemetry = true;');
  await sleep(600);
  T.check('no page errors, no blocking dialogs', log.pageErrors.length === 0 && log.errors.length === 0 && log.dialogs.length === 0, log.pageErrors.concat(log.errors));
  await P.close();
});
