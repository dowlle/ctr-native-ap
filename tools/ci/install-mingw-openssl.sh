#!/usr/bin/env bash
# MSYS2 no longer lists a 32-bit OpenSSL package, but still hosts the last one.
# Install that exact file. -dd skips its ca-certificates dependency, which was
# removed as well and is not needed to link the static libraries.
set -euo pipefail
file=mingw-w64-i686-openssl-4.1.1-3-any.pkg.tar.zst
want=52c443011764eef50be0b96696ce4d7a7377366807dbff3e91dda73f6e5679ac
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
curl -fsSL --retry 3 -o "$work/$file" "https://repo.msys2.org/mingw/mingw32/$file"
echo "$want  $work/$file" | sha256sum -c -
pacman -U --noconfirm -dd "$work/$file"
