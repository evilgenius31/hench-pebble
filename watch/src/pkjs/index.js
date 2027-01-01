// Phone side of Hench: pairing, polling thread status, and relaying commands.
var T3 = require('./t3');
var configPage = require('./config');
var Demo = require('./demo');

var CMD = {
  // watch -> phone
  LIST: 1, DETAIL: 2, SEND: 3, APPROVE: 4, DENY: 5, STOP: 6, PROJECTS: 7, NEW_CHAT: 8,
  // phone -> watch
  LIST_BEGIN: 10, ITEM: 11, LIST_END: 12, DETAIL_REPLY: 13, RESULT: 14, ERROR: 15,
  PROJ_BEGIN: 16, PROJ: 17, PROJ_END: 18, CREATED: 19, PREFS: 20
};
var WARN_DAYS = 3;
// Aplite (original Pebble, Steel) has little memory: the watch keeps fewer threads and a shorter reply.
// Set in setLimits() once the watch is known.
var MAX_THREADS = 20;
var MAX_PROJECTS = 12;
var POLL_MS = 5000;
var DETAIL_BYTES = 1800;

function setLimits() {
  var aplite = false;
  try { var w = Pebble.getActiveWatchInfo && Pebble.getActiveWatchInfo(); aplite = !!(w && w.platform === 'aplite'); }
  catch (e) { /* older app: assume a newer watch */ }
  MAX_THREADS = aplite ? 10 : 20;
  MAX_PROJECTS = aplite ? 8 : 12;
  DETAIL_BYTES = aplite ? 900 : 1800;
}

var client = null;
var threads = {};          // id -> last thread summary from listThreads
var lastSent = '';         // serialized list last pushed to the watch
var prevStates = null;     // id -> state, to buzz on transitions
var pollTimer = null;

function settings() {
  return {
    url: localStorage.getItem('t3_url') || '',
    token: localStorage.getItem('t3_token') || '',
    expiresAt: parseInt(localStorage.getItem('t3_expires') || '0', 10),
    key: readKey(),
    big: localStorage.getItem('t3_big') === '1'
  };
}

// The DPoP key a renewing pairing is bound to (a JWK with its private part).
function readKey() {
  try { return JSON.parse(localStorage.getItem('t3_key') || 'null'); } catch (e) { return null; }
}

function saveToken(token, expiresAt) {
  localStorage.setItem('t3_token', token);
  localStorage.setItem('t3_expires', String(expiresAt || 0));
}

function forgetPairing() {
  localStorage.removeItem('t3_token');
  localStorage.removeItem('t3_expires');
  localStorage.removeItem('t3_key');
  client = null;
}

var demo = null;
function makeClient() {
  if (localStorage.getItem('t3_demo') === '1') {
    client = demo || (demo = new Demo());
    return client;
  }
  var s = settings();
  client = s.url && s.token ? new T3({ url: s.url, token: s.token, key: s.key, onToken: saveToken }) : null;
  return client;
}

// --- AppMessage queue: one message in flight, each waits for the watch's ack. ---
var queue = [];
var sending = false;
function send(msg) {
  queue.push({ msg: msg, tries: 0 });
  pump();
}
function pump() {
  if (sending || !queue.length) return;
  sending = true;
  var item = queue[0];
  Pebble.sendAppMessage(item.msg, function () {
    queue.shift();
    sending = false;
    pump();
  }, function () {
    sending = false;
    if (++item.tries >= 3) queue.shift();
    setTimeout(pump, 200);
  });
}

function showError(text) {
  send({ Cmd: CMD.ERROR, Text: text });
}

function needClient() {
  if (client || makeClient()) return true;
  showError('Not paired yet. On your phone, open the Pebble app, then Hench\'s settings, and paste a pairing link from T3 Code.');
  return false;
}

function handleAuthError(err) {
  if (err && err.auth) forgetPairing();
  var message = err ? err.message : 'Unknown error';
  if (message !== T3.UNREACHABLE) return showError(message);
  // Maybe the Pebble app, not the network, is stopping us: say so.
  checkPermission(function (blocked) { showError(blocked || message); });
}

// The Pebble app (2.0 and later) asks before an app reaches the internet or the local network.
// Calls back with a message when that is what stops Hench from reaching the server, else null.
function checkPermission(done) {
  var perms = typeof Pebble !== 'undefined' && Pebble.permissions;
  var key = T3.permissionFor(settings().url);
  if (!perms || typeof perms.query !== 'function' || !key) return done(null);
  var what = key === 'LocalNetwork' ? 'your local network' : 'the internet';
  var answered = false;
  function once(msg) { if (!answered) { answered = true; done(msg); } }
  setTimeout(function () { once(null); }, 3000);
  try {
    perms.query(key).then(function (state) {
      if (state === 'prompt') once('Allow Hench to use ' + what + ': the Pebble app on your phone is asking.');
      else if (state === 'denied') once('Hench isn\'t allowed to use ' + what + '. Allow it in the Pebble app, under Hench\'s permissions.');
      else once(null);
    }, function () { once(null); });
  } catch (e) { once(null); }
}

