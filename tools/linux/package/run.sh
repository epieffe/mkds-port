#!/bin/sh
# Mario Kart DS (native port) for Linux PCs. Usage: ./run.sh [path/to/rom.nds] [options, see README.txt]
# Without a ROM path, the first .nds file in this folder is used.
here=$(cd "$(dirname "$0")" && pwd)
rom=""
case "$1" in
    *.nds|*.NDS) rom=$1; shift ;;
    *) for f in "$here"/*.nds "$here"/*.NDS; do [ -f "$f" ] && { rom=$f; break; }; done ;;
esac
if [ -z "$rom" ]; then
    echo "Usage: $0 path/to/MarioKartDS.nds  (or copy the ROM into $here)" >&2
    exit 1
fi
exec "$here/mkds-sdl.$(uname -m)" "$rom" --config "$here/mkds.cfg" "$@"
