#!/bin/bash
# Emulator smoke test: install, pair through the settings hook, screenshot the list and a thread.
#   MSYS_NO_PATHCONV=1 wsl -d Ubuntu-24.04 -- bash /mnt/c/Projects/t3-pebble/tools/emu_test.sh <platform> <serverUrl> [pairingCode]
# Without a pairing code it keeps the emulator's stored pairing.
set -u
export PATH=$HOME/.local/bin:$PATH
PLATFORM=${1:-emery}
URL=$2
CODE=${3:-}
OUT=/mnt/c/Projects/t3-pebble/builds/shots
mkdir -p "$OUT"
cd /mnt/c/Projects/t3-pebble/watch

pebble kill >/dev/null 2>&1; sleep 1
pebble install --emulator "$PLATFORM" build/watch.pbw || exit 1
sleep 3

if [ -n "$CODE" ]; then
  LOG=$(mktemp)
  BROWSER=true pebble emu-app-config --emulator "$PLATFORM" >"$LOG" 2>&1 &
  CFG=$!
  # pebble-tool writes a redirect page whose return_to names the port it listens on for /close.
  for i in $(seq 1 20); do
    PAGE=$(ls -t ~/pebble-tool-emu-app-config-*.html 2>/dev/null | head -1)
    PORT=$([ -n "$PAGE" ] && grep -oE 'localhost%3A[0-9]+%2Fclose' "$PAGE" | grep -oE '[0-9]+' | sed -n 2p)
    [ -n "$PORT" ] && [ "$PAGE" -nt "$LOG" ] && break
    PORT=
    sleep 0.5
  done
  if [ -z "${PORT:-}" ]; then echo "no config port"; cat "$LOG"; kill $CFG; exit 1; fi
  JSON=$(python3 -c 'import json,sys,urllib.parse;print(urllib.parse.quote(json.dumps({"url":sys.argv[1],"code":sys.argv[2]})))' "$URL" "$CODE")
  echo "config port $PORT"
  for i in $(seq 1 20); do
    curl -s -m 5 -o /dev/null "http://localhost:$PORT/close?$JSON" && { echo "config sent"; break; }
    sleep 0.5
  done
  ( sleep 10; kill $CFG 2>/dev/null ) &
  wait $CFG 2>/dev/null
  cat "$LOG"
  rm -f "$LOG"
  sleep 6
fi

sleep 4
pebble screenshot --emulator "$PLATFORM" --no-open "$OUT/${PLATFORM}_list.png"
pebble emu-button --emulator "$PLATFORM" click down
sleep 1
pebble screenshot --emulator "$PLATFORM" --no-open "$OUT/${PLATFORM}_list2.png"
pebble emu-button --emulator "$PLATFORM" click select
sleep 6
pebble screenshot --emulator "$PLATFORM" --no-open "$OUT/${PLATFORM}_detail.png"
pebble emu-button --emulator "$PLATFORM" click down
sleep 1
pebble screenshot --emulator "$PLATFORM" --no-open "$OUT/${PLATFORM}_detail2.png"
pebble emu-button --emulator "$PLATFORM" click select
sleep 1
pebble screenshot --emulator "$PLATFORM" --no-open "$OUT/${PLATFORM}_reply.png"
pebble emu-button --emulator "$PLATFORM" click back
pebble emu-button --emulator "$PLATFORM" click back
ls -la "$OUT"
