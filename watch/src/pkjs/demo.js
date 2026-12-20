// Demo mode: pairing code "DEMO" shows sample threads with no T3 Code server.
// For trying the app, store review, and screenshots. Same interface as t3.js.
var T3 = require('./t3');
var S = T3.STATE;

function now() { return Date.now(); }

function Demo() {
  var t = now();
  this.threads = [
    { id: 'demo-1', title: 'Fix flaky login test', state: S.waiting, pending: 1, requestId: 'demo-req',
      updatedAt: t - 40 * 1000,
      text: 'The test fails when the session cookie expires mid-run. I want to run the full auth suite to confirm the fix:\n\nnpm test -- auth\n\nApprove to continue.' },
    { id: 'demo-2', title: 'Add dark mode to settings page', state: S.working, pending: 0, updatedAt: t - 5 * 1000,
      text: 'Working on it: theme tokens are in place, now updating the settings components to read them.' },
    { id: 'demo-3', title: 'Upgrade to React 19', state: S.done, pending: 0, updatedAt: t - 12 * 60 * 1000,
      text: 'Done. All 214 tests pass on React 19.\n\n- Replaced the two deprecated lifecycle methods\n- Removed the old act() shim\n- No visual changes\n\nReady for review.' },
    { id: 'demo-4', title: 'Write release notes for v2.3', state: S.done, pending: 0, updatedAt: t - 2 * 3600 * 1000,
      text: 'Release notes are in CHANGELOG.md under 2.3.0: three features, five fixes, and one deprecation notice for the old export format.' },
    { id: 'demo-5', title: 'Investigate memory spike', state: S.failed, pending: 0, updatedAt: t - 26 * 3600 * 1000,
      text: 'Stopped: the profiler could not attach to the production container. Run it against staging instead?' }
  ];
}

Demo.prototype.find = function (id) {
  for (var i = 0; i < this.threads.length; i++) if (this.threads[i].id === id) return this.threads[i];
  return null;
};

Demo.prototype.listThreads = function (limit, cb) {
  var rank = function (x) { return x.state === S.waiting ? 0 : x.state === S.working ? 1 : 2; };
  var list = this.threads.map(function (t) {
    return { id: t.id, title: t.title, state: t.state, updatedAt: t.updatedAt, pending: t.pending,
             requestId: t.requestId || null };
  });
  list.sort(function (a, b) { return rank(a) - rank(b) || b.updatedAt - a.updatedAt; });
  setTimeout(function () { cb(null, list); }, 150);
};

Demo.prototype.threadDetail = function (id, cb) {
  var t = this.find(id);
  setTimeout(function () {
    if (!t) return cb(new Error('No such thread'));
    cb(null, { id: id, title: t.title, role: 'assistant', text: t.text });
  }, 200);
};

// Pretend the agent works on it for a few seconds, then answers.
Demo.prototype.work = function (t, reply) {
  t.state = S.working;
  t.pending = 0;
  t.requestId = null;
  t.updatedAt = now();
  t.text = 'Working on it...';
  setTimeout(function () {
    t.state = S.done;
    t.updatedAt = now();
    t.text = reply;
  }, 8000);
};

Demo.prototype.sendMessage = function (id, text, busy, cb) {
  var t = this.find(id);
  if (!t) return cb(new Error('No such thread'));
  this.work(t, 'Got it: "' + text + '". (Demo mode: pair with T3 Code in settings to talk to real agents.)');
  setTimeout(function () { cb(null, {}); }, 300);
};

Demo.prototype.respond = function (id, requestId, decision, cb) {
  var t = this.find(id);
  if (!t) return cb(new Error('No such thread'));
  this.work(t, decision === 'accept'
    ? 'All 38 auth tests pass. The fix is committed on branch fix-login-flake.'
    : 'Okay, I won\'t run the suite. The fix is ready for you to test by hand.');
  setTimeout(function () { cb(null, {}); }, 300);
};

Demo.prototype.stop = function (id, cb) {
  var t = this.find(id);
  if (t) {
    t.state = S.stopped;
    t.updatedAt = now();
    t.text = 'Stopped.';
  }
  setTimeout(function () { cb(null, {}); }, 300);
};

Demo.prototype.listProjects = function (cb) {
  setTimeout(function () {
    cb(null, [{ id: 'demo-p1', title: 'web-app' }, { id: 'demo-p2', title: 'api-server' }]);
  }, 150);
};

Demo.prototype.startChat = function (project, text, cb) {
  var t = { id: 'demo-' + now(), title: String(text).slice(0, 40), state: S.working, pending: 0, updatedAt: now() };
  this.threads.push(t);
  this.work(t, 'Started in ' + project.title + ': "' + text + '". (Demo mode: pair with T3 Code in settings to talk to real agents.)');
  setTimeout(function () { cb(null, { threadId: t.id, title: t.title }); }, 300);
};

module.exports = Demo;
