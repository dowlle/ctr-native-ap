#!/usr/bin/env bash
# Materialize the exact Expanded sources in a new directory. No repository push.
set -euo pipefail

src=$(cd "$(dirname "$0")" && pwd)
upstream=https://github.com/thecodingbob/ctr-expanded.git
pin=8f66c98ea8dded0dfb82c6d3064255315c7ce840
if [[ $# != 1 ]]; then
    echo "Usage: bash expanded/prepare-engine.sh NEW_DIRECTORY" >&2
    exit 2
fi
# Never apply the overlay to a developer's existing working tree.
mkdir -- "$1"
cd -- "$1"
git init -q
git config core.autocrlf false
git fetch --depth=1 --no-tags "$upstream" "$pin"
git checkout -q --detach "$pin"
git apply --index --whitespace=error-all "$src"/patches/*.patch
cp -R "$src/overlay/." .
git add -- cmake game include platform tests
tree=$(git write-tree)
printf 'Expanded base %s\nPrepared tree %s\n' "$pin" "$tree"
