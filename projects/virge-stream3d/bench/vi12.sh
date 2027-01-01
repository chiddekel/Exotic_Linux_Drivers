#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
base=${1:-be28814fb9a458c6e23d5d963f6d22de2107a29c}
flags=()
if [[ ${I586:-0} == 1 ]]; then flags=(-m32 -march=i586 -mtune=pentium); fi
mkdir -p "$tmp"/{bench,potok,engine}
cp bench/vi12.c bench/vi13.c "$tmp/bench/"
cp potok/*.h "$tmp/potok/"
cp engine/phd.h "$tmp/engine/"
for test in vi12 vi13; do
for kind in old new; do
  for f in engine/phd.c; do
    if [ "$kind" = old ]; then git show "$base:./$f" >"$tmp/$f"; else cp "$f" "$tmp/$f"; fi
  done
  gcc "${flags[@]}" -O2 -std=gnu99 -Wall -Wextra -ffunction-sections -Wl,--gc-sections "$tmp/bench/$test.c" -o "$tmp/$kind"
done
"$tmp/old" compare >"$tmp/reference"
"$tmp/new" compare | cmp "$tmp/reference" -
echo "$test identical outputs. vi12 ns per stable and changing palette, vi13 us per 320x200 and 640x400 background"
for i in {1..3}; do
  for kind in old new; do printf '%s ' "$kind"; "$tmp/$kind"; done
done
done
