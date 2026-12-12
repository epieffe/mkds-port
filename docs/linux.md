# Linux version (handhelds and PCs)

The same port, for Linux: the game's C code compiled for the device (not an emulator), with an SDL2 front end for the
window, the controls and the sound, and the Android version's OpenGL ES 3 renderer. It targets Linux handhelds with
an AArch64 processor (Knulli on the Anbernic RG40XXH first, and other systems through PortMaster) and x86_64 PCs.
Multiplayer, Nintendo WFC and the Android version's options screen are not part of it.

You need your own ROM of **Mario Kart DS (Europe)**, game code `AMCP` (SHA-1
`ce97d9b43f0d3ca0d48b781983e8a16f6393378f`).

## Screens
The top screen fills the display, and the touch screen is drawn over its lower right corner. On a 640×480 display it
is drawn at exactly the DS size (256×192), so it stays sharp. **L2** (Tab on a keyboard) swaps them: the touch screen
large, the top screen in the corner. `mkds.cfg` sets the small screen's size, its frame, and which one is large at
the start.

## Controls
| DS | Gamepad | Keyboard |
| --- | --- | --- |
| A, B, X, Y | right, bottom, top, left face button (the DS positions) | X, Z, S, A |
| L, R | L1, R1 | Q, W |
| Start, Select | Start, Select | Enter, Right Shift |
| D-pad | D-pad or left stick | arrow keys |
| Swap screens | L2 | Tab |
| Touch screen | the right stick moves a cursor, R2 (or R3) touches | mouse |
| Quit (the game is saved) | Menu/Guide + Start | Esc |
| Fullscreen | | F11, Alt+Enter |

Most of the game's menus also work with the D-pad and A / B. The save file is written every two seconds when the game
has changed it, and when the program quits (also when the system closes it).

## Settings (`mkds.cfg`)
One `name = value` per line, next to the program; the same settings work on the command line as `--name value`.

| Setting | Values |
| --- | --- |
| `language` | `auto` (the system's `LANG`), `en`, `fr`, `de`, `it`, `es` |
| `scale` | 3D resolution in multiples of the DS's (1–4; 0 = as the display needs). 2 on handhelds |
| `overlay_size` | the small screen's height, percent of the large one's (40) |
| `overlay_border` | black frame around it, pixels (1) |
| `swap` | 1: start with the touch screen large |
| `fullscreen`, `window` | fullscreen (1) or a window of `window = 1280x960` |
| `software` | 1: draw without OpenGL ES 3 (used by itself when the driver lacks it) |
| `keyboard` | 0: ignore the keyboard (handhelds, where some systems turn the pad into key presses) |
| `deadzone` | stick dead zone, 0–32767 (8000) |
| `mapping` | an SDL game controller mapping, for a pad SDL does not know |
| `joy_buttons` | for such a pad: the DS button of each joystick button, `B,A,Y,X,L,R,SELECT,START` |

## Knulli (Anbernic RG40XXH and other H700 handhelds)
1. Get `mkds-linux-aarch64.zip` (see [Building](#building)) and unzip it: it holds a `ports` folder.
2. Copy what is inside that `ports` folder (`Mario Kart DS.sh` and the `mkds` folder) into the `ports` folder of the
   games card: `roms/ports/` on the SD card (`/userdata/roms/ports/` on the device). Either take the card out and use
   a card reader, or copy over the network: with Wi-Fi on, the device shares its `share` folder (open
   `\\KNULLI` or `smb://knulli.local` from the PC), or use `scp` / an SFTP client as `root` (password `linux`).
3. Copy your ROM (`.nds`, any name) into `roms/ports/mkds/`.
4. On the device: **Start → Game settings → Update gamelists**. **Ports** now lists **Mario Kart DS**.
5. Start it. The first start takes a few seconds.

When it does not start, `roms/ports/mkds/log.txt` tells why (no ROM, a ROM of another region, a controller without a
mapping, ...).

The same folder works with **PortMaster** on other systems (ROCKNIX, muOS, ArkOS ...): copy it into the system's
`ports` folder in the same way. The launcher takes the device's controller mapping from PortMaster when it is
installed.

The Anbernic RG351P, RG351M and RG351V's built-in controller is recognised by itself: no `mapping` is needed
(`log.txt` says `built-in mapping`). The RG351V has no right stick, so the touch cursor cannot be moved there; the
game's menus work with the D-pad and A / B.

## PCs (x86_64)
The program needs SDL2 and OpenGL ES 3 (Mesa), which almost every desktop has:
`sudo apt install libsdl2-2.0-0 libgles2` on Debian and Ubuntu, `sudo dnf install SDL2 mesa-libGLES` on Fedora.
Any x86_64 processor from the last fifteen years works (the game image uses SSE4.2).

```shell
unzip mkds-linux-x86_64.zip -d mkds
cd mkds
./run.sh "/path/to/Mario Kart DS.nds"     # or copy the ROM into this folder and run ./run.sh
```
The save file is written next to the ROM, named after it.

## Building
Docker is the only requirement:
```shell
tools/linux/build.sh            # both; or tools/linux/build.sh aarch64 / x86_64
```
It builds the build environment (`tools/linux/Dockerfile`: Debian 12, so that the programs run with glibc 2.34 and
newer), compiles, and writes `dist/mkds-linux-aarch64/` and `dist/mkds-linux-x86_64/` with their zip files.

How it is put together:
- `port/sdl/`: the front end (`main.c` settings, window and drawing; `input.c`; `audio.c`). CMake builds it as
  `mkds-sdl` with `-DSDL_FRONTEND=ON`.
- As on 64-bit Android, the game is a separate image with 32-bit pointers (`tools/build_guest.py`) loaded below 4 GiB
  in the same process (`port/platform/hostside/bridge.c`). On AArch64 it is built with GCC's ILP32 ABI; on x86_64
  with GCC's x32 ABI (`-mx32`), the same idea.
- `tools/linux/package/`: the launcher, the settings files and the PortMaster metadata copied into the packages.

Testing without a device (`tools/linux/Dockerfile.test`: a virtual X display with Mesa, xdotool and gdb):
```shell
docker build -t mkds-linux-test -f tools/linux/Dockerfile.test tools/linux
docker run --rm -v "$PWD":/src -v /path/to/roms:/roms:ro -v /tmp/out:/out mkds-linux-test \
    /src/tools/linux/test_sdl.sh /src/build/linux-x86_64/mkds-sdl /roms/mkds.nds /out 640x480 8:x 10:shot 11:Tab 12:shot
```
`MKDS_WRAP=qemu-aarch64` runs the AArch64 build there (slowly), `MKDS_GDB=1` runs it under gdb.
