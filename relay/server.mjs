// Optional translation relay for the glasses, for a network that cannot reach OpenRouter directly (it answers
// 403 "Access denied by security policy" there). The glasses POST the same OpenRouter chat request here with
// their own token; this forwards it with your OpenRouter key.
// Env: OPENROUTER_KEY (your key), RELAY_TOKEN (the glasses' token). Set them as secrets, never in the repo.
import http from 'node:http';
import https from 'node:https';

const KEY = process.env.OPENROUTER_KEY, TOKEN = process.env.RELAY_TOKEN, PORT = +process.env.PORT || 8080;
if (!KEY || !TOKEN) { console.error('OPENROUTER_KEY and RELAY_TOKEN must be set'); process.exit(1); }
const agent = new https.Agent({keepAlive: true, maxSockets: 8});   // one warm TLS connection to OpenRouter

http.createServer((req, res) => {
  if (req.method === 'GET' && req.url === '/health') { res.end('ok'); return; }
  if (req.method !== 'POST' || req.url !== '/v1/chat/completions') { res.writeHead(404).end(); return; }
  if (req.headers.authorization !== `Bearer ${TOKEN}`) { res.writeHead(401).end('{"error":"bad token"}'); return; }
  const chunks = []; let size = 0;
  req.on('data', (c) => { size += c.length; if (size > 64 * 1024) req.destroy(); else chunks.push(c); });
  req.on('end', () => {
    const t0 = Date.now(), body = Buffer.concat(chunks);
    const up = https.request('https://openrouter.ai/api/v1/chat/completions', {method: 'POST', agent, timeout: 10000,
      headers: {'content-type': 'application/json', 'content-length': body.length, authorization: `Bearer ${KEY}`, 'x-title': 'Verbi glasses'}},
      (r) => {
        res.writeHead(r.statusCode, {'content-type': r.headers['content-type'] || 'application/json'});
        r.pipe(res);
        r.on('end', () => console.log(`${r.statusCode} ${Date.now() - t0}ms ${body.length}B`));
      });
    up.on('timeout', () => up.destroy(new Error('timeout')));
    up.on('error', (e) => { console.log(`upstream error ${e.message}`); if (!res.headersSent) res.writeHead(502); res.end(); });
    up.end(body);
  });
}).listen(PORT, () => console.log(`relay on ${PORT}`));
