#!/bin/bash
# Build the watch app in WSL: MSYS_NO_PATHCONV=1 wsl -d Ubuntu-24.04 -- bash /mnt/c/Projects/t3-pebble/tools/build.sh
set -e
export PATH=$HOME/.local/bin:$PATH
cd "$(dirname "$0")/../watch"
pebble build
mkdir -p ../builds
cp build/watch.pbw ../builds/t3-pebble.pbw 2>/dev/null || cp build/*.pbw ../builds/t3-pebble.pbw
ls -la ../builds/t3-pebble.pbw
