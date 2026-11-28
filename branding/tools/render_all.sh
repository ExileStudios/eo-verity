#!/bin/bash
# render_all.sh [icons|client|tools|social|frames|overview]... : every PNG/ICO deliverable (default: all)
# One headless Chrome at a time. Needs: verity-branding svg has been run. The windows-tools, linux-tools or
# macos-tools preset builds verity-branding; VERITY_BRANDING names another build of it.
cd "$(dirname "$0")/.." || exit 1
branding() {
  local exe=${VERITY_BRANDING:-}
  if [ -z "$exe" ]; then
    for c in ../build/{windows,linux,macos}-tools/tools/branding/verity-branding{.exe,}; do
      [ -x "$c" ] && exe=$c && break
    done
  fi
  [ -n "$exe" ] || { echo "no verity-branding: build the windows-tools preset or set VERITY_BRANDING" >&2; return 1; }
  "$exe" --root . "$@"
}
want() { [ $# -eq 0 ] && return 0; for a in $ALL; do [ "$a" = "$1" ] && return 0; done; return 1; }
ALL="$*"; [ -z "$ALL" ] && ALL="icons client tools social overview"
# frames: the screenshots to frame live outside the repository; SHOTS names their folder.
SHOTS=${SHOTS:-../../screenshots/latest}
mkdir -p work

if want icons; then
  bash tools/render.sh favicon.svg favicon-32.png 32 32 favicon.svg favicon-16.png 16 16 \
    mark-on-navy.svg icon-512.png 512 512 mark-on-navy.svg icon-192.png 192 192 \
    apple-touch-icon.svg apple-touch-icon-180.png 180 180 icon-maskable.svg icon-maskable-512.png 512 512
fi

# The client's Windows icon: the main navy tile with no badge (brand.md, "Product icon family"), the simplified
# favicon mark up to 32 px.
if want client; then
  d=icons/verity-client; t=verity-client
  mkdir -p $d
  bash tools/render.sh favicon.svg $d/$t-16.png 16 16 favicon.svg $d/$t-24.png 24 24 favicon.svg $d/$t-32.png 32 32 \
    mark-on-navy.svg $d/$t-48.png 48 48 mark-on-navy.svg $d/$t-256.png 256 256
  branding ico $d/$t.ico $d/$t-16.png $d/$t-24.png $d/$t-32.png $d/$t-48.png $d/$t-256.png
fi

if want tools; then
  for t in verity-server verity-dbtool verity-worldtool verity-assets; do
    d=icons/$t
    bash tools/render.sh $d/$t-16.svg $d/$t-16.png 16 16 $d/$t-16.svg $d/$t-24.png 24 24 \
      $d/$t-32.svg $d/$t-32.png 32 32 $d/$t.svg $d/$t-48.png 48 48 $d/$t.svg $d/$t-256.png 256 256
    branding ico $d/$t.ico $d/$t-16.png $d/$t-24.png $d/$t-32.png $d/$t-48.png $d/$t-256.png
  done
fi

if want social; then
  bash tools/shot.sh tools/social.html social-1280x640.png 1280 640
fi

if want frames; then
  mkdir -p release
  set -- "1-desktop-0.0.28-town.png|0.0.28 client &middot; in the browser" \
         "5b-terminal-verity-server-status.png|verity-server &middot; status"
  for spec in "$@"; do
    src=${spec%%|*}; cap=${spec#*|}
    read -r W H < <(branding frame "$SHOTS/$src" x "$cap")
    bash tools/shot.sh work/_frame.html "release/framed-$src" "$W" "$H"
    rm -f work/_frame.html
  done
fi

if want overview; then
  bash tools/shot.sh overview.html overview.png 1200 1000
fi
rm -rf work
echo done
