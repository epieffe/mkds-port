#!/bin/bash
# Mario Kart DS (native port) for Linux handhelds: Knulli, and other systems with PortMaster.
# The game's files are in the mkds folder next to this script; put your Mario Kart DS (Europe) ROM there.

# PortMaster, when it is installed, knows the device's controller (SDL_GAMECONTROLLERCONFIG) and the system's ways.
XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}
for dir in /opt/system/Tools/PortMaster /opt/tools/PortMaster "$XDG_DATA_HOME/PortMaster" /userdata/roms/ports/PortMaster /roms/ports/PortMaster; do
    if [ -f "$dir/control.txt" ]; then
        controlfolder=$dir
        break
    fi
done
if [ -n "$controlfolder" ]; then
    # shellcheck disable=SC1091
    source "$controlfolder/control.txt"
    [ -f "$controlfolder/mod_${CFW_NAME}.txt" ] && source "$controlfolder/mod_${CFW_NAME}.txt"
    get_controls
    [ -n "$sdl_controllerconfig" ] && export SDL_GAMECONTROLLERCONFIG="$sdl_controllerconfig"
fi

GAMEDIR="$(cd "$(dirname "$0")/mkds" && pwd)"
cd "$GAMEDIR" || exit 1
exec > "$GAMEDIR/log.txt" 2>&1
echo "Mario Kart DS on $(uname -m), $(date)"

rom=""
for f in "$GAMEDIR"/*.nds "$GAMEDIR"/*.NDS; do
    [ -f "$f" ] && { rom=$f; break; }
done
if [ -z "$rom" ]; then
    echo "ERROR: no ROM. Copy your Mario Kart DS (Europe) .nds file into $GAMEDIR"
    exit 1
fi

bin="$GAMEDIR/mkds-sdl.$(uname -m)"
if [ ! -f "$bin" ]; then
    echo "ERROR: there is no $(basename "$bin") for this device's processor ($(uname -m))"
    exit 1
fi
chmod +x "$bin" 2>/dev/null

$ESUDO "$bin" "$rom" --config "$GAMEDIR/mkds.cfg"
status=$?
echo "exit status $status"

# PortMaster's cleanup (restores what it changed for the port), when it is there.
if [ -n "$controlfolder" ] && type pm_finish >/dev/null 2>&1; then
    pm_finish
fi
exit $status
