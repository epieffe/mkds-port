// Linux front end (SDL2): a window or the whole display of a handheld, a gamepad or the keyboard and mouse, the sound
// card. The game runs as on Android (its own threads, at the DS's 59.83 frames per second); this side shows its
// frames: the main screen fills the display and the other one is drawn over its lower right corner (L2 swaps them).
#pragma once

#include <SDL.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct Config {
    const char *rom, *save;
    int language;       // 1 English, 2 French, 3 German, 4 Italian, 5 Spanish
    int scale;          // 3D resolution in multiples of the DS's (0: as the display needs)
    int overlay_size;   // the small screen's height, percent of the large one's
    int overlay_border; // pixels of black frame around it
    bool swap;          // start with the touch screen large
    bool fullscreen;
    int window_w, window_h; // the window's size (0: three times the DS's, as far as the display allows)
    bool software;      // draw without OpenGL ES 3 (the DS resolution, slower)
    int deadzone;       // of the sticks, 0..32767
    bool keyboard;      // the keyboard plays (off on handhelds, where some systems turn the pad into key presses)
    char mapping[1024]; // an SDL game controller mapping for a pad SDL does not know
    char joy_buttons[256]; // pads without a mapping: the DS button of each joystick button, "B,A,Y,X,..."
} Config;
extern Config g_cfg;

// input.c: what the player does, for the game (PortInput) and for the front end.
typedef struct FrontInput {
    bool quit;
    bool swap_pressed;    // L2 / Tab: swap the screens (once per press)
    bool toggle_fullscreen;
    bool cursor_visible;  // the right stick's touch cursor, to draw
    float cursor_x, cursor_y; // in DS pixels of the touch screen
} FrontInput;
void input_init(void);
void input_event(const SDL_Event *e);
// Once per displayed frame: touch_rect is where the touch screen is drawn (window pixels x, y, w, h).
void input_update(const int touch_rect[4], float pixel_scale, FrontInput *out);

// audio.c
void audio_start(void);
void audio_stop(void);
