// Settings page, served as a data: URI so the app needs no web host.

function pageScript() {
  var params = {};
  location.search.slice(1).split('&').forEach(function (kv) {
    var i = kv.indexOf('=');
    if (i > 0) params[kv.slice(0, i)] = decodeURIComponent(kv.slice(i + 1));
  });
  var returnTo = params.return_to || 'pebblejs://close#';
  var $ = function (id) { return document.getElementById(id); };
  $('url').value = STATE.url || '';
  var status = 'Not paired yet.';
  if (STATE.paired) {
    status = STATE.renews
      ? 'Paired. Stays paired as long as you open Hench at least once every 30 days.'
      : 'Paired until ' + (STATE.expires || 'the token expires') + '. Pair again with a new link to make it renew automatically.';
  }
  if (STATE.demo) status = 'Demo mode (sample threads). Pair below to use your own.';
  $('status').textContent = status;
  $('big').checked = !!STATE.big;
  $('unpair').style.display = STATE.paired || STATE.demo ? '' : 'none';

  function close(response) {
    location.href = returnTo + encodeURIComponent(JSON.stringify(response));
  }
  $('save').onclick = function () {
    close({ url: $('url').value.trim(), code: $('code').value.trim(), big: $('big').checked });
  };
  $('unpair').onclick = function () { close({ unpair: true }); };
}

exports.url = function (state) {
  var html = '<!DOCTYPE html><html><head><meta charset="utf-8">' +
    '<meta name="viewport" content="width=device-width,initial-scale=1">' +
    '<title>Hench</title><style>' +
    'body{font:16px -apple-system,system-ui,sans-serif;margin:0;padding:20px;background:#111;color:#eee}' +
    'h1{font-size:22px;margin:0 0 4px}p{color:#aaa;line-height:1.4}' +
    'label{display:block;margin:18px 0 6px;font-weight:600}' +
    'input{width:100%;box-sizing:border-box;padding:12px;font-size:16px;border-radius:8px;border:1px solid #444;background:#222;color:#fff}' +
    'button{width:100%;padding:14px;margin-top:22px;font-size:17px;border:0;border-radius:8px;background:#3b82f6;color:#fff}' +
    '#unpair{background:#333}code{background:#222;padding:2px 5px;border-radius:4px}' +
    '.row{display:flex;align-items:center;gap:10px;margin-top:22px}.row input{width:auto;transform:scale(1.4)}' +
    '</style></head><body>' +
    '<h1>Hench</h1><p><small>Powered by T3</small></p><p id="status"></p>' +
    '<label for="code">Pairing link or code</label>' +
    '<input id="code" placeholder="Link, or a code like ABCD2345EFGH" autocapitalize="characters" autocorrect="off">' +
    '<p>In T3 Code on your computer, go to Settings > Sharing and access > Authorized clients and create a pairing link. ' +
    'Press Show link and choose T3 Connect under Reach this machine via. Then press Copy link and get it to your phone, or point your phone camera at the QR code, ' +
    'long-press the link that appears and choose Copy. Paste it here.</p>' +
    '<p>Copy the link rather than opening it: if it opens in a browser or in T3 Code\'s own app and you add it there, the one-time code is used up. ' +
    'A link expires after a few minutes. Enter DEMO to try the app with sample threads.</p>' +
    '<label for="url">Server address (only needed with a bare code; shown under T3 Connect)</label>' +
    '<input id="url" placeholder="https://your-host.t3coderelay.com" autocapitalize="off" autocorrect="off">' +
    '<div class="row"><input type="checkbox" id="big"><label for="big" style="margin:0">Larger text on the watch</label></div>' +
    '<button id="save">Save</button><button id="unpair">Unpair</button>' +
    '<p><small>Tip: open Hench in one press with Quick Launch. On the watch, go to Settings > Quick Launch and pick Hench for a button.</small></p>' +
    '<p><small>Unofficial app. Not affiliated with, endorsed by, or maintained by T3 Tools, Inc.</small></p>' +
    '<script>var STATE=' + JSON.stringify(state).replace(/</g, '\\u003c') + ';' +
    pageScript.toString() + 'pageScript();</script></body></html>';
  return 'data:text/html;charset=utf-8,' + encodeURIComponent(html);
};
