#!/bin/bash
# usage: run_parity.sh <path-to-pypixelcolor/src> <build-dir>
set -u
SRC=$1; BUILD=$2; DIR=$(cd "$(dirname "$0")" && pwd)
python3 "$DIR/ref_dump.py" "$SRC" "$DIR/cases.txt" > /tmp/ref.out 2>/tmp/ref.err
: > /tmp/cpp.out
while IFS= read -r line; do
  [[ -z "$line" || "$line" == \#* ]] && continue
  IFS='|' read -r size cmd rest <<< "$line"
  IFS='|' read -ra params <<< "$rest"
  echo "## $line" >> /tmp/cpp.out
  out=$("$BUILD/pixelcolor_cli" --size "$size" --dump -c "$cmd" "${params[@]}" 2>/dev/null) || { echo "ERR" >> /tmp/cpp.out; continue; }
  echo "$out" | grep -v '^#' >> /tmp/cpp.out
done < "$DIR/cases.txt"
if diff <(sed 's/^ERR.*/ERR/' /tmp/ref.out) /tmp/cpp.out > /tmp/parity.diff; then
  echo "PARITY OK: $(grep -c '^##' /tmp/ref.out) cases identical"
else
  echo "PARITY DIFF:"; head -40 /tmp/parity.diff; exit 1
fi
