// DPoP (RFC 9449) proofs for PebbleKit JS, which has no WebCrypto.
//
// T3 Code binds a pairing to a key when the pairing request carries a DPoP
// proof. A key-bound pairing renews itself instead of expiring after 30 days.
// This file is a small, self-contained ES256 signer: SHA-256, HMAC-SHA256 and
// ECDSA over P-256 with deterministic nonces (RFC 6979), on top of BigInt.
// It runs in JavaScriptCore (iOS Core app), Android WebView and Node.
//
// BigInt literals (123n) are avoided so older bundlers can still parse it.

var B = typeof BigInt === 'function' ? BigInt : null;

// ---------- bytes ----------

function utf8(str) {
  var s = unescape(encodeURIComponent(str));
  var out = new Array(s.length);
  for (var i = 0; i < s.length; i++) out[i] = s.charCodeAt(i);
  return out;
}

var B64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_';

function b64url(bytes) {
  var out = '';
  for (var i = 0; i < bytes.length; i += 3) {
    var a = bytes[i], b = bytes[i + 1], c = bytes[i + 2];
    out += B64[a >> 2] + B64[((a & 3) << 4) | ((b || 0) >> 4)];
    if (i + 1 < bytes.length) out += B64[((b & 15) << 2) | ((c || 0) >> 6)];
    if (i + 2 < bytes.length) out += B64[c & 63];
  }
  return out;
}

function b64urlDecode(str) {
  var out = [], bits = 0, acc = 0;
  for (var i = 0; i < str.length; i++) {
    var v = B64.indexOf(str[i]);
    if (v < 0) continue;
    acc = (acc << 6) | v;
    bits += 6;
    if (bits >= 8) { bits -= 8; out.push((acc >> bits) & 255); }
  }
  return out;
}

function b64urlString(str) { return b64url(utf8(str)); }

// ---------- SHA-256 / HMAC ----------

var K256 = [
  0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
  0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
  0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
  0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
  0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
  0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
  0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
  0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
];

function sha256(bytes) {
  var h = [0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19];
  var len = bytes.length;
  var msg = Array.prototype.slice.call(bytes);
  msg.push(0x80);
  while (msg.length % 64 !== 56) msg.push(0);
  var bitsHi = Math.floor(len / 0x20000000), bitsLo = (len * 8) >>> 0;
  msg.push((bitsHi >>> 24) & 255, (bitsHi >>> 16) & 255, (bitsHi >>> 8) & 255, bitsHi & 255,
           (bitsLo >>> 24) & 255, (bitsLo >>> 16) & 255, (bitsLo >>> 8) & 255, bitsLo & 255);
  var w = new Array(64);
  for (var off = 0; off < msg.length; off += 64) {
    for (var i = 0; i < 16; i++) {
      var j = off + i * 4;
      w[i] = ((msg[j] << 24) | (msg[j + 1] << 16) | (msg[j + 2] << 8) | msg[j + 3]) | 0;
    }
    for (i = 16; i < 64; i++) {
      var x = w[i - 15], y = w[i - 2];
      var s0 = ((x >>> 7) | (x << 25)) ^ ((x >>> 18) | (x << 14)) ^ (x >>> 3);
      var s1 = ((y >>> 17) | (y << 15)) ^ ((y >>> 19) | (y << 13)) ^ (y >>> 10);
      w[i] = (w[i - 16] + s0 + w[i - 7] + s1) | 0;
    }
    var a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
    for (i = 0; i < 64; i++) {
      var S1 = ((e >>> 6) | (e << 26)) ^ ((e >>> 11) | (e << 21)) ^ ((e >>> 25) | (e << 7));
      var ch = (e & f) ^ (~e & g);
      var t1 = (hh + S1 + ch + K256[i] + w[i]) | 0;
      var S0 = ((a >>> 2) | (a << 30)) ^ ((a >>> 13) | (a << 19)) ^ ((a >>> 22) | (a << 10));
      var maj = (a & b) ^ (a & c) ^ (b & c);
      var t2 = (S0 + maj) | 0;
      hh = g; g = f; f = e; e = (d + t1) | 0; d = c; c = b; b = a; a = (t1 + t2) | 0;
    }
    h[0] = (h[0] + a) | 0; h[1] = (h[1] + b) | 0; h[2] = (h[2] + c) | 0; h[3] = (h[3] + d) | 0;
    h[4] = (h[4] + e) | 0; h[5] = (h[5] + f) | 0; h[6] = (h[6] + g) | 0; h[7] = (h[7] + hh) | 0;
  }
  var out = [];
  for (i = 0; i < 8; i++) out.push((h[i] >>> 24) & 255, (h[i] >>> 16) & 255, (h[i] >>> 8) & 255, h[i] & 255);
  return out;
}

