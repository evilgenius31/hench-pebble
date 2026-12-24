#!/bin/bash
# Store screenshots from demo mode (no real threads):
#   MSYS_NO_PATHCONV=1 wsl -d Ubuntu-24.04 -- bash /mnt/c/Projects/t3-pebble/tools/store_shots.sh emery
set -u
export PATH=$HOME/.local/bin:$PATH
P=${1:-emery}
OUT=/mnt/c/Projects/t3-pebble/builds/store/$P
mkdir -p "$OUT"
cd /mnt/c/Projects/t3-pebble/watch
pebble kill >/dev/null 2>&1; sleep 1
pebble install --emulator "$P" build/watch.pbw || exit 1
sleep 3
LOG=$(mktemp)
BROWSER=true pebble emu-app-config --emulator "$P" >"$LOG" 2>&1 &
CFG=$!
for i in $(seq 1 20); do
  PAGE=$(ls -t ~/pebble-tool-emu-app-config-*.html 2>/dev/null | head -1)
  PORT=$([ -n "$PAGE" ] && grep -oE 'localhost%3A[0-9]+%2Fclose' "$PAGE" | grep -oE '[0-9]+' | sed -n 2p)
  [ -n "$PORT" ] && [ "$PAGE" -nt "$LOG" ] && break
  PORT=; sleep 0.5
done
JSON=$(python3 -c 'import json,urllib.parse;print(urllib.parse.quote(json.dumps({"url":"","code":"DEMO","big":False})))')
for i in $(seq 1 20); do curl -s -m 5 -o /dev/null "http://localhost:$PORT/close?$JSON" && break; sleep 0.5; done
( sleep 8; kill $CFG 2>/dev/null ) & wait $CFG 2>/dev/null; rm -f "$LOG"
shot() { sleep "$2"; pebble screenshot --emulator "$P" --no-open "$OUT/$1.png" >/dev/null 2>&1; }
btn() { pebble emu-button --emulator "$P" click "$1"; }
shot 1_list 5
btn select; shot 2_approval 3
btn select; shot 3_reply_menu 1
btn back; btn back; sleep 1
btn down; btn down; btn select; shot 4_done 3
btn back; sleep 1
ls -la "$OUT"
