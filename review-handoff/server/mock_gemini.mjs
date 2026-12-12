// Local stand-in for the Gemini REST endpoint (used via GOOGLE_GEMINI_BASE_URL). Behaviour by model name:
// *fail503* -> 503, *fail429* -> 429, *fail400* -> 400, *hang* -> never answers, otherwise 200 with a text.
// GET /__calls -> JSON list of received calls; GET /__reset clears it.
import http from 'http';

const port = Number(process.argv[2]);
const calls = [];
http.createServer((req, res) => {
  let body = '';
  req.setEncoding('utf8');
  req.on('data', (c) => { body += c; });
  req.on('end', () => {
    if (req.url === '/__calls') { res.setHeader('content-type', 'application/json'); res.end(JSON.stringify(calls)); return; }
    if (req.url === '/__reset') { calls.length = 0; res.end('ok'); return; }
    const m = /models\/([^:/?]+):generateContent/.exec(req.url);
    const model = m ? decodeURIComponent(m[1]) : '';
    calls.push({ model, url: req.url, hasKey: Boolean(req.headers['x-goog-api-key']), body });
    const fail = (code, status) => {
      res.writeHead(code, { 'content-type': 'application/json' });
      res.end(JSON.stringify({ error: { code, message: `UPSTREAM-SECRET-DETAIL quota project 12345 (${status})`, status } }));
    };
    if (model.includes('fail503')) return fail(503, 'UNAVAILABLE');
    if (model.includes('fail429')) return fail(429, 'RESOURCE_EXHAUSTED');
    if (model.includes('fail400')) return fail(400, 'INVALID_ARGUMENT');
    if (model.includes('hang')) return; // never answers
    res.writeHead(200, { 'content-type': 'application/json' });
    res.end(JSON.stringify({
      candidates: [{ content: { role: 'model', parts: [{ text: `MOCK ANALYSIS by ${model}` }] }, finishReason: 'STOP' }],
    }));
  });
}).listen(port, '127.0.0.1', () => console.log(`mock gemini on ${port}`));
