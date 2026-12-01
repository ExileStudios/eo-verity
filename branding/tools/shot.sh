#!/bin/bash
# shot.sh <html> <png> <w> <h> [scale] : headless Chrome screenshot, transparent background; scale 2 makes a
# 2w x 2h @2x image of the same page. The virtual time budget lets a page's web fonts load before the shot.
P=$(mktemp -d)
HTML=$(cygpath -am "$1"); OUT=$(cygpath -aw "$2")
timeout 60 "/c/Program Files/Google/Chrome/Application/chrome.exe" --headless=new --disable-gpu --no-first-run \
  --hide-scrollbars --force-device-scale-factor="${5:-1}" --user-data-dir="$(cygpath -w "$P")" --window-size="$3,$4" \
  --default-background-color=00000000 --virtual-time-budget=15000 --screenshot="$OUT" "file:///$HTML" >/dev/null 2>&1
rm -rf "$P"
