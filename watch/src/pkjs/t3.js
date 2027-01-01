// Minimal T3 Code client for PebbleKit JS (also runs under Node for tests).
//
// Talks to a T3 Code server the same way T3's own mobile app does:
//   pairing   POST /oauth/token (token exchange of a one-time pairing code)
//   status    GET  /api/orchestration/shell
//   detail    GET  /api/orchestration/threads/:id/bounded
//   commands  WebSocket /ws (Effect RPC, JSON frames) -> orchestration.dispatchCommand
//
// The environment is injected so tests can supply Node's fetch-backed shims.

var PROTOCOL = '2';
var DPoP = require('./dpop.js');
var RENEW_EARLY_MS = 5 * 60 * 1000;

function T3(opts) {
  this.base = T3.normalizeUrl(opts.url);
  this.token = opts.token || null;
  // With a key (a P-256 JWK), the pairing is DPoP-bound: every request is
  // signed, and the short-lived token renews itself. onToken(token, expiresAt)
  // lets the caller save each renewed token.
  this.key = opts.key || null;
  this.onToken = opts.onToken || null;
  this.expiresAt = this.token ? jwtExpiryMs(this.token) : null;
  this.renewing = null;
  this.XHR = opts.XMLHttpRequest || (typeof XMLHttpRequest !== 'undefined' ? XMLHttpRequest : null);
  this.WS = opts.WebSocket || (typeof WebSocket !== 'undefined' ? WebSocket : null);
  this.timeoutMs = opts.timeoutMs || 15000;
}