// Older pairings (bearer tokens) still expire after 30 days: warn once per launch near the end.
var warnedExpiry = false;
function warnIfExpiring() {
  var s = settings();
  if (warnedExpiry || s.key || !s.expiresAt || localStorage.getItem('t3_demo') === '1') return;
  var days = Math.ceil((s.expiresAt - Date.now()) / 86400000);
  if (days > WARN_DAYS) return;
  warnedExpiry = true;
  showError('Pairing ends in ' + (days <= 1 ? 'a day' : days + ' days') +
    '. Pair again from Hench\'s settings and it will renew itself from then on.');
}

function sendPrefs() {
  send({ Cmd: CMD.PREFS, State: settings().big ? 1 : 0 });
}

// --- thread list ---
function refreshList(force) {
  if (!needClient()) return;
  client.listThreads(MAX_THREADS, function (err, list) {
    if (err) return handleAuthError(err);
    warnIfExpiring();
    var vibe = 0;
    threads = {};
    for (var i = 0; i < list.length; i++) {
      var t = list[i];
      threads[t.id] = t;
      if (prevStates && prevStates[t.id] !== undefined && prevStates[t.id] !== t.state) {
        if (t.state === T3.STATE.waiting) vibe = 2;
        else if ((t.state === T3.STATE.done || t.state === T3.STATE.failed) &&
                 prevStates[t.id] === T3.STATE.working && vibe < 1) vibe = 1;
      }
    }
    prevStates = {};
    for (var j = 0; j < list.length; j++) prevStates[list[j].id] = list[j].state;

    // Working rows show no time, so their constant updates don't trigger a resend.
    var key = JSON.stringify(list.map(function (t) {
      return [t.id, t.title, t.state, t.pending, t.state === T3.STATE.working ? 0 : t.updatedAt];
    }));
    if (!force && key === lastSent && !vibe) return;
    lastSent = key;
    send({ Cmd: CMD.LIST_BEGIN, Count: list.length });
    for (var k = 0; k < list.length; k++) {
      var th = list[k];
      send({
        Cmd: CMD.ITEM, Index: k, Id: th.id,
        Title: T3.truncateUtf8(T3.watchText(th.title, 80), 63),
        State: th.state, Pending: th.pending,
        Ago: Math.round(th.updatedAt / 1000)  // epoch seconds; the watch works out "5m ago"
      });
    }
    send({ Cmd: CMD.LIST_END, Count: list.length, Vibe: vibe });
  });
}

function startPolling() {
  stopPolling();
  pollTimer = setInterval(function () { refreshList(false); }, POLL_MS);
}
function stopPolling() {
  if (pollTimer) clearInterval(pollTimer);
  pollTimer = null;
}

// --- thread detail ---
function sendDetail(id) {
  if (!needClient()) return;
  client.threadDetail(id, function (err, d) {
    if (err) return handleAuthError(err);
    var t = threads[id] || {};
    var text = T3.watchText(d.text, DETAIL_BYTES) || '(No reply yet)';
    if (d.role === 'user') text = 'You: ' + text;
    send({
      Cmd: CMD.DETAIL_REPLY, Id: id,
      Title: T3.truncateUtf8(T3.watchText(d.title || t.title || '', 80), 63),
      State: t.state || 0, Pending: t.pending || 0, Text: text
    });
  });
}

// --- commands ---
function result(ok, text) {
  send({ Cmd: CMD.RESULT, State: ok ? 1 : 0, Text: text });
  if (ok) setTimeout(function () { refreshList(true); }, 1500);
}

function runCommand(cmd, id, text) {
  if (!needClient()) return;
  var t = threads[id] || {};
  var done = function (okText) {
    return function (err) {
      if (err) {
        if (err.auth) handleAuthError(err);
        return result(false, err.message);
      }
      result(true, okText);
    };
  };
  if (cmd === CMD.SEND) {
    if (!text) return result(false, 'Nothing to send');
    var busy = t.state === T3.STATE.working;
    client.sendMessage(id, text, busy, done(busy ? 'Queued' : 'Sent'));
  } else if (cmd === CMD.APPROVE || cmd === CMD.DENY) {
    if (!t.requestId || t.pending !== 1) return result(false, 'Nothing to approve');
    client.respond(id, t.requestId, cmd === CMD.APPROVE ? 'accept' : 'decline',
      done(cmd === CMD.APPROVE ? 'Approved' : 'Denied'));
  } else if (cmd === CMD.STOP) {
    client.stop(id, done('Stopping'));
  }
}

