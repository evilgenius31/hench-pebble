# Hench, powered by T3

> **Hench is an unofficial app, powered by T3. It is not affiliated with, endorsed by, or maintained by T3 Tools, Inc. T3, T3 Code and T3 Connect are trademarks of T3 Tools, Inc.**

**[Get it on the Pebble Appstore](https://apps.repebble.com/e8fcca5500f24eb99a5dcda1)**

Hench is a watch app for Pebble watches that shows your T3 Code threads and lets you answer them. It runs on every Pebble: Pebble Time 2 (emery) and Round 2 (gabbro) with touch, Pebble 2 Duo (flint), Pebble 2 (diorite), Pebble Time and Time Steel (basalt), Time Round (chalk), and the original Pebble and Pebble Steel (aplite).

| | Thread list | Needs approval | Reply menu | Finished thread |
| --- | --- | --- | --- | --- |
| **Pebble Time 2** | <img src="docs/screenshots/emery_1_list.png" width="200" alt="Pebble Time 2: list"> | <img src="docs/screenshots/emery_2_approval.png" width="200" alt="Pebble Time 2: approval"> | <img src="docs/screenshots/emery_3_reply_menu.png" width="200" alt="Pebble Time 2: reply menu"> | <img src="docs/screenshots/emery_4_done.png" width="200" alt="Pebble Time 2: done"> |
| **Pebble Round 2** | <img src="docs/screenshots/gabbro_1_list.png" width="200" alt="Pebble Round 2: list"> | <img src="docs/screenshots/gabbro_2_approval.png" width="200" alt="Pebble Round 2: approval"> | <img src="docs/screenshots/gabbro_3_reply_menu.png" width="200" alt="Pebble Round 2: reply menu"> | <img src="docs/screenshots/gabbro_4_done.png" width="200" alt="Pebble Round 2: done"> |

<sub>Screenshots from the emulator in demo mode (pairing code `DEMO`).</sub>

- **Thread list**: threads that need you come first, then running ones, then the most recent. Each row shows its state (working, needs you, done, failed) and how long ago it changed. The list refreshes every 5 s while the app is open, and the "ago" times tick over each minute. An open thread reloads its reply when it changes and every 10 s while it works. The watch buzzes when a thread finishes (one pulse) or starts waiting on you (two pulses).
- **Thread view**: the agent's latest reply, cleaned up for the watch's fonts.
- **Replies**: dictate a reply or pick a canned one. Busy threads queue it as their next turn. Pending approvals get Approve and Deny. Running threads get Stop.
- **New chat**: on the thread list, swipe left (or hold Select). Watches without touch have a **+ New chat** row at the top of the list. Pick a project if you have more than one, dictate the first message, and the new thread opens. It uses the project's default model, or the model and access mode of the latest chat you started there.
- **Touch**: drag to scroll, tap a row to open it, swipe right to go back, swipe left for a new chat on the list (the **+** tab on the list's right edge is a reminder; select on other screens), and tap a thread's text to reply. The buttons still work. Needs Touch turned on in the watch's settings.
- **Larger text**: a switch on the settings page.
- **Older watches**: black-and-white watches mark threads that need you with a filled dot and running ones with a ring. The original Pebble and Pebble Steel (aplite) have no microphone, so they reply with the canned replies and can't start new chats; they also keep 10 threads and a shorter reply, to fit their memory.
- **Plain-language problems**: the watch says when it can't reach your phone (Bluetooth off, Pebble app closed) or your computer (asleep, T3 Code or T3 Connect off).
- **Permissions**: the Pebble app (2.0 and later) asks before an app uses the network. Hench asks for **Internet**, to reach T3 Code at whatever address you pair with, and, only if you pair with a home network or tailnet address (such as `192.168.x.x` or `100.x.x.x`), **Local network**. If one is turned off, the watch says so instead of "can't reach your computer".
- **Quick Launch**: on the watch, Settings > Quick Launch can open Hench from a long press of a button.

There is no extra server. The phone half (PebbleKit JS in the Core app) talks to T3 Code directly, the same way T3's mobile app does. It works anywhere when T3 Connect is on, because the tunnel gives your computer an HTTPS address.

## Pairing

1. In T3 Code on your computer, go to **Settings > Sharing and access > Authorized clients** and create a pairing link. Turn on T3 Connect first so the link uses an address your phone can reach from anywhere. If you choose scopes, `orchestration:read` and `orchestration:operate` are all the app needs.
2. On the new link, press **Show link** and choose **T3 Connect** under *Reach this machine via*. Then press **Copy link** and get it to your phone, or point your phone camera at the QR code, long-press the link that appears and choose **Copy**. Copy it rather than opening it: if the link opens in a browser or in T3 Code's own app and you add it there, its one-time code is used up. The link looks like `https://app.t3.codes/pair?host=…#token=…` and carries both your server address and the code.
3. In the Core app, open Hench → Settings, paste the link, and tap Save. If you only have a code, paste it and fill in Server address too: it's the address shown under T3 Connect in that same picker (`tools/pair-pebble.ps1` also prints it).

A link works once and expires after a few minutes. Hench binds the pairing to a key it creates on your phone (DPoP), so it renews itself: it stays paired as long as you open Hench at least once every 30 days. If the phone can't sign requests, Hench falls back to a plain 30-day token and warns you on the watch a few days before it ends. Revoke it any time from T3 Code's settings or with `t3 auth session list` / `t3 auth session revoke <id>`.

**From a terminal instead:** `tools/pair-pebble.ps1` (Windows, from a clone of this repo) prints your T3 Connect address and a code limited to those two scopes. Enter both on the settings page. Anyone with T3's `t3` command can also run `t3 pair --scope orchestration:read --scope orchestration:operate` and paste the printed pairing URL. That URL only works on your phone if it isn't a `127.0.0.1` address.

## Notifications when the app is closed

PebbleKit JS only runs while the watch app is open, so the app can't alert you in the background. T3 Code's own iPhone app already sends push notifications through T3 Connect ("publish agent activity"). The Core app mirrors those to the watch like any other notification.

## How it talks to T3 Code

| What | Endpoint |
|---|---|
| Pair | `POST /oauth/token`, token exchange of the pairing code (`environment-bootstrap` subject type), with a `DPoP` proof header (ES256) so the token is key-bound |
| Stay paired | Key-bound tokens last an hour. Before one runs out, `POST /oauth/token` again with the current token as an `access_token` subject and a fresh proof; each renewal extends the 30-day session. Every request carries `Authorization: DPoP <token>` plus a proof; the WebSocket takes its proof as a `dpop` query parameter (`htu` with an `http(s)` scheme) |
| Thread list | `GET /api/orchestration/shell` with header `x-t3-orchestration-protocol: 2` |
| Latest reply | `GET /api/orchestration/threads/:id/bounded?...` → `projection.messages` |
| Commands | `POST /api/auth/websocket-ticket/rpc`, then WebSocket `/ws?wsTicket=…&orchestrationProtocol=2`, Effect RPC JSON `{"_tag":"Request","tag":"orchestration.dispatchCommand",…}` with `message.dispatch`, `runtime-request.respond` or `thread.stop` |
| New chat | Same WebSocket, `orchestration.launchThread` with `projectId`, `modelSelection`, `runtimeMode`, `interactionMode: "default"`, `workspaceStrategy: {"type":"root"}` and an `initialMessage`; projects and their defaults come from the shell snapshot |

None of this is a documented public API. It was read from T3 Code 0.1.16 (orchestration protocol 2) and may change in later releases.

## Build and test

```sh
# WSL, Pebble SDK 4.44 or later (needed for the permissions in package.json)
MSYS_NO_PATHCONV=1 wsl -d Ubuntu-24.04 -- bash /mnt/c/Projects/t3-pebble/tools/build.sh   # -> builds/hench.pbw

# The phone client against a live server (validates commands on a made-up thread id; sends nothing real)
node tools/test_t3.mjs <serverUrl> <pairingCode>
node tools/test_dpop.mjs                                 # DPoP signer vs Node's crypto and RFC 6979
node tools/test_dpop_live.mjs <serverUrl> <pairingCode>  # key-bound pairing, WebSocket proof, renewal

# Emulator: install, pair through the settings hook, screenshot to builds/shots
MSYS_NO_PATHCONV=1 wsl -d Ubuntu-24.04 -- bash /mnt/c/Projects/t3-pebble/tools/emu_test.sh emery <serverUrl> <pairingCode>
```

The emulator can't inject touches or dictation, so test those on the watch.

## Security

A paired watch can send prompts to your agents, which run on your computer with whatever access their threads have. Keep the pairing code private. If you lose the phone, revoke the "Hench (Pebble)" session in T3 Code's settings or with `t3 auth session revoke`.

## Support

If this saves you a trip to your desk, you can [buy me a coffee on Ko-fi](https://ko-fi.com/EvilGeniusSoftware).

## License

MIT. See [LICENSE](LICENSE).
