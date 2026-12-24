// Checks watch/src/pkjs/dpop.js against Node's crypto and the RFC 6979 vector.
//   node tools/test_dpop.mjs
import { createRequire } from 'node:module';
import crypto from 'node:crypto';
const require = createRequire(import.meta.url);
const D = require('../watch/src/pkjs/dpop.js');
let fail = 0;
const check = (n, ok, x = '') => { console.log((ok ? 'PASS ' : 'FAIL ') + n + (x ? '  ' + x : '')); if (!ok) fail++; };
const hex = (a) => Buffer.from(a).toString('hex');

for (const s of ['', 'abc', 'a'.repeat(55), 'a'.repeat(56), 'x'.repeat(1000), 'héllo ✓']) {
  check('sha256 len ' + s.length, hex(D._sha256(D._utf8(s))) === crypto.createHash('sha256').update(s).digest('hex'));
}
check('hmac', hex(D._hmac(D._utf8('key'), D._utf8('msg'))) === crypto.createHmac('sha256', 'key').update('msg').digest('hex'));

// RFC 6979 A.2.5, P-256, SHA-256, message "sample".
const d = Buffer.from('C9AFA9D845BA75166B5C215767B1D6934E50C3DB36E89B127B8A622B120F6721', 'hex').toString('base64url');
const sig = hex(D._sign(d, 'sample')).toUpperCase();
check('rfc6979 vector', sig === 'EFD48B2AACB6A8FD1140DD9CD45E81D69D2C877B56AAF991C34D0EA84EAF3716' +
  'F7CB1C942D657C41D436C7A1B6E29F65F3E900DBB9AFF4064DC4AB2F843ACDA8');

let t = Date.now();
const jwk = D.generateKey();
check('generateKey', jwk.x && jwk.y && jwk.d, (Date.now() - t) + ' ms');
const pub = crypto.createPublicKey({ key: { kty: 'EC', crv: 'P-256', x: jwk.x, y: jwk.y }, format: 'jwk' });
const priv = crypto.createPrivateKey({ key: jwk, format: 'jwk' });
check('key pair matches', crypto.createPublicKey(priv).export({ format: 'jwk' }).x === jwk.x);

for (let i = 0; i < 20; i++) {
  t = Date.now();
  const p = D.proof(jwk, 'get', 'https://example.test/api/x', i % 2 ? 'tok' + i : undefined);
  const ms = Date.now() - t;
  const [h, pl, s] = p.split('.');
  const ok = crypto.verify('sha256', Buffer.from(h + '.' + pl), { key: pub, dsaEncoding: 'ieee-p1363' }, Buffer.from(s, 'base64url'));
  const payload = JSON.parse(Buffer.from(pl, 'base64url'));
  if (i < 3 || !ok) check('proof ' + i + ' verifies', ok, ms + ' ms, ath=' + (payload.ath || '-'));
  if (!ok) break;
}
if (!fail) console.log('PASS 20 proofs verify');
const ath = JSON.parse(Buffer.from(D.proof(jwk, 'GET', 'https://e', 'tok').split('.')[1], 'base64url')).ath;
check('ath', ath === crypto.createHash('sha256').update('tok').digest('base64url'));
process.exit(fail ? 1 : 0);
