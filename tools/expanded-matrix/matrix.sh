#!/bin/bash
# usage: matrix.sh WORLD_CHECKOUT TRANSPORT_ARCHIVE WORK_DIR [SHARDS]
# MATRIX=goals runs the goal combinations on the default YAML instead of every option value.
# MATRIX_ONLY=regex runs only the cases whose name matches.
# PYTHON must have Archipelago's requirements. WORK_DIR/matrix.tsv is the result.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"; native="$(cd "$here/../.." && pwd)"
world="$(realpath "$1")"; archive="$(realpath "$2")"; mkdir -p "$3"; work="$(realpath "$3")"; shards="${4:-6}"
rm -rf "$work/rooms"; mkdir -p "$work/rooms"
export SKIP_REQUIREMENTS_UPDATE=1 PYTHONDONTWRITEBYTECODE=1
c++ -m32 -std=c++17 -O1 -DCTR_AP -DCTR_EXPANDED_AP -I"$native/ap" -I"$native/ap/vendor/json/include" \
    "$here/probe.cpp" "$archive" -lssl -lcrypto -lz -pthread -o "$work/probe" &
jobs=($!)
for ((i = 0; i < shards; i++)); do
    home="$(mktemp -d "$work/home.XXXX")"
    HOME="$home" XDG_DATA_HOME="$home/d" XDG_CONFIG_HOME="$home/c" XDG_CACHE_HOME="$home/k" \
        nice "${PYTHON:-python3}" "$here/generate.py" "$world" "$work/rooms" "$i" "$shards" >"$work/gen$i.log" 2>&1 &
    jobs+=($!)
done
for j in "${jobs[@]}"; do wait "$j"; done
rm -rf "$work"/home.*
find "$work/rooms" -name '*.json' -print0 | sort -z | xargs -0 "$work/probe" >"$work/probe.json"
python3 "$here/report.py" "$work/rooms" "$work/probe.json" "$work/matrix.tsv"