// --- new chat ---
var projects = {};         // id -> project from listProjects, for startChat

function sendProjects() {
  if (!needClient()) return;
  client.listProjects(function (err, list) {
    if (err) return handleAuthError(err);
    list = list.slice(0, MAX_PROJECTS);
    projects = {};
    send({ Cmd: CMD.PROJ_BEGIN, Count: list.length });
    for (var i = 0; i < list.length; i++) {
      projects[list[i].id] = list[i];
      send({ Cmd: CMD.PROJ, Index: i, Id: list[i].id,
             Title: T3.truncateUtf8(T3.watchText(list[i].title, 60), 31) });
    }
    send({ Cmd: CMD.PROJ_END, Count: list.length });
  });
}

function newChat(projectId, text) {
  if (!needClient()) return;
  var p = projects[projectId];
  if (!p) return result(false, 'Project not found. Try again.');
  if (!text) return result(false, 'Nothing to send');
  client.startChat(p, text, function (err, res) {
    if (err) {
      if (err.auth) return handleAuthError(err);
      return result(false, err.message);
    }
    threads[res.threadId] = { id: res.threadId, title: res.title, state: T3.STATE.working, pending: 0 };
    send({ Cmd: CMD.CREATED, Id: res.threadId, Title: T3.truncateUtf8(T3.watchText(res.title, 80), 63) });
    setTimeout(function () { refreshList(true); }, 1500);
  });
}

Pebble.addEventListener('ready', function () {
  setLimits();
  sendPrefs();
  makeClient();
  refreshList(true);
  startPolling();
});

Pebble.addEventListener('appmessage', function (e) {
  var p = e.payload || {};
  switch (p.Cmd) {
    case CMD.LIST: refreshList(true); break;
    case CMD.DETAIL: sendDetail(p.Id); break;
    case CMD.SEND: case CMD.APPROVE: case CMD.DENY: case CMD.STOP:
      runCommand(p.Cmd, p.Id, p.Text);
      break;
    case CMD.PROJECTS: sendProjects(); break;
    case CMD.NEW_CHAT: newChat(p.Id, p.Text); break;
  }
});

// --- settings page: server URL + pairing code ---
Pebble.addEventListener('showConfiguration', function () {
  var s = settings();
  Pebble.openURL(configPage.url({
    url: s.url,
    paired: !!s.token,
    renews: !!(s.token && s.key),
    big: s.big,
    demo: localStorage.getItem('t3_demo') === '1',
    expires: s.expiresAt ? new Date(s.expiresAt).toDateString() : ''
  }));
});

Pebble.addEventListener('webviewclosed', function (e) {
  console.log('settings closed, response length ' + (e && e.response ? e.response.length : 0));
  if (!e || !e.response) return showError('Settings closed without saving.');
  var data;
  try { data = JSON.parse(decodeURIComponent(e.response)); } catch (x) {
    try { data = JSON.parse(e.response); } catch (y) { return showError('Could not read the settings page reply.'); }
  }
  if (typeof data.big === 'boolean') {
    localStorage.setItem('t3_big', data.big ? '1' : '0');
    sendPrefs();
  }
  if (data.unpair) {
    localStorage.removeItem('t3_demo');
    forgetPairing();
    return showError('Unpaired. Open settings to pair again.');
  }
  var parsed = T3.parsePairing(data.code || '');
  if (parsed.code === 'DEMO') {
    localStorage.setItem('t3_demo', '1');
    makeClient();
    lastSent = '';
    prevStates = null;
    return result(true, 'Demo mode: sample threads');
  }
  var url = T3.normalizeUrl(data.url || parsed.url);
  if (!url) return showError('Paste a pairing link from T3 Code\'s settings.');
  if (T3.isLoopback(url)) {
    return showError('That link points at your computer itself. In T3 Code press Show link, choose T3 Connect under Reach this machine via, and copy the link again.');
  }
  localStorage.setItem('t3_url', url);
  if (!parsed.code) {
    makeClient();
    return refreshList(true);
  }
  showError('Pairing...');
  // A key-bound (DPoP) pairing renews itself; fall back to a plain 30-day token if signing isn't possible.
  var key = null;
  try { if (T3.DPoP.supported) key = T3.DPoP.generateKey(); } catch (x) { key = null; }
  var c = new T3({ url: url, key: key });
  c.pair(parsed.code, 'Hench (Pebble)', function (err, res) {
    if (err) return showError(err.message);
    localStorage.removeItem('t3_demo');
    demo = null;
    saveToken(res.token, res.expiresAt);
    if (key && res.bound) localStorage.setItem('t3_key', JSON.stringify(key));
    else localStorage.removeItem('t3_key');
    warnedExpiry = false;
    makeClient();
    lastSent = '';
    result(true, 'Paired with T3 Code');
  });
});
