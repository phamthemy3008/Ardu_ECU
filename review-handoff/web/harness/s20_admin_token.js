// s20: admin token for POST /api/firmware/upload-bin and POST /api/analyze-logs: small in-page modal (no prompt()),
// kept in sessionStorage only, sent as "Authorization: Bearer"; missing token -> asked first, cancel -> nothing sent;
// 401 -> token dropped and asked again; 503 admin_token_not_configured -> owner must set ADMIN_TOKEN; success fills
// the OTA URL only. E-stop stays usable while the modal is open.
const { openPage, connect, tx, Tester, sleep, visible, fs } = require('./lib');
const { ADMIN_TOKEN, REAL_FW } = require('./server');

const FW = fs.readFileSync(REAL_FW);
const modalOpen = (page) => visible(page, '#adminTokenModal');
async function pickFile(page) {
  await page.setInputFiles('#binFileInput', { name: 'firmware.bin', mimeType: 'application/octet-stream', buffer: FW });
}

new Tester('s20').run(async (T) => {
  // ---------- missing token, cancel, short token, valid token ----------
  {
    const P = await openPage({ server: { csp: 'task', admin: 'ok' } });
    const { page, log, srv } = P;
    await connect(page);
    await page.evaluate(() => openWifiModal());
    await pickFile(page);
    await page.evaluate(() => { window.__up = uploadBinFile(); });
    await page.waitForFunction(() => getComputedStyle(document.getElementById('adminTokenModal')).display !== 'none', null, { timeout: 3000 });
    T.check('missing token: in-page modal asks for it, nothing sent yet', (await modalOpen(page)) && srv.auth.length === 0, srv.auth);
    T.check('modal explains what the token is for', /tải firmware lên server/.test(await page.textContent('#adminTokenReason')));
    T.check('token field is a password field', (await page.getAttribute('#adminTokenInput', 'type')) === 'password');
    // E-stop still clickable over the modal
    const n0 = (await tx(page)).length;
    await page.mouse.click(...(await page.evaluate(() => { const r = document.getElementById('sbEstop').getBoundingClientRect(); return [r.left + r.width / 2, r.top + r.height / 2]; })));
    await sleep(400);
    T.check('E-stop clickable while the token modal is open', (await tx(page)).slice(n0).some(e => e.cmd === 'estop'));
    // cancel
    await page.click('#adminTokenCancel');
    await page.evaluate(() => window.__up);
    T.check('cancel: no request sent, error shown in-page', srv.auth.length === 0 && /đã hủy — chưa nhập token/.test(await page.textContent('#uploadStatusText')), await page.textContent('#uploadStatusText'));
    // short token refused locally, then the valid one
    await page.evaluate(() => { window.__up = uploadBinFile(); });
    await page.waitForFunction(() => getComputedStyle(document.getElementById('adminTokenModal')).display !== 'none');
    await page.fill('#adminTokenInput', 'short token');
    await page.click('#adminTokenOk');
    T.check('short / spaced token refused in the modal', (await modalOpen(page)) && /ít nhất 16 ký tự/.test(await page.textContent('#adminTokenReason')) && srv.auth.length === 0);
    await page.fill('#adminTokenInput', ADMIN_TOKEN);
    await page.press('#adminTokenInput', 'Enter');
    await page.evaluate(() => window.__up);
    await sleep(200);
    T.check('valid token sent as Authorization: Bearer', srv.auth.length === 1 && srv.auth[0].authorization === 'Bearer ' + ADMIN_TOKEN, srv.auth);
    const up = await page.textContent('#uploadStatusText');
    const crypto = require('crypto');
    T.check('upload success shows URL + MD5 of the image', /Đã tải thành công/.test(up) && up.includes(crypto.createHash('md5').update(FW).digest('hex')), up);
    T.check('upload success only fills the OTA URL (nothing sent to the ECU)', !(await tx(page)).some(e => /^set ota/.test(e.cmd)) && /\/firmware\.bin$/.test(await page.inputValue('#otaHostInput')));
    const store = await page.evaluate(() => ({ ss: sessionStorage.getItem('ecuAdminToken'), ls: JSON.stringify(localStorage), url: location.href, log: consoleText('console') + consoleText('webStatusConsole') }));
    T.check('token kept in sessionStorage only (not localStorage, URL or logs)', store.ss === ADMIN_TOKEN && !store.ls.includes(ADMIN_TOKEN) && !store.url.includes(ADMIN_TOKEN) && !store.log.includes(ADMIN_TOKEN), { ls: store.ls.slice(0, 120) });
    T.check('token never in a request URL', !srv.hits.some(h => h.includes(ADMIN_TOKEN)));
    // AI analysis reuses the stored token without asking
    await page.evaluate(async () => { await analyzeConsoleData(false); });
    T.check('analyze-logs reuses the session token (no second prompt)', !(await modalOpen(page)) && srv.auth.some(a => a.path === '/api/analyze-logs' && a.authorization === 'Bearer ' + ADMIN_TOKEN));
    // forget
    await page.evaluate(() => forgetAdminToken());
    T.check('"Quên token" removes it', (await page.evaluate(() => sessionStorage.getItem('ecuAdminToken'))) === null);
    // Escape in the field cancels
    await page.evaluate(() => { window.__ai = analyzeConsoleData(false); });
    await page.waitForFunction(() => getComputedStyle(document.getElementById('adminTokenModal')).display !== 'none');
    await page.press('#adminTokenInput', 'Escape');
    await page.evaluate(() => window.__ai);
    T.check('Escape cancels; AI shows the reason as text', !(await modalOpen(page)) && /chưa nhập token/.test(await page.textContent('#aiResult')));
    T.check('[token] no dialogs / CSP violations / page errors', log.dialogs.length === 0 && log.csp.length === 0 && log.pageErrors.length === 0, log.pageErrors.concat(log.csp));
    await P.close();
  }

  // ---------- wrong token -> 401 -> asked again -> success ----------
  {
    const P = await openPage({ server: { csp: 'task', admin: 'ok' } });
    const { page, srv } = P;
    await page.evaluate(() => sessionStorage.setItem('ecuAdminToken', 'wrong-token-wrong-token'));
    await pickFile(page);
    await page.evaluate(() => { window.__up = uploadBinFile(); });
    await page.waitForFunction(() => getComputedStyle(document.getElementById('adminTokenModal')).display !== 'none', null, { timeout: 5000 });
    const reason = await page.textContent('#adminTokenReason');
    T.check('401: wrong token dropped and the operator asked again with the reason', /từ chối token \(401\)/.test(reason) && (await page.evaluate(() => sessionStorage.getItem('ecuAdminToken'))) === null, reason);
    await page.fill('#adminTokenInput', ADMIN_TOKEN);
    await page.click('#adminTokenOk');
    await page.evaluate(() => window.__up);
    T.check('401 then correct token: retried once and succeeded', srv.auth.length === 2 && srv.auth[1].authorization === 'Bearer ' + ADMIN_TOKEN && /Đã tải thành công/.test(await page.textContent('#uploadStatusText')), srv.auth);
    await P.close();
  }

  // ---------- server without ADMIN_TOKEN -> 503 explained ----------
  {
    const P = await openPage({ server: { csp: 'task', admin: '503' } });
    const { page, srv } = P;
    await page.evaluate((t) => sessionStorage.setItem('ecuAdminToken', t), ADMIN_TOKEN);
    await pickFile(page);
    await page.evaluate(async () => { await uploadBinFile(); });
    const up = await page.textContent('#uploadStatusText');
    T.check('503 admin_token_not_configured: explains the server owner must set ADMIN_TOKEN', /chủ máy chủ phải đặt biến môi trường ADMIN_TOKEN/.test(up), up);
    T.check('503: token kept, not asked again', (await page.evaluate(() => sessionStorage.getItem('ecuAdminToken'))) === ADMIN_TOKEN && !(await modalOpen(page)));
    await page.evaluate(async () => { await analyzeConsoleData(false); });
    const ai = await page.textContent('#aiResult');
    T.check('503 for AI analysis explained the same way', /ADMIN_TOKEN/.test(ai), ai.slice(0, 200));
    T.check('requests carried the Bearer header', srv.auth.every(a => a.authorization === 'Bearer ' + ADMIN_TOKEN) && srv.auth.length === 2);
    await P.close();
  }

  // ---------- invalid image refused before any request ----------
  {
    const P = await openPage({ server: { csp: 'task', admin: 'ok' } });
    const { page, srv } = P;
    await page.setInputFiles('#binFileInput', { name: 'fw.bin', mimeType: 'application/octet-stream', buffer: Buffer.concat([Buffer.from([0xE9]), Buffer.alloc(1000)]) });
    await page.evaluate(async () => { await uploadBinFile(); });
    T.check('invalid image refused locally, no token asked, nothing sent', srv.auth.length === 0 && !(await modalOpen(page)) && /không phải firmware ứng dụng ESP32/.test(await page.textContent('#uploadStatusText')));
    await P.close();
  }
});
