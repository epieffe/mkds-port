Mario Kart DS - native Linux port
=================================

The game's C code (from the mkds decompilation) compiled for this computer: not an emulator. No game data is
included: you need your own Mario Kart DS ROM, the EUROPEAN version (game code AMCP,
SHA-1 ce97d9b43f0d3ca0d48b781983e8a16f6393378f).

Screens
  The top screen fills the display; the touch screen is drawn over its lower right corner.
  L2 (Tab on a keyboard) swaps them: the touch screen large, the top screen in the corner.

Controls          Gamepad                      Keyboard
  A / B / X / Y   right / bottom / top / left  X / Z / S / A
                  (positions as on the DS)
  L / R           L1 / R1                      Q / W
  Start / Select  Start / Select               Enter / Right Shift
  D-pad           D-pad or left stick          arrow keys
  Swap screens    L2                           Tab
  Touch screen    right stick moves a cursor,  mouse (left button)
                  R2 (or R3) touches
  Quit (saves)    Menu/Guide + Start           Esc
  Fullscreen                                   F11 or Alt+Enter

Most menus also work with the D-pad and A / B.
The Anbernic RG351P / RG351M / RG351V controller is recognised by itself.

Files
  mkds.cfg   settings (language, 3D resolution, size of the small screen...), explained inside
  *.sav      your save file, next to the ROM and named after it
  log.txt    (handhelds) what the last run printed: send it along when something goes wrong

This is an unofficial fan project, not affiliated with or endorsed by Nintendo. Mario Kart DS and Nintendo DS are
trademarks of Nintendo. Only use it with a game you own. The port's code: MIT License (see LICENSE).