function hmac(key, data) {
  if (key.length > 64) key = sha256(key);
  var ipad = [], opad = [];
  for (var i = 0; i < 64; i++) {
    var k = key[i] || 0;
    ipad.push(k ^ 0x36);
    opad.push(k ^ 0x5c);
  }
  return sha256(opad.concat(sha256(ipad.concat(data))));
}

// ---------- P-256 ----------

var P, N, GX, GY, ZERO, ONE, TWO, THREE, EIGHT;

function init() {
  if (P) return;
  P = B('0xffffffff00000001000000000000000000000000ffffffffffffffffffffffff');
  N = B('0xffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551');
  GX = B('0x6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c296');
  GY = B('0x4fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5');
  ZERO = B(0); ONE = B(1); TWO = B(2); THREE = B(3); EIGHT = B(8);
}

function mod(a, m) { var r = a % m; return r < ZERO ? r + m : r; }

function powmod(b, e, m) {
  var r = ONE;
  b = mod(b, m);
  while (e > ZERO) {
    if (e % TWO === ONE) r = (r * b) % m;
    b = (b * b) % m;
    e = e / TWO;
  }
  return r;
}

function inv(a, m) { return powmod(a, m - TWO, m); }

// Jacobian points [X, Y, Z]; Z = 0 is the point at infinity.
function dbl(pt) {
  var X = pt[0], Y = pt[1], Z = pt[2];
  if (Z === ZERO || Y === ZERO) return [ONE, ONE, ZERO];
  var delta = (Z * Z) % P, gamma = (Y * Y) % P, beta = (X * gamma) % P;
  var alpha = (THREE * mod(X - delta, P) * ((X + delta) % P)) % P;
  var X3 = mod(alpha * alpha - EIGHT * beta, P);
  var Z3 = mod((Y + Z) * (Y + Z) - gamma - delta, P);
  var Y3 = mod(alpha * mod(B(4) * beta - X3, P) - EIGHT * ((gamma * gamma) % P), P);
  return [X3, Y3, Z3];
}

function add(p1, p2) {
  if (p1[2] === ZERO) return p2;
  if (p2[2] === ZERO) return p1;
  var Z1Z1 = (p1[2] * p1[2]) % P, Z2Z2 = (p2[2] * p2[2]) % P;
  var U1 = (p1[0] * Z2Z2) % P, U2 = (p2[0] * Z1Z1) % P;
  var S1 = (p1[1] * p2[2] * Z2Z2) % P, S2 = (p2[1] * p1[2] * Z1Z1) % P;
  if (U1 === U2) return S1 === S2 ? dbl(p1) : [ONE, ONE, ZERO];
  var H = mod(U2 - U1, P), R = mod(S2 - S1, P);
  var HH = (H * H) % P, HHH = (HH * H) % P, V = (U1 * HH) % P;
  var X3 = mod(R * R - HHH - TWO * V, P);
  var Y3 = mod(R * mod(V - X3, P) - S1 * HHH, P);
  var Z3 = (H * p1[2] * p2[2]) % P;
  return [X3, Y3, Z3];
}

function mul(k, pt) {
  var r = [ONE, ONE, ZERO];
  var bits = k.toString(2);
  for (var i = 0; i < bits.length; i++) {
    r = dbl(r);
    if (bits[i] === '1') r = add(r, pt);
  }
  return r;
}

function affine(pt) {
  var zi = inv(pt[2], P), zi2 = (zi * zi) % P;
  return [(pt[0] * zi2) % P, (pt[1] * zi2 * zi) % P];
}

function toInt(bytes) {
  var hex = '';
  for (var i = 0; i < bytes.length; i++) hex += (bytes[i] < 16 ? '0' : '') + bytes[i].toString(16);
  return B('0x' + (hex || '0'));
}

