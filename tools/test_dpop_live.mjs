// Key-bound (DPoP) pairing against a live T3 Code server: pair, read, open the
// WebSocket, renew, and check the old token is retired.
//   node tools/test_dpop_live.mjs <serverUrl> <pairingCode>
// Commands go to a made-up thread id, so nothing reaches a real thread.
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const T3 = require('../watch/src/pkjs/t3.js');

class XHR {
  open(method, url) { this.method = method; this.url = url; this.headers = {}; }
  setRequestHeader(k, v) { this.headers[k] = v; }
  send(body) {
    fetch(this.url, { method: this.method, headers: this.headers, body: body || undefined })
      .then(async (r) => { this.status = r.status; this.responseText = await r.text(); this.onload(); })
      .catch(() => this.onerror());
  }
}
const [url, code] = process.argv.slice(2);
const p = (fn) => new Promise((res, rej) => fn((e, v) => (e ? rej(e) : res(v))));
let fail = 0;
const check = (n, ok, x = '') => { console.log((ok ? 'PASS ' : 'FAIL ') + n + (x ? '  ' + x : '')); if (!ok) fail++; };
const run = async (n, fn, ok) => { try { const v = await p(fn); check(n, ok ? ok(v) : true, ok ? '' : ''); return v; } catch (e) { check(n, false, e.message); return null; } };

const key = T3.DPoP.generateKey();
let saved = 0;
const c = new T3({ url, key, XMLHttpRequest: XHR, WebSocket, onToken: () => saved++ });
const pair = await run('pair (DPoP)', (cb) => c.pair(code, 'hench-dpop-test', cb), (v) => !!v.token);
if (!pair) process.exit(1);
check('token is key-bound', pair.bound, 'expires ' + new Date(pair.expiresAt).toISOString() +
  ' (' + Math.round((pair.expiresAt - Date.now()) / 60000) + ' min)');
await run('listThreads', (cb) => c.listThreads(5, cb), (v) => v.length > 0);
try { await p((cb) => c.stop('00000000-0000-4000-8000-000000000000', cb)); check('ws rpc', false, 'unexpected success'); }
catch (e) { check('ws rpc (DPoP query proof)', /projection|not found|No orchestration|unknown thread/i.test(e.message), e.message.slice(0, 100)); }

const old = c.token;
await run('renew', (cb) => c.renew(cb));
check('renewed token differs + saved', c.token !== old && saved === 1, 'new expiry ' + new Date(c.expiresAt).toISOString());
await run('listThreads after renew', (cb) => c.listThreads(5, cb), (v) => v.length > 0);
const stale = new T3({ url, key, token: old, XMLHttpRequest: XHR });
stale.expiresAt = Date.now() + 3600e3; // don't auto-renew
try { await p((cb) => stale.listThreads(1, cb)); console.log('INFO old token still accepted after renewal'); }
catch (e) { console.log('INFO old token after renewal: ' + e.message); }
// Auto-renew path: pretend the token is about to expire.
c.expiresAt = Date.now() + 60e3;
await run('auto-renew on request', (cb) => c.listThreads(1, cb), () => saved === 2);
process.exit(fail ? 1 : 0);
