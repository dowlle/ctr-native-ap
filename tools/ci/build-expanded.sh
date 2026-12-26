#!/usr/bin/env bash
# Build, test and check the CTR Expanded client. Same recipe locally and in
# Actions. Never runs the game or fetches disc assets.
# usage: build-expanded.sh linux|windows NEW_WORK_DIRECTORY
set -euo pipefail
cd "$(dirname "$0")/../.."
platform=${1:?usage: build-expanded.sh linux|windows NEW_WORK_DIRECTORY}
work=${2:?missing work directory}
case "$platform" in
  linux) suffix= ;;
  windows) suffix=.exe ;;
  *) echo 'Expected linux or windows' >&2; exit 2 ;;
esac
if [ -n "$(git status --porcelain --untracked-files=normal)" ]; then
  echo 'Build provenance requires a clean checkout, including untracked files.' >&2
  exit 1
fi
mkdir -- "$work"
work=$(cd "$work" && pwd)
# "v0.4.0-alpha1" in the header, "0.4.0-alpha1" for Expanded.
version=$(sed -n 's/^#define CTR_AP_VERSION "v\(.*\)"$/\1/p' ap/ap_version.h)
[ -n "$version" ] || { echo 'No CTR_AP_VERSION in ap/ap_version.h' >&2; exit 1; }

bash expanded/prepare-engine.sh "$work/engine" | tee "$work/engine.txt"
# The reviewed engine tree is recorded in the README. A patch or overlay change
# has to update it on purpose.
tree=$(sed -n 's/^Prepared tree //p' "$work/engine.txt")
grep -qF "$tree" expanded/README.md || { echo "Engine tree $tree is not the one in expanded/README.md" >&2; exit 1; }
bash ap/vendor/fetch-deps.sh

src=$PWD
[ "$platform" = linux ] || { src=$(cygpath -m "$src"); work=$(cygpath -m "$work"); }
# GCC uses the last match, so the most specific folder comes last.
map="-ffile-prefix-map=$src=./native -ffile-prefix-map=$work=. -ffile-prefix-map=$work/engine=./engine"
options=(-DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DCMAKE_POLICY_VERSION_MINIMUM=3.5
  "-DCRASH_TEAM_RACING_EXPANDED_VERSION=$version"
  "-DCMAKE_C_FLAGS=-m32 $map" "-DCMAKE_CXX_FLAGS=-m32 $map"
  -DCTR_EXPANDED_AP=ON "-DCTR_AP_NATIVE_DIR=$src" -DCTR_AP_TEST_DEFAULTS=OFF)
if [ "$platform" = windows ]; then
  options+=(-DOPENSSL_USE_STATIC_LIBS=ON "-DOPENSSL_ROOT_DIR=$(cygpath -m "$MINGW_PREFIX")" "-DZLIB_ROOT=$(cygpath -m "$MINGW_PREFIX")"
    "-DCMAKE_CXX_STANDARD_LIBRARIES=-lkernel32 -luser32 -lgdi32 -lwinspool -lshell32 -lole32 -loleaut32 -luuid -lcomdlg32 -ladvapi32 -lpathcch")
fi
cmake -S "$work/engine" -B "$work/build" -G Ninja "${options[@]}"
# One failed download of the patch decoder should not cost a whole build.
for try in 1 2 3 4 5; do
  cmake --build "$work/build" --target ctr_track_tools && break
  [ "$try" -lt 5 ] || exit 1
  sleep $((try * 15))
done
cmake --build "$work/build" --parallel "${CTR_BUILD_JOBS:-2}" -- -k 0
# The version probe starts the real executable, which needs a display.
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ctest --test-dir "$work/build" \
  -E '^crash_team_racing_expanded_version$' --parallel "${CTR_BUILD_JOBS:-2}" --timeout 120 --output-on-failure

exe=crash_team_racing_expanded$suffix
name=ctr-expanded-ap-$version-$platform-x86-$(git rev-parse --short=12 HEAD)
out=$work/artifacts
mkdir "$out" "$out/$name"
objcopy --only-keep-debug "$work/build/$exe" "$out/$exe.debug"
cmake "-DPLATFORM=$platform" "-DDESTINATION=$out/$name" -P "$work/engine/cmake/PackageResources.cmake"
objcopy --strip-unneeded "$work/build/$exe" "$out/$name/$exe"
(cd "$out" && objcopy "--add-gnu-debuglink=$exe.debug" "$name/$exe")
python3 tools/ci/check-expanded.py "$platform" "$version" "$out/$name/$exe" "$out/$exe.debug" "$src" "$work"
cp "$work/engine.txt" "$out/$name/ENGINE.txt"
# License texts of everything linked into the client.
licenses=$out/LICENSES-AP
mkdir "$licenses"
cp ap/vendor/apclientpp/LICENSE "$licenses/apclientpp.txt"
cp ap/vendor/wswrap/LICENSE "$licenses/wswrap.txt"
cp ap/vendor/asio/LICENSE_1_0.txt "$licenses/asio.txt"
cp ap/vendor/json/LICENSE.MIT "$licenses/json.txt"
cp "$work/engine/externals/tomlc17/LICENSE" "$licenses/tomlc17.txt"
cp tools/apbox-texture/LICENSE-archipelago-icon.txt "$licenses/archipelago-icon.txt"
if [ "$platform" = windows ]; then
  texts=$MINGW_PREFIX/share/licenses
  cp "$texts/openssl/LICENSE" "$licenses/openssl.txt"
  cp "$texts/openssl/LICENSE" "$licenses/apache-2.0.txt"
  cp "$texts/zlib/LICENSE" "$licenses/zlib.txt"
  cp "$texts/gcc/COPYING3" "$licenses/gcc-gpl3.txt"
  cp "$texts/gcc/COPYING.RUNTIME" "$licenses/gcc-runtime-exception.txt"
  cp "$texts/crt/COPYING.MinGW-w64-runtime.txt" "$licenses/mingw-runtime.txt"
  cp "$texts/winpthreads/COPYING" "$licenses/winpthreads.txt"
else
  cp /usr/share/doc/libssl-dev/copyright "$licenses/openssl.txt"
  cp /usr/share/common-licenses/Apache-2.0 "$licenses/apache-2.0.txt"
  cp /usr/share/doc/zlib1g-dev/copyright "$licenses/zlib.txt"
fi
(cd "$out" && python3 -c '
import hashlib, sys
from pathlib import Path
for f in sorted(p for p in Path(".").rglob("*") if p.is_file()):
    print(hashlib.sha256(f.read_bytes()).hexdigest() + "  " + f.as_posix())' >"$work/SHA256SUMS" && cp "$work/SHA256SUMS" .)