function toBytes32(x) {
  var hex = x.toString(16);
  while (hex.length < 64) hex = '0' + hex;
  var out = [];
  for (var i = 0; i < 64; i += 2) out.push(parseInt(hex.substr(i, 2), 16));
  return out;
}

// ECDSA P-256 / SHA-256, k from RFC 6979. Returns r||s (64 bytes) as JWS wants.
function sign(d, msgBytes) {
  init();
  var h1 = sha256(msgBytes);
  var e = toInt(h1);
  var x = toBytes32(d), h = toBytes32(mod(e, N));
  var V = [], K = [];
  for (var i = 0; i < 32; i++) { V.push(1); K.push(0); }
  K = hmac(K, V.concat([0], x, h)); V = hmac(K, V);
  K = hmac(K, V.concat([1], x, h)); V = hmac(K, V);
  for (;;) {
    V = hmac(K, V);
    var k = toInt(V);
    if (k > ZERO && k < N) {
      var R = affine(mul(k, [GX, GY, ONE]));
      var r = mod(R[0], N);
      if (r !== ZERO) {
        var s = mod(inv(k, N) * (e + r * d), N);
        if (s !== ZERO) return toBytes32(r).concat(toBytes32(s));
      }
    }
    K = hmac(K, V.concat([0])); V = hmac(K, V);
  }
}

function randomBytes(n) {
  var out = [];
  var c = typeof crypto !== 'undefined' ? crypto : null;
  if (c && typeof c.getRandomValues === 'function') {
    var a = new Uint8Array(n);
    c.getRandomValues(a);
    for (var i = 0; i < n; i++) out.push(a[i]);
    return out;
  }
  // No CSPRNG in this engine: hash many timing and Math.random samples together.
  var pool = String(Date.now());
  for (var j = 0; j < 256; j++) pool += ':' + Math.random() + ':' + (typeof performance !== 'undefined' && performance.now ? performance.now() : Date.now());
  var seed = sha256(utf8(pool));
  while (out.length < n) {
    seed = hmac(seed, utf8(String(Math.random()) + out.length));
    out = out.concat(seed);
  }
  return out.slice(0, n);
}

// A new key pair as a JWK with the private part ("d").
function generateKey() {
  init();
  var d;
  do { d = toInt(randomBytes(32)); } while (d <= ZERO || d >= N);
  var Q = affine(mul(d, [GX, GY, ONE]));
  return { kty: 'EC', crv: 'P-256', x: b64url(toBytes32(Q[0])), y: b64url(toBytes32(Q[1])), d: b64url(toBytes32(d)) };
}

function uuid() {
  var b = randomBytes(16), hex = '';
  b[6] = (b[6] & 0x0f) | 0x40;
  b[8] = (b[8] & 0x3f) | 0x80;
  for (var i = 0; i < 16; i++) hex += (b[i] < 16 ? '0' : '') + b[i].toString(16);
  return hex.substr(0, 8) + '-' + hex.substr(8, 4) + '-' + hex.substr(12, 4) + '-' + hex.substr(16, 4) + '-' + hex.substr(20);
}

// A DPoP proof JWT for one request. url must have no query or fragment.
function proof(jwk, method, url, accessToken) {
  init();
  var header = { typ: 'dpop+jwt', alg: 'ES256', jwk: { kty: jwk.kty, crv: jwk.crv, x: jwk.x, y: jwk.y } };
  var payload = { htm: method.toUpperCase(), htu: url, jti: uuid(), iat: Math.floor(Date.now() / 1000) };
  if (accessToken) payload.ath = b64url(sha256(utf8(accessToken)));
  var input = b64urlString(JSON.stringify(header)) + '.' + b64urlString(JSON.stringify(payload));
  var sig = sign(toInt(b64urlDecode(jwk.d)), utf8(input));
  return input + '.' + b64url(sig);
}

module.exports = {
  supported: !!B,
  generateKey: generateKey,
  proof: proof,
  // exported for tests
  _sha256: sha256,
  _hmac: hmac,
  _sign: function (dB64, msg) { return sign(toInt(b64urlDecode(dB64)), utf8(msg)); },
  _utf8: utf8,
  _b64url: b64url
};