T3.normalizeUrl = function (url) {
  url = String(url || '').trim();
  if (!url) return '';
  if (!/^https?:\/\//i.test(url)) url = 'https://' + url;
  return url.replace(/\/+$/, '');
};

// Accepts a bare code, "https://host/pair#token=CODE", or "t3code://pair?pairingUrl=...".
// Returns { url, code } where url may be '' if the input had none.
T3.parsePairing = function (input) {
  input = String(input || '').trim();
  var m = /t3code:\/\/pair\?pairingUrl=([^\s&]+)/i.exec(input);
  if (m) input = decodeURIComponent(m[1]);
  var token = /[#?&]token=([A-Za-z0-9]+)/i.exec(input);
  var origin = /(https?:\/\/[^\/#?\s]+)/i.exec(input);
  // A hosted-app link may name the backend in a host/server parameter.
  var host = /[?&#](?:host|server|backend)=([^&#\s]+)/i.exec(input);
  if (token) {
    var url = host ? decodeURIComponent(host[1]) : origin ? origin[1] : '';
    if (url && !/^https?:\/\//i.test(url)) url = 'https://' + url;
    return { url: url.replace(/\/+$/, ''), code: token[1] };
  }
  // T3 codes are upper-case letters and digits; phones like to type lower case.
  return { url: '', code: input.replace(/[^A-Za-z0-9]/g, '').toUpperCase() };
};

// True for an address only the computer itself can reach.
T3.isLoopback = function (url) {
  return /^https?:\/\/(localhost|127\.\d+\.\d+\.\d+|\[::1\]|0\.0\.0\.0)(:|\/|$)/i.test(String(url || ''));
};

function formEncode(obj) {
  var parts = [];
  for (var k in obj) {
    if (obj.hasOwnProperty(k) && obj[k] !== undefined) {
      parts.push(encodeURIComponent(k) + '=' + encodeURIComponent(obj[k]));
    }
  }
  return parts.join('&');
}

function uuid() {
  return 'xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx'.replace(/[xy]/g, function (c) {
    var r = Math.random() * 16 | 0;
    return (c === 'x' ? r : (r & 0x3 | 0x8)).toString(16);
  });
}

function jwtExpiryMs(token) {
  try {
    // T3 tokens are "<payload>.<signature>" (no JWT header).
    var parts = token.split('.');
    var part = parts[parts.length === 3 ? 1 : 0].replace(/-/g, '+').replace(/_/g, '/');
    while (part.length % 4) part += '=';
    var json = JSON.parse(typeof atob === 'function' ? atob(part) : Buffer.from(part, 'base64').toString('utf8'));
    return typeof json.exp === 'number' ? json.exp : null;
  } catch (e) {
    return null;
  }
}

// cb(err, json, status). Renews a key-bound token first when it is about to expire.
T3.prototype.request = function (method, path, body, headers, cb) {
  var self = this;
  this.ensureFresh(function (err) {
    if (err) return cb(err);
    self.rawRequest(method, path, body, headers, cb);
  });
};

T3.prototype.ensureFresh = function (cb) {
  if (!this.key || !this.token || !this.expiresAt || this.expiresAt - Date.now() > RENEW_EARLY_MS) return cb(null);
  this.renew(cb);
};

// Trade the current key-bound token for a fresh one. Concurrent callers share one renewal.
T3.prototype.renew = function (cb) {
  var self = this;
  if (this.renewing) return this.renewing.push(cb);
  this.renewing = [cb];
  var body = formEncode({
    grant_type: 'urn:ietf:params:oauth:grant-type:token-exchange',
    subject_token: this.token,
    subject_token_type: 'urn:ietf:params:oauth:token-type:access_token',
    requested_token_type: 'urn:ietf:params:oauth:token-type:access_token'
  });
  this.rawRequest('POST', '/oauth/token', body, { 'content-type': 'application/x-www-form-urlencoded' }, function (err, json) {
    if (!err && (!json || !json.access_token)) err = new Error('No token in renewal reply');
    if (err) {
      if (err.status === 400 || err.status === 401) {
        err.auth = true;
        err.message = 'Pairing expired. Pair again in settings.';
      }
    } else {
      self.token = json.access_token;
      self.expiresAt = jwtExpiryMs(json.access_token);
      if (self.onToken) self.onToken(self.token, self.expiresAt);
    }
    var waiting = self.renewing;
    self.renewing = null;
    for (var i = 0; i < waiting.length; i++) waiting[i](err || null);
  });
};

T3.prototype.rawRequest = function (method, path, body, headers, cb) {
  var self = this;
  var xhr = new this.XHR();
  var done = false;
  function finish(err, json, status) {
    if (done) return;
    done = true;
    cb(err, json, status);
  }
  xhr.open(method, this.base + path, true);
  xhr.timeout = this.timeoutMs;
  var isTokenCall = path === '/oauth/token';
  if (this.key) {
    // The token endpoint takes a proof without a token hash; everything else is bound to the token.
    var bound = isTokenCall ? null : this.token;
    xhr.setRequestHeader('dpop', DPoP.proof(this.key, method, this.base + path.split('?')[0], bound));
    if (bound) xhr.setRequestHeader('authorization', 'DPoP ' + bound);
  } else if (this.token && !isTokenCall) {
    xhr.setRequestHeader('authorization', 'Bearer ' + this.token);
  }
  xhr.setRequestHeader('x-t3-orchestration-protocol', PROTOCOL);
  for (var h in headers || {}) xhr.setRequestHeader(h, headers[h]);
  xhr.onload = function () {
    var json = null;
    try { json = JSON.parse(xhr.responseText); } catch (e) { /* not JSON */ }
    if (xhr.status >= 200 && xhr.status < 300) return finish(null, json, xhr.status);
    var err = new Error(describeError(xhr.status, json));
    err.status = xhr.status;
    err.auth = xhr.status === 401 || (json && json.code === 'auth_invalid');
    finish(err, json, xhr.status);
  };
  xhr.onerror = function () { finish(new Error(T3.UNREACHABLE)); };
  xhr.ontimeout = function () { finish(new Error(T3.UNREACHABLE)); };
  xhr.send(body || null);
};

T3.UNREACHABLE = 'Can\'t reach your computer. Is it awake, with T3 Code running and T3 Connect on?';

// The Pebble app's permission for reaching a server (manifest version 2): "LocalNetwork" for a
// LAN, loopback or tailnet (100.64/10) address, else "Internet/<host>". Mirrors the phone app's rules.
T3.permissionFor = function (url) {
  var m = /^[a-z]+:\/\/(\[[^\]]+\]|[^\/:?#]+)/i.exec(String(url || ''));
  if (!m) return null;
  var host = m[1].replace(/^\[|\]$/g, '').toLowerCase().replace(/\.$/, '');
  if (host === 'localhost' || /\.(localhost|local|home\.arpa|internal)$/.test(host)) return 'LocalNetwork';
  if (host.indexOf(':') >= 0) return /^(::1?$|f[cd]|fe[89ab])/.test(host) ? 'LocalNetwork' : 'Internet/' + host;
  var q = /^(\d+)\.(\d+)\.(\d+)\.(\d+)$/.exec(host);
  if (!q) return 'Internet/' + host;
  var a = +q[1], b = +q[2];
  var local = a === 10 || a === 127 || a === 0 || (a === 192 && b === 168) || (a === 172 && b >= 16 && b <= 31) ||
    (a === 169 && b === 254) || (a === 100 && b >= 64 && b <= 127);
  return local ? 'LocalNetwork' : 'Internet/' + host;
};

function describeError(status, json) {
  if (status === 401) return 'Pairing expired. Pair again in settings.';
  // The T3 Connect relay answers for the computer when the computer is offline.
  if (status === 502 || status === 503 || status === 504 || status === 530) return T3.UNREACHABLE;
  if (json && json.reason) return 'T3: ' + json.reason;
  if (json && json.message) return 'T3: ' + json.message;
  return 'T3 error ' + status;
}

// cb(err, { token, expiresAt })
T3.prototype.pair = function (code, label, cb) {
  var self = this;
  var body = formEncode({
    grant_type: 'urn:ietf:params:oauth:grant-type:token-exchange',
    subject_token: code,
    subject_token_type: 'urn:t3:params:oauth:token-type:environment-bootstrap',
    requested_token_type: 'urn:ietf:params:oauth:token-type:access_token',
    client_label: label || 'Pebble',
    client_device_type: 'mobile'
  });
  this.token = null;
  this.request('POST', '/oauth/token', body, { 'content-type': 'application/x-www-form-urlencoded' }, function (err, json) {
    if (err) {
      if (err.status === 400 || err.status === 401) err.message = 'Pairing code was rejected (used or expired?)';
      return cb(err);
    }
    if (!json || !json.access_token) return cb(new Error('No token in pairing reply'));
    self.token = json.access_token;
    self.expiresAt = jwtExpiryMs(json.access_token);
    cb(null, { token: json.access_token, expiresAt: self.expiresAt, bound: json.token_type === 'DPoP' });
  });
};

// Watch-facing state codes.
var STATE = { idle: 0, working: 1, waiting: 2, done: 3, failed: 4, stopped: 5 };
T3.STATE = STATE;

T3.threadState = function (t) {
  if (t.pendingRuntimeRequest || t.status === 'waiting') return STATE.waiting;
  switch (t.status) {
    case 'running': case 'pending': return STATE.working;
    case 'completed': return STATE.done;
    case 'failed': return STATE.failed;
    case 'cancelled': case 'interrupted': return STATE.stopped;
    default: return t.activeRunId ? STATE.working : STATE.idle;
  }
};

// Approval-style requests can be answered with accept/decline; questions can't (yet).
T3.pendingKind = function (t) {
  var p = t.pendingRuntimeRequest;
  if (!p) return 0;
  if (p.kind === 'user_input') return 2;        // a question: answer in T3
  if (p.kind === 'auth_refresh') return 3;      // provider sign-in: answer in T3
  return 1;                                     // approval
};

// cb(err, [{ id, title, state, updatedAt, pending, requestId }])
T3.prototype.listThreads = function (limit, cb) {
  this.request('GET', '/api/orchestration/shell', null, null, function (err, snap) {
    if (err) return cb(err);
    var out = [];
    var threads = (snap && snap.threads) || [];
    for (var i = 0; i < threads.length; i++) {
      var t = threads[i];
      if (t.archivedAt || t.deletedAt) continue;
      if (t.lineage && t.lineage.relationshipToParent) continue; // subagents, side chats, forks
      out.push({
        id: t.id,
        title: t.title || 'Untitled',
        state: T3.threadState(t),
        updatedAt: Date.parse(t.updatedAt) || 0,
        pending: T3.pendingKind(t),
        requestId: t.pendingRuntimeRequest ? t.pendingRuntimeRequest.id : null,
        pinned: !!t.pinnedAt
      });
    }
    // Needs-you first, then working, then most recently updated.
    var rank = function (x) { return x.state === STATE.waiting ? 0 : x.state === STATE.working ? 1 : 2; };
    out.sort(function (a, b) { return rank(a) - rank(b) || b.updatedAt - a.updatedAt; });
    cb(null, out.slice(0, limit || 20));
  });
};

// cb(err, { id, title, role, text })
T3.prototype.threadDetail = function (id, cb) {
  var q = '?deferWork=1&deferTurns=1&pruneOffWindowMessages=1&compactItemBodies=1&dedupeBodies=1';
  this.request('GET', '/api/orchestration/threads/' + encodeURIComponent(id) + '/bounded' + q, null, null, function (err, json) {
    if (err) return cb(err);
    var p = (json && json.projection) || {};
    var msgs = p.messages || [];
    var pick = null;
    for (var i = msgs.length - 1; i >= 0; i--) {
      if (msgs[i].role === 'assistant' && msgs[i].text) { pick = msgs[i]; break; }
    }
    if (!pick && msgs.length) pick = msgs[msgs.length - 1];
    cb(null, {
      id: id,
      title: (p.thread && p.thread.title) || '',
      role: pick ? pick.role : null,
      text: pick ? pick.text : ''
    });
  });
};

// One Effect-RPC call over a fresh WebSocket. cb(err, value)
T3.prototype.rpc = function (tag, payload, cb) {
  var self = this;
  if (!this.WS) return cb(new Error('This phone app has no WebSocket support'));
  this.request('POST', '/api/auth/websocket-ticket/rpc', '', null, function (err, json) {
    if (err) return cb(err);
    if (!json || !json.ticket) return cb(new Error('No WebSocket ticket'));
    var url = self.base.replace(/^http/i, 'ws') + '/ws?wsTicket=' + encodeURIComponent(json.ticket) +
      '&orchestrationProtocol=' + PROTOCOL + '&clientSurface=mobile&clientDeviceType=phone';
    if (self.key) {
      // Browsers can't set headers on a WebSocket, so T3 takes the proof as a query parameter.
      url += '&dpop=' + encodeURIComponent(DPoP.proof(self.key, 'GET', url.split('?')[0].replace(/^ws/i, 'http'), json.ticket));
    }
    var ws;
    var done = false;
    var timer = setTimeout(function () { finish(new Error('Your computer didn\'t answer. Try again.')); }, self.timeoutMs);
    function finish(e, v) {
      if (done) return;
      done = true;
      clearTimeout(timer);
      try { ws.close(); } catch (x) { /* already closed */ }
      cb(e, v);
    }
    try {
      ws = new self.WS(url);
    } catch (e) {
      return finish(e);
    }
    ws.onopen = function () {
      ws.send(JSON.stringify({ _tag: 'Request', id: '1', tag: tag, payload: payload, headers: [] }));
    };
    ws.onmessage = function (ev) {
      var msgs;
      try { msgs = JSON.parse(typeof ev.data === 'string' ? ev.data : String(ev.data)); } catch (e) { return; }
      if (!Array.isArray(msgs)) msgs = [msgs];
      for (var i = 0; i < msgs.length; i++) {
        var m = msgs[i];
        if (m._tag === 'Ping') { ws.send(JSON.stringify({ _tag: 'Pong' })); continue; }
        if (m._tag !== 'Exit' || m.requestId !== '1') continue;
        if (m.exit && m.exit._tag === 'Success') return finish(null, m.exit.value);
        return finish(new Error(rpcFailure(m.exit)));
      }
    };
    ws.onerror = function () { finish(new Error('Couldn\'t send that to your computer. Try again.')); };
    ws.onclose = function () { finish(new Error('Your computer closed the connection. Try again.')); };
  });
};

function rpcFailure(exit) {
  var c = exit && exit.cause;
  var first = Array.isArray(c) ? c[0] : c;
  if (first && first.error && first.error.message) {
    // Errors nest causes ("Failed to launch thread" > ... > "Project not found."): add the innermost.
    var inner = first.error.cause;
    while (inner && typeof inner === 'object' && inner.cause) inner = inner.cause;
    var why = typeof inner === 'string' ? inner : inner && inner.message;
    return why && why !== first.error.message ? first.error.message + ': ' + why : first.error.message;
  }
  if (first && first.defect) return String(first.defect).split('\n')[0];
  return 'T3 refused the command';
}

// Send a user message. A busy thread queues it as its next turn.
T3.prototype.sendMessage = function (threadId, text, busy, cb) {
  this.rpc('orchestration.dispatchCommand', {
    type: 'message.dispatch',
    createdBy: 'user',
    creationSource: 'mobile',
    commandId: uuid(),
    threadId: threadId,
    messageId: uuid(),
    text: text,
    attachments: [],
    dispatchMode: { type: busy ? 'queue_after_active' : 'start_immediately' }
  }, cb);
};

// Projects a new chat can start in, with the settings a new thread copies:
// the project's default model if it has one, else those of its latest chat you started.
// cb(err, [{ id, title, modelSelection, runtimeMode }])
T3.prototype.listProjects = function (cb) {
  this.request('GET', '/api/orchestration/shell', null, null, function (err, snap) {
    if (err) return cb(err);
    var projects = (snap && snap.projects) || [];
    var threads = ((snap && snap.threads) || []).filter(function (t) {
      return !t.deletedAt && !(t.lineage && t.lineage.relationshipToParent) && t.modelSelection;
    });
    threads.sort(function (a, b) { return (Date.parse(b.createdAt) || 0) - (Date.parse(a.createdAt) || 0); });
    var anyUser = null;
    for (var k = 0; k < threads.length; k++) if (threads[k].createdBy === 'user') { anyUser = threads[k]; break; }
    var out = [];
    for (var i = 0; i < projects.length; i++) {
      var p = projects[i];
      if (p.deletedAt || p.archivedAt) continue;
      var last = null, lastAny = null;
      for (var j = 0; j < threads.length; j++) {
        if (threads[j].projectId !== p.id) continue;
        if (!lastAny) lastAny = threads[j];
        if (threads[j].createdBy === 'user') { last = threads[j]; break; }
      }
      var from = last || lastAny || anyUser;
      var model = p.defaultModelSelection || (from && from.modelSelection);
      if (!model) continue; // nothing to copy a model from; start this one in T3 first
      out.push({
        id: p.id,
        title: p.title || 'Project',
        modelSelection: model,
        runtimeMode: (from && from.runtimeMode) || 'approval-required',
        updated: last ? Date.parse(last.createdAt) || 0 : 0
      });
    }
    // Most recently used project first.
    out.sort(function (a, b) { return b.updated - a.updated; });
    cb(null, out);
  });
};

// Start a new chat in a project with a first message. T3 names the thread from it.
// cb(err, { threadId, title })
T3.prototype.startChat = function (project, text, cb) {
  var threadId = uuid();
  var seed = String(text).replace(/\s+/g, ' ').trim();
  if (seed.length > 60) seed = seed.slice(0, 57).replace(/\s+\S*$/, '') + '...';
  this.rpc('orchestration.launchThread', {
    commandId: uuid(),
    creationSource: 'mobile',
    threadId: threadId,
    projectId: project.id,
    title: seed || 'New chat',
    generateTitle: true,
    modelSelection: project.modelSelection,
    runtimeMode: project.runtimeMode,
    interactionMode: 'default',
    workspaceStrategy: { type: 'root' },
    initialMessage: { messageId: uuid(), text: text, attachments: [] }
  }, function (err, value) {
    if (err) return cb(err);
    cb(null, { threadId: (value && value.threadId) || threadId, title: seed || 'New chat' });
  });
};

// Answer an approval request: decision is 'accept' or 'decline'.
T3.prototype.respond = function (threadId, requestId, decision, cb) {
  this.rpc('orchestration.dispatchCommand', {
    type: 'runtime-request.respond',
    createdBy: 'user',
    creationSource: 'mobile',
    commandId: uuid(),
    threadId: threadId,
    requestId: requestId,
    decision: decision
  }, cb);
};

// Stop the active run.
T3.prototype.stop = function (threadId, cb) {
  this.rpc('orchestration.dispatchCommand', {
    type: 'thread.stop',
    commandId: uuid(),
    threadId: threadId,
    reason: 'Stopped from Pebble'
  }, cb);
};

// Plain text that Pebble's fonts can show: drop markdown, map typographic characters.
T3.watchText = function (md, maxBytes) {
  var s = String(md || '');
  s = s.replace(/```[\s\S]*?```/g, '[code]');
  s = s.replace(/!\[[^\]]*\]\([^)]*\)/g, '');
  s = s.replace(/\[([^\]]+)\]\([^)]*\)/g, '$1');
  s = s.replace(/`([^`]*)`/g, '$1');
  s = s.replace(/(\*\*|__)(.*?)\1/g, '$2');
  s = s.replace(/^\s{0,3}#{1,6}\s+/gm, '');
  s = s.replace(/^\s*[-*+]\s+/gm, '- ');
  s = s.replace(/^\s*>\s?/gm, '');
  s = s.replace(/<\/?[a-z][^>]*>/gi, '');
  var map = {
    '\u2014': '-', '\u2013': '-', '\u2018': "'", '\u2019': "'", '\u201c': '"', '\u201d': '"',
    '\u2026': '...', '\u2022': '-', '\u2192': '->', '\u2190': '<-', '\u00a0': ' ', '\u2264': '<=',
    '\u2265': '>=', '\u2248': '~', '\u00d7': 'x', '\u2713': 'ok', '\u2714': 'ok', '\u2717': 'x'
  };
  s = s.replace(/[\u2014\u2013\u2018\u2019\u201c\u201d\u2026\u2022\u2192\u2190\u00a0\u2264\u2265\u2248\u00d7\u2713\u2714\u2717]/g, function (c) { return map[c]; });
  s = s.replace(/[^\n\x20-\x7e\u00a1-\u024f]/g, '');
  s = s.replace(/\n{3,}/g, '\n\n').trim();
  return truncateUtf8(s, maxBytes || 1800);
};

function utf8Len(s) {
  var n = 0;
  for (var i = 0; i < s.length; i++) {
    var c = s.charCodeAt(i);
    n += c < 0x80 ? 1 : c < 0x800 ? 2 : 3;
  }
  return n;
}

function truncateUtf8(s, max) {
  if (utf8Len(s) <= max) return s;
  var n = 0;
  for (var i = 0; i < s.length; i++) {
    var c = s.charCodeAt(i);
    n += c < 0x80 ? 1 : c < 0x800 ? 2 : 3;
    if (n > max - 3) return s.slice(0, i) + '...';
  }
  return s;
}
T3.truncateUtf8 = truncateUtf8;

T3.DPoP = DPoP;
module.exports = T3;
