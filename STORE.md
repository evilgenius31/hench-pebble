# Pebble appstore listing

Text and assets for the store submission. Regenerate the assets with:

```sh
python tools/make_icon.py --store builds/store     # icon_48.png, icon_144.png
wsl bash tools/build.sh                             # builds/hench.pbw
wsl bash tools/store_shots.sh emery                 # builds/store/emery/*.png
wsl bash tools/store_shots.sh gabbro                # builds/store/gabbro/*.png
```

## Basics

| Field | Value |
| --- | --- |
| Name | Hench, powered by T3 |
| Name on the watch | Hench |
| Type | Watchapp |
| Category | Tools & Utilities |
| Platforms | Pebble Time 2 (emery), Pebble Round 2 (gabbro) |
| Source | https://github.com/evilgenius31/hench-pebble |
| Support | https://github.com/evilgenius31/hench-pebble/issues |
| Donations | https://ko-fi.com/EvilGeniusSoftware |
| Configurable | Yes (pairing page) |

## Short description

Check on your T3 Code agents, approve requests and reply by voice, from your wrist.

## Description

Hench is an unofficial app, powered by T3. It is not affiliated with, endorsed by, or maintained by T3 Tools, Inc. T3, T3 Code and T3 Connect are trademarks of T3 Tools, Inc.

Hench puts your T3 Code threads on your watch. Your agents do the work; you give the orders from your wrist.

- See every thread with its status: working, needs approval, needs input, done or failed.
- Feel a vibration when an agent needs you or finishes.
- Read the latest reply, then approve, deny or stop with a press or a tap.
- Reply by dictation or pick a quick answer such as "Continue" or "Looks good, commit and push".
- Start a new chat by voice: swipe left on the thread list, pick a project and speak.
- Touch support: swipe and tap on Pebble Time 2 and Pebble Round 2.
- Stays paired: the pairing renews itself as long as you use Hench at least once a month.
- Larger text option, and clear messages when your phone or computer can't be reached.
- Tip: set Hench as a Quick Launch app (Settings > Quick Launch on the watch) to open it with one press.

Your phone talks to your T3 Code server directly over T3 Connect. There is no third-party server in between, and your access token stays on your phone.

Setup: in T3 Code, open Settings > Sharing and access > Authorized clients and create a pairing link. Press Show link, choose T3 Connect, and scan or copy the link. Open this app's settings on your phone and paste it. Copy the link rather than opening it, so the one-time code isn't used up.

Want to look around first? Enter DEMO as the pairing code to try the app with sample threads.

Free and open source (MIT).

## Notes for reviewers

The app needs a T3 Code server to show real data. To review without one, open the app on the watch, open its settings in the Pebble app, enter `DEMO` in the pairing field and save. Five sample threads appear; the approval, reply and stop actions all work against the sample data.

## Assets

| Asset | File |
| --- | --- |
| Large icon (144x144) | builds/store/icon_144.png |
| Small icon (48x48) | builds/store/icon_48.png |
| Screenshots, Time 2 | builds/store/emery/1_list.png ... 4_done.png |
| Screenshots, Round 2 | builds/store/gabbro/1_list.png ... 4_done.png |
| Menu icon (in app) | watch/resources/icon/menu_icon.png |
