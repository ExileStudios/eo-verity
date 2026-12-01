#!/bin/bash
# render.sh : PNG renders of the v2 SVGs via headless Chrome (one instance at a time).
# usage: bash tools/render.sh <svg relative to v2> <png relative to v2> <w> <h>  [more quads...]
cd "$(dirname "$0")/.." || exit 1
mkdir -p work
while [ $# -ge 4 ]; do
  SRC=$1; OUT=$2; W=$3; H=$4; shift 4
  PAGE="work/_r_$(basename "$OUT" .png).html"
  {
    printf '<!doctype html><html><head><style>html,body{margin:0;background:transparent;overflow:hidden}'
    printf 'img{display:block}</style></head><body><img src="../%s" width="%s" height="%s"></body></html>' \
      "$SRC" "$W" "$H"
  } > "$PAGE"
  bash tools/shot.sh "$PAGE" "$OUT" "$W" "$H"
  rm -f "$PAGE"
  [ -f "$OUT" ] || echo "FAILED $OUT"
done
