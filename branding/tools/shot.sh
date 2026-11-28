#!/bin/bash
# shot.sh <html> <png> <w> <h> : headless Chrome screenshot, transparent background
P=$(mktemp -d)
HTML=$(cygpath -am "$1"); OUT=$(cygpath -aw "$2")
timeout 60 "/c/Program Files/Google/Chrome/Application/chrome.exe" --headless=new --disable-gpu --no-first-run \
  --hide-scrollbars --force-device-scale-factor=1 --user-data-dir="$(cygpath -w "$P")" --window-size="$3,$4" \
  --default-background-color=00000000 --screenshot="$OUT" "file:///$HTML" >/dev/null 2>&1
rm -rf "$P"
