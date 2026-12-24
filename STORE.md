# Pebble appstore listing

Text and assets for the store submission. Regenerate the assets with:

```sh
python tools/make_icon.py --store builds/store     # icon_80.png, icon_144.png
wsl bash tools/build.sh                             # builds/hench.pbw
wsl bash tools/store_shots.sh emery                 # builds/store/emery/*.png
wsl bash tools/store_shots.sh gabbro                # builds/store/gabbro/*.png
```

## Where and how

Submit at https://developer.repebble.com/dashboard (sign in with Google, GitHub or Apple). There is no review: the app goes live as soon as it is submitted, so test the .pbw on a watch first. New releases: New Release, upload the .pbw (same UUID, higher version), add release notes, keep "Publish immediately" checked.

`builds/store/submit/` holds every upload with the names the dashboard expects.

## Basics

| Field | Value |
| --- | --- |
| App name | Hench, powered by T3 |
| Name on the watch | Hench |
| Type | Watchapp (set by the .pbw) |
| Category | Tools & Utilities |
| Platforms | emery (Pebble Time 2), gabbro (Pebble Round 2) |
| Website URL | https://github.com/evilgenius31/hench-pebble |
| Source code URL | https://github.com/evilgenius31/hench-pebble |
| Support | https://github.com/evilgenius31/hench-pebble/issues (put it in the description; the form has no support field) |
| Donations | https://ko-fi.com/EvilGeniusSoftware |
| Visibility | Listed |
| Listing | https://apps.repebble.com/e8fcca5500f24eb99a5dcda1 |

## Short description

Check on your T3 Code agents, approve requests and reply by voice, from your wrist.

## Description

Hench is an unofficial app, powered by T3. It is not affiliated with, endorsed by, or maintained by T3 Tools, Inc. T3, T3 Code and T3 Connect are trademarks of T3 Tools, Inc.

Hench puts your T3 Code threads on your watch. Your agents do the work; you give the orders from your wrist.

- See every thread with its status: working, needs approval, needs input, done or failed.
- Feel a vibration when an agent needs you or finishes.
- Read the latest reply, then approve, deny or stop with a press or a tap.
- Reply by dictation or pick a quick answer such as "Continue" or "Looks good, commit and push".
- Start a new chat by voice: swipe left on the thread list (look for the + tab), pick a project and speak.
- Touch support: swipe and tap on Pebble Time 2 and Pebble Round 2.
- Stays paired: the pairing renews itself as long as you use Hench at least once a month.
- Larger text option, and clear messages when your phone or computer can't be reached.
- Tip: set Hench as a Quick Launch app (Settings > Quick Launch on the watch) to open it with one press.

Requires T3 Code on your computer with T3 Connect turned on, and your phone nearby with the Pebble app.

Your phone talks to your T3 Code server directly over T3 Connect. There is no third-party server in between, and your access token stays on your phone.

Setup: in T3 Code, open Settings > Sharing and access > Authorized clients and create a pairing link. Press Show link, choose T3 Connect, and press Copy link (or point your phone camera at the QR code, long-press the link and choose Copy). Open Hench's settings in the Pebble app and paste it. Copy the link rather than opening it, so the one-time code isn't used up.

Want to look around first? Enter DEMO as the pairing code to try the app with sample threads.

Free and open source (MIT). Source and support: github.com/evilgenius31/hench-pebble. Like it? ko-fi.com/EvilGeniusSoftware

## Trying it without a server

The app needs a T3 Code server to show real data. To try it without one, open the app on the watch, open its settings in the Pebble app, enter `DEMO` in the pairing field and save. Five sample threads appear; the approval, reply and stop actions all work against the sample data.

## Assets

| Asset | Size | File (in builds/store/submit) |
| --- | --- | --- |
| Large icon | 144x144 | icon_144.png |
| Small icon | 80x80 | icon_80.png |
| Screenshots, emery (up to 5) | 200x228 | emery_1_list.png ... emery_4_done.png |
| Screenshots, gabbro (up to 5) | 260x260 | gabbro_1_list.png ... gabbro_4_done.png |
| Banner, emery (optional) | 720x320 | emery_banner_720x320.png |
| Banner, gabbro (optional) | 720x320 | gabbro_banner_720x320.png |
| App | | hench.pbw |
| Menu icon (in app) | 25x25 | watch/resources/icon/menu_icon.png |
