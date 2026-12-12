// Local test server: serves the REAL PROJECT_CURRENT/Tools directory (index.html + vendor/)
// plus small stubs of the dashboard API. Never talks to any remote host.
const http = require('http');
const fs = require('fs');
const path = require('path');

// Repository root: this harness lives in <repo>/review-handoff/web/harness (override with ECU_REPO).
const REPO = process.env.ECU_REPO || path.resolve(__dirname, '../../..');
const TOOLS = path.join(REPO, 'PROJECT_CURRENT/Tools');

function serverCsp() {
  // Same CSP string the repo's server.js sends (read, not copied, so drift is visible).
  const src = fs.readFileSync(path.join(REPO, 'server.js'), 'utf8');
  const m = /const CSP = ("[^"]*"(?:\s*\+\s*"[^"]*")*)/.exec(src);
  if (!m) throw new Error('CSP not found in server.js');
  return m[1].split(/"\s*\+\s*"/).join('').replace(/^"|"$/g, '');
}

// The CSP the W2 task requires the page to work under (byte-exact); compared with server.js's in s21.
const TASK_CSP = "default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; img-src 'self' data: blob:; " +
  "connect-src 'self'; worker-src 'self' blob:; frame-ancestors 'none'";
const ADMIN_TOKEN = 'harness-admin-token-0123456789';
// Real build output in the repo (read only): a valid ESP32 app image for /firmware.bin and the flasher tests.
const REAL_FW = path.join(REPO, 'PROJECT_CURRENT/Firmware/ECU_ManualV1/firmware.bin');
const crypto = require('crypto');
function checkImage(b) {
  if (b.length < 65536 || b.length > 1310720) return 'size';
  if (b[0] !== 0xE9) return 'magic';
  if (b.readUInt32LE(32) !== 0xABCD5432) return 'app_desc';
  return '';
}

const MIME = { '.html': 'text/html; charset=utf-8', '.js': 'application/javascript; charset=utf-8', '.md': 'text/markdown; charset=utf-8',
  '.css': 'text/css', '.json': 'application/json', '.bin': 'application/octet-stream' };

// opts: { csp: null|'server'|'task'|'noworker', api: 'ok'|'redirect'|'unauth'|'down', md5, fwBin, spa (deep-link fallback),
//         admin: 'ok' (Bearer ADMIN_TOKEN required, 401 JSON otherwise) | '503' (admin_token_not_configured) | 'open', analysis }
function startServer(opts = {}) {
  const hits = [];
  const auth = [];       // { path, authorization } of every admin request
  const bodies = [];     // { path, body } (analyze-logs JSON, upload size/md5)
  let csp = null;
  if (opts.csp === 'server') csp = serverCsp();
  if (opts.csp === 'task') csp = TASK_CSP;
  if (opts.csp === 'noworker') csp = serverCsp().replace(/;\s*worker-src[^;]*/, '');
  const md5 = opts.md5 || 'deadbeef00112233445566778899aabb';
  const json = (res, code, obj) => { res.writeHead(code, { 'Content-Type': 'application/json' }); res.end(JSON.stringify(obj)); };
  const srv = http.createServer((req, res) => {
    const u = new URL(req.url, 'http://x');
    hits.push(req.method + ' ' + u.pathname);
    if (csp) res.setHeader('Content-Security-Policy', csp);
    const api = u.pathname.startsWith('/api/') || u.pathname === '/firmware.bin';
    if (api && opts.api === 'down') { req.socket.destroy(); return; }
    if (api && opts.api === 'redirect') { res.writeHead(302, { Location: '/cdn-cgi/access/login?x=1' }); res.end(); return; }
    if (api && opts.api === 'unauth') { res.writeHead(401, { 'Content-Type': 'text/html' }); res.end('<html>login</html>'); return; }
    if (u.pathname === '/cdn-cgi/access/login') { res.writeHead(200, { 'Content-Type': 'text/html' }); res.end('<html><body>LOGIN PAGE</body></html>'); return; }
    if (u.pathname === '/api/firmware/info') return json(res, 200, { version: opts.fwInfoVersion || 'v8.0 ESP32', md5, source: 'upload' });
    if (u.pathname === '/api/version') return json(res, 200, { version: opts.webVersion || '8.0' });
    const adminPaths = ['/api/firmware/upload-bin', '/api/analyze-logs'];
    if (adminPaths.includes(u.pathname) && req.method === 'POST') {
      auth.push({ path: u.pathname, authorization: req.headers.authorization || '' });
      const mode = opts.admin || 'ok';
      if (mode === '503') { req.resume(); return json(res, 503, { error: 'admin_token_not_configured' }); }
      if (mode === 'ok' && req.headers.authorization !== 'Bearer ' + ADMIN_TOKEN) {
        req.resume(); res.setHeader('WWW-Authenticate', 'Bearer'); return json(res, 401, { error: 'unauthorized' });
      }
      const chunks = [];
      req.on('data', c => chunks.push(c));
      req.on('end', () => {
        const body = Buffer.concat(chunks);
        if (u.pathname === '/api/firmware/upload-bin') {
          const bad = checkImage(body);
          bodies.push({ path: u.pathname, size: body.length, md5: crypto.createHash('md5').update(body).digest('hex'), bad });
          if (bad) return json(res, 400, { error: 'invalid_image', detail: bad });
          return json(res, 200, { success: true, size: body.length, md5: crypto.createHash('md5').update(body).digest('hex') });
        }
        bodies.push({ path: u.pathname, body: body.toString('utf8') });
        json(res, 200, { analysis: opts.analysis !== undefined ? opts.analysis : '## ok\n**bold** <img src=x onerror="window.__xss=9">' });
      });
      return;
    }
    if (u.pathname === '/firmware.bin') {
      const b = opts.fwBin || fs.readFileSync(REAL_FW);
      res.writeHead(200, { 'Content-Type': 'application/octet-stream', 'Content-Length': b.length }); res.end(b); return;
    }
    if (u.pathname.startsWith('/api/')) return json(res, 404, { error: 'not_found' });
    let rel = decodeURIComponent(u.pathname);
    if (rel === '/') rel = '/index.html';
    let f = path.normalize(path.join(TOOLS, rel));
    // spa: like the repo server.js, an unknown GET without a file extension answers index.html (deep links)
    if (opts.spa && !path.posix.extname(u.pathname) && (!fs.existsSync(f) || !fs.statSync(f).isFile())) f = path.join(TOOLS, 'index.html');
    if (!f.startsWith(TOOLS + path.sep) || !fs.existsSync(f) || !fs.statSync(f).isFile()) return json(res, 404, { error: 'not_found' });
    res.writeHead(200, { 'Content-Type': MIME[path.extname(f)] || 'application/octet-stream', 'Cache-Control': 'no-cache' });
    fs.createReadStream(f).pipe(res);
  });
  return new Promise(resolve => {
    srv.listen(0, '127.0.0.1', () => {
      const origin = 'http://127.0.0.1:' + srv.address().port;
      resolve({ origin, hits, auth, bodies, csp, close: () => new Promise(r => { srv.closeAllConnections && srv.closeAllConnections(); srv.close(() => r()); }) });
    });
  });
}

module.exports = { startServer, serverCsp, TOOLS, REPO, TASK_CSP, ADMIN_TOKEN, REAL_FW };
