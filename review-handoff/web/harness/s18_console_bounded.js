// s18: console panels stay bounded with 20,000+ lines: the DOM keeps ~2000 lines, the append cost stays flat
// (no O(n) per line), auto-scroll follows the newest line (once per frame), copy / download return the full
// in-memory history (not just what is on screen), and E-stop latency is not hurt by a console flood.
const { openPage, connect, tx, Tester, sleep, fs } = require('./lib');

new Tester('s18').run(async (T) => {
  const P = await openPage({ server: { csp: 'task' } });
  const { page, log, ctx, srv } = P;
  await ctx.grantPermissions(['clipboard-read', 'clipboard-write'], { origin: srv.origin });

  // 1. 20,000 lines through logConsole: per-1000-line batch times
  const r = await page.evaluate(async () => {
    const times = [];
    for (let b = 0; b < 20; b++) {
      const t0 = performance.now();
      for (let i = 0; i < 1000; i++) logConsole('line ' + (b * 1000 + i) + ' <b>not bold</b>');
      times.push(performance.now() - t0);
      await new Promise(r => requestAnimationFrame(() => r()));
    }
    await new Promise(r => requestAnimationFrame(() => requestAnimationFrame(r)));
    const c = document.getElementById('console');
    return { times, dom: c.childElementCount, bold: c.querySelectorAll('b').length, atBottom: Math.abs(c.scrollTop + c.clientHeight - c.scrollHeight) < 4,
      last: c.lastElementChild.textContent, first: c.firstElementChild.textContent };
  });
  const firstAvg = (r.times[1] + r.times[2] + r.times[3]) / 3;
  const lastAvg = (r.times[17] + r.times[18] + r.times[19]) / 3;
  T.check('DOM bounded to 2000 lines after 20,000 appends', r.dom === 2000, r.dom);
  T.check('oldest lines dropped from the screen, newest kept', r.first === 'line 18000 <b>not bold</b>' && r.last === 'line 19999 <b>not bold</b>', [r.first, r.last]);
  T.check('lines are text (no markup)', r.bold === 0);
  T.check('append cost flat (last 3k lines not slower than 2.5x the first 3k)', lastAvg <= Math.max(2.5 * firstAvg, firstAvg + 15), { firstAvg: firstAvg.toFixed(1), lastAvg: lastAvg.toFixed(1), times: r.times.map(t => t.toFixed(1)) });
  T.check('1000 appends take < 150 ms', Math.max(...r.times) < 150, Math.max(...r.times).toFixed(1));
  T.check('auto-scroll keeps the newest line visible', r.atBottom);

  // 2. copy and download give the full in-memory history (ring of 20,000)
  await page.evaluate(() => logConsole('final line'));
  await page.evaluate(async () => { await copyConsole('console'); });
  const clip = await page.evaluate(() => navigator.clipboard.readText());
  const clipLines = clip.split('\n');
  T.check('copy returns the 20,000 most recent lines + a "dropped" note', clipLines.length === 20001 && /dòng cũ hơn đã bỏ/.test(clipLines[0]) && clipLines[20000] === 'final line', { n: clipLines.length, first: clipLines[0], last: clipLines[clipLines.length - 1] });
  const [dl] = await Promise.all([page.waitForEvent('download'), page.evaluate(() => downloadConsole('console'))]);
  const body = fs.readFileSync(await dl.path(), 'utf8');
  T.check('download returns the same text as copy', body === clip, { dl: body.length, clip: clip.length });

  // 3. auto-scroll off: the view is not moved by new lines
  await page.evaluate(() => { toggleAutoScroll('serial', false); const c = document.getElementById('console'); c.scrollTop = 100; });
  await page.evaluate(async () => { for (let i = 0; i < 50; i++) logConsole('x' + i); await new Promise(r => requestAnimationFrame(() => requestAnimationFrame(r))); });
  const st = await page.evaluate(() => document.getElementById('console').scrollTop);
  T.check('auto-scroll off: scroll position not forced to the bottom', st < 400, st);
  await page.evaluate(() => toggleAutoScroll('serial', true));

  // 4. clear empties both the screen and the history
  await page.evaluate(() => clearConsole('console'));
  T.check('clear empties screen and history', await page.evaluate(() => document.getElementById('console').childElementCount === 0 && consoleText('console') === ''));

  // 5. flood from the ECU (10,000 lines, telemetry console too) while connected: E-stop still immediate
  await connect(page);
  await page.evaluate(() => { const e = window.__ecu; for (let i = 0; i < 10000; i++) e.emit('noise ' + i + ' <img src=x onerror="window.__xss=1">'); });
  await sleep(300);
  const n0 = (await tx(page)).length;
  const k0 = await page.evaluate(() => performance.now());
  await page.keyboard.press('Space');
  await page.waitForFunction((n) => window.__ecu.tx.slice(n).some(e => e.cmd === 'estop'), n0, { timeout: 3000 });
  const est = (await tx(page)).slice(n0).find(e => e.cmd === 'estop');
  T.check('E-stop written promptly during/after a 10,000-line flood (< 250 ms)', est && est.t - k0 < 250, est && (est.t - k0).toFixed(1));
  const after = await page.evaluate(() => ({ c: document.getElementById('console').childElementCount, w: document.getElementById('webStatusConsole').childElementCount, xss: window.__xss }));
  T.check('both consoles still bounded, nothing executed', after.c <= 2000 && after.w <= 2000 && after.xss === undefined, after);
  T.check('no CSP violations / page errors', log.csp.length === 0 && log.pageErrors.length === 0 && (await page.evaluate(() => window.__csp.length)) === 0, log.csp.concat(log.pageErrors));
  await P.close();
});
