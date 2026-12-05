#!/bin/bash
# Runs the x86_64 mkds-sdl on a virtual display, presses keys and takes screenshots (inside mkds-linux-test, see
# Dockerfile.test). Usage: test_sdl.sh <mkds-sdl> <rom> <out dir> <WxH> "<seconds>:<key|shot|swap>" ...
# Keys are X key names for xdotool (x = A, z = B, Return = Start, Tab = swap screens); "shot" saves a screenshot.
set -e
exe=$1 rom=$2 out=$3 size=$4
shift 4
mkdir -p "$out"
Xvfb :99 -screen 0 "1280x1024x24" >/dev/null 2>&1 &
xvfb=$!
sleep 1
export DISPLAY=:99 SDL_AUDIODRIVER=dummy
# MKDS_GDB=1: under gdb, which writes a backtrace into the log when the game crashes.
# MKDS_WRAP="qemu-aarch64": run an AArch64 build through that.
wrap=($MKDS_WRAP)
[ -n "$MKDS_GDB" ] && wrap=(gdb -q -batch -ex "handle SIGPIPE nostop" -ex run -ex "thread apply all bt 12" -ex "info registers" --args)
"${wrap[@]}" "$exe" "$rom" --window "$size" --save "$out/test.sav" >"$out/log.txt" 2>&1 &
game=$!
start=$(date +%s.%N)
n=0
for step in "$@"; do
    at=${step%%:*} what=${step#*:}
    now=$(date +%s.%N)
    wait_s=$(awk "BEGIN { w = $start + $at - $now; print (w > 0 ? w : 0) }")
    sleep "$wait_s"
    kill -0 $game 2>/dev/null || { echo "the game ended at ${at}s"; break; }
    if [ "$what" = shot ]; then
        n=$((n + 1))
        import -window "$(xdotool search --name 'Mario Kart DS' | head -1)" "$out/shot_$(printf %02d $n)_${at}s.png"
    elif [[ "$what" == click:* ]]; then
        xy=${what#click:}
        xdotool mousemove --window "$(xdotool search --name 'Mario Kart DS' | head -1)" ${xy%,*} ${xy#*,} click 1
    else
        xdotool keydown "$what"; sleep 0.12; xdotool keyup "$what"
    fi
done
kill $game 2>/dev/null || true
sleep 1
kill $xvfb 2>/dev/null || true
