#!/bin/bash
# Builds the Linux versions in Docker (nothing else to install) and packages them in dist/:
#   dist/mkds-linux-aarch64/   handhelds (Knulli, PortMaster): copy its ports/ folder onto the SD card
#   dist/mkds-linux-x86_64/    PCs: run.sh
# Usage: tools/linux/build.sh [aarch64|x86_64|all]   (default all)
set -euo pipefail
repo=$(cd "$(dirname "$0")/../.." && pwd)
targets=${1:-all}
[ "$targets" = all ] && targets="aarch64 x86_64"

docker build -q -t mkds-linux-build "$repo/tools/linux" >/dev/null
run() {
    docker run --rm -u "$(id -u):$(id -g)" -v "$repo":/src -w /src mkds-linux-build bash -c "$1"
}

for arch in $targets; do
    case $arch in
        aarch64) toolchain="-DCMAKE_TOOLCHAIN_FILE=/src/tools/linux/aarch64.cmake" strip=aarch64-linux-gnu-strip ;;
        x86_64) toolchain="" strip=strip ;;
        *) echo "unknown target $arch (aarch64, x86_64 or all)" >&2; exit 1 ;;
    esac
    echo "== $arch"
    run "cmake -S port -B build/linux-$arch -G Ninja -DCMAKE_BUILD_TYPE=Release -DSDL_FRONTEND=ON $toolchain >/dev/null &&
         ninja -C build/linux-$arch mkds-sdl"
    out="$repo/dist/mkds-linux-$arch"
    rm -rf "$out"
    pkg="$repo/tools/linux/package"
    if [ "$arch" = aarch64 ]; then
        game="$out/ports/mkds"
        mkdir -p "$game"
        cp "$pkg/Mario Kart DS.sh" "$out/ports/"
        cp "$pkg/mkds-handheld.cfg" "$game/mkds.cfg"
        cp "$pkg/port.json" "$pkg/gameinfo.xml" "$game/"
    else
        game="$out"
        mkdir -p "$game"
        cp "$pkg/run.sh" "$game/"
        cp "$pkg/mkds-pc.cfg" "$game/mkds.cfg"
    fi
    cp "$pkg/README.txt" "$game/"
    cp "$repo/decomp/LICENSE" "$game/LICENSE"
    run "$strip -o /src/${game#"$repo"/}/mkds-sdl.$arch build/linux-$arch/mkds-sdl"
    (cd "$repo/dist" && rm -f "mkds-linux-$arch.zip" && python3 -c "
import os, sys, zipfile
root = sys.argv[1]
with zipfile.ZipFile(root + '.zip', 'w', zipfile.ZIP_DEFLATED) as z:
    for d, _, files in os.walk(root):
        for f in files:
            p = os.path.join(d, f)
            i = zipfile.ZipInfo.from_file(p, os.path.relpath(p, root))
            i.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(i, open(p, 'rb').read())  # keeps the executable bits
" "mkds-linux-$arch")
    echo "   $out (and dist/mkds-linux-$arch.zip)"
done
