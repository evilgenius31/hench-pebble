// Runs watch/src/pkjs/t3.js under Node against a live T3 Code server.
//   node tools/test_t3.mjs <serverUrl> <pairingCode>
// Reads threads and validates the command payloads against a made-up thread id,
// so nothing is sent to a real thread.
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const T3 = require('../watch/src/pkjs/t3.js');

// XMLHttpRequest on top of fetch, enough for t3.js.
class XHR {
  open(method, url) { this.method = method; this.url = url; this.headers = {}; }
  setRequestHeader(k, v) { this.headers[k] = v; }
  send(body) {
    const ctl = new AbortController();
    const t = setTimeout(() => { ctl.abort(); this.ontimeout && this.ontimeout(); }, this.timeout || 15000);
    fetch(this.url, { method: this.method, headers: this.headers, body: body || undefined, signal: ctl.signal })
      .then(async (r) => { clearTimeout(t); this.status = r.status; this.responseText = await r.text(); this.onload(); })
      .catch(() => { clearTimeout(t); if (!ctl.signal.aborted) this.onerror(); });
  }
}

const [url, code] = process.argv.slice(2);
if (!url || !code) { console.error('usage: node tools/test_t3.mjs <serverUrl> <pairingCode>'); process.exit(2); }
const p = (fn) => new Promise((res, rej) => fn((e, v) => (e ? rej(e) : res(v))));
const c = new T3({ url, XMLHttpRequest: XHR, WebSocket });
const FAKE = '00000000-0000-4000-8000-000000000000';
let failures = 0;
const check = (name, ok, extra = '') => { console.log((ok ? 'PASS ' : 'FAIL ') + name + (extra ? '  ' + extra : '')); if (!ok) failures++; };

const pair = await p((cb) => c.pair(code, 'pebble-test', cb));
check('pair', !!pair.token, 'expires ' + new Date(pair.expiresAt).toISOString());

const list = await p((cb) => c.listThreads(20, cb));
check('listThreads', Array.isArray(list) && list.length > 0, list.length + ' threads');
for (const t of list.slice(0, 5)) console.log('   ', t.state, t.pending, t.title.slice(0, 50));

const target = list.find((t) => t.state === T3.STATE.done) || list[0];
const d = await p((cb) => c.threadDetail(target.id, cb));
const text = T3.watchText(d.text);
check('threadDetail', typeof d.text === 'string' && d.text.length > 0, d.role + ', ' + d.text.length + ' chars -> ' + Buffer.byteLength(text) + ' bytes');
console.log('    ' + text.slice(0, 160).replace(/\n/g, ' | '));

// Commands: a schema error comes back as a "Missing key" defect; a valid command fails only on the unknown thread.
for (const [name, run] of [
  ['sendMessage schema', (cb) => c.sendMessage(FAKE, 'probe', false, cb)],
  ['respond schema', (cb) => c.respond(FAKE, 'request-probe', 'accept', cb)],
  ['stop schema', (cb) => c.stop(FAKE, cb)],
]) {
  try {
    await p(run);
    check(name, false, 'unexpectedly succeeded');
  } catch (e) {
    check(name, /projection|not found|No orchestration|unknown thread/i.test(e.message), e.message.slice(0, 120));
  }
}

// New chat: list projects, then launch into a made-up project so no agent ever starts.
const projects = await p((cb) => c.listProjects(cb));
check('listProjects', Array.isArray(projects) && projects.length > 0 && !!projects[0].modelSelection,
  projects.map((x) => x.title + ' (' + x.modelSelection.model + ', ' + x.runtimeMode + ')').join('; '));
if (projects.length) {
  try {
    await p((cb) => c.startChat(Object.assign({}, projects[0], { id: FAKE }), 'probe', cb));
    check('startChat schema', false, 'unexpectedly succeeded');
  } catch (e) {
    check('startChat schema', /Project not found/i.test(e.message), e.message.slice(0, 160));
  }
}

check('parsePairing link', T3.parsePairing('https://h.example/pair#token=ABC123').code === 'ABC123');
check('parsePairing app link', T3.parsePairing('t3code://pair?pairingUrl=http%3A%2F%2F1.2.3.4%3A3773%2Fpair%23token%3DXYZ').url === 'http://1.2.3.4:3773');
check('watchText', T3.watchText('**Hi** — see `x` [docs](http://a)\n```js\ncode\n```') === 'Hi - see x docs\n[code]');
process.exit(failures ? 1 : 0);
