// Input: game controllers (SDL's mapping database, PortMaster's through SDL_GAMECONTROLLERCONFIG, or mkds.cfg's),
// plain joysticks SDL has no mapping for (mkds.cfg's joy_buttons), the keyboard and the mouse.
//
// The DS buttons follow the positions of a Nintendo pad, which is how the RG40XXH and most handhelds are labelled:
// right A, bottom B, top X, left Y. L2 swaps the screens. The touch screen is touched with the mouse, or with a
// cursor the right stick moves and R2 presses (most of the game's menus also work with the D-pad and A / B).
#include "front.h"
#include "guest_if.h"
#include "port.h"

#include <math.h>
#include <string.h>

#define MAX_PADS 8
static SDL_GameController *s_pads[MAX_PADS];
static SDL_Joystick *s_joys[MAX_PADS]; // joysticks that are not game controllers
static uint16_t s_joy_map[32];         // their buttons' DS buttons (0: none)

static uint16_t s_keys;    // DS buttons held on the keyboard
static bool s_key_touch;   // the left mouse button
static int s_mouse_x, s_mouse_y;
static bool s_quit, s_swap, s_fullscreen;
static float s_cx = 128, s_cy = 96; // the stick's touch cursor, DS pixels
static uint32_t s_cursor_shown_at;  // when the cursor was last moved (it hides after a while)
static bool s_was_l2;

static uint16_t ds_button(const char *name) {
    static const struct {
        const char *name;
        uint16_t bit;
    } names[] = {{"A", PAD_A},        {"B", PAD_B},      {"X", PAD_X},         {"Y", PAD_Y},        {"L", PAD_L},
                 {"R", PAD_R},        {"START", PAD_START}, {"SELECT", PAD_SELECT}, {"UP", PAD_UP}, {"DOWN", PAD_DOWN},
                 {"LEFT", PAD_LEFT},  {"RIGHT", PAD_RIGHT}};
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (!SDL_strcasecmp(name, names[i].name)) return names[i].bit;
    }
    return 0;
}

void input_init(void) {
    if (g_cfg.mapping[0]) {
        if (SDL_GameControllerAddMapping(g_cfg.mapping) < 0) port_log("input: the mapping in mkds.cfg was not accepted (%s)", SDL_GetError());
    }
    // joy_buttons: "B,A,Y,X" gives joystick button 0 the DS's B, 1 A and so on ("-" for none).
    char list[256];
    SDL_strlcpy(list, g_cfg.joy_buttons, sizeof(list));
    int i = 0;
    for (char *save = NULL, *tok = SDL_strtokr(list, ",", &save); tok && i < 32; tok = SDL_strtokr(NULL, ",", &save)) {
        while (*tok == ' ') tok++;
        s_joy_map[i++] = ds_button(tok);
    }
}

// Built-in controllers that need a mapping SDL may not have. Without one, SDL guesses from the Linux button and axis
// codes, and that guess is wrong for these pads. The entries are matched by USB vendor and product, not by a fixed
// GUID, so they work whatever version number this device's SDL puts in the GUID.
static const struct {
    uint16_t vendor, product;
    const char *mapping; // everything after the GUID
} s_builtin[] = {
    // Anbernic RG351P / RG351M / RG351V: the internal "OSH PB Controller". SDL's own guess puts the stick on the
    // left trigger (screen swap) and the right stick (touch cursor), and mixes up Start, Select, L1/R1 and L2/R2.
    // AmberELEC's mapping with A/B, X/Y and Start/Select swapped: tried on an RG351V, its own had all three reversed.
    {0x1209, 0x3100,
     "OpenSimHardware OSH PB Controller,a:b1,b:b0,x:b3,y:b2,back:b7,start:b6,leftshoulder:b4,rightshoulder:b5,"
     "lefttrigger:b10,righttrigger:b11,leftstick:b8,guide:b9,dpup:h0.1,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,"
     "leftx:a0~,lefty:a1~,rightx:a2,righty:a3"},
};

static void add_builtin_mapping(int index, const char *guid) {
    // A mapping in mkds.cfg is the player's choice and wins. A built-in one replaces SDL's guess and also
    // PortMaster's: some PortMaster versions have this pad's Start and Select the wrong way round.
    if (g_cfg.mapping[0]) return;
    Uint16 vendor = SDL_JoystickGetDeviceVendor(index), product = SDL_JoystickGetDeviceProduct(index);
    for (size_t k = 0; k < sizeof(s_builtin) / sizeof(s_builtin[0]); k++) {
        if (s_builtin[k].vendor != vendor || s_builtin[k].product != product) continue;
        char line[512];
        SDL_snprintf(line, sizeof(line), "%s,%s", guid, s_builtin[k].mapping);
        if (SDL_GameControllerAddMapping(line) < 0) port_log("input: built-in mapping not accepted (%s)", SDL_GetError());
        else port_log("input: built-in mapping for %04x:%04x", vendor, product);
        return;
    }
}

static void open_device(int index) {
    for (int i = 0; i < MAX_PADS; i++) {
        if (s_pads[i] || s_joys[i]) continue;
        char guid[64];
        SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(index), guid, sizeof(guid));
        add_builtin_mapping(index, guid);
        if (SDL_IsGameController(index)) {
            s_pads[i] = SDL_GameControllerOpen(index);
            if (s_pads[i]) port_log("input: controller \"%s\" (%s)", SDL_GameControllerName(s_pads[i]), guid);
        } else {
            s_joys[i] = SDL_JoystickOpen(index);
            if (s_joys[i]) {
                port_log("input: joystick \"%s\" (%s) has no controller mapping: D-pad and left stick work, buttons only "
                         "with joy_buttons or mapping in mkds.cfg (the buttons' numbers are written here when pressed)",
                         SDL_JoystickName(s_joys[i]), guid);
            }
        }
        return;
    }
}

static void close_device(SDL_JoystickID id) {
    for (int i = 0; i < MAX_PADS; i++) {
        if (s_pads[i] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(s_pads[i])) == id) {
            SDL_GameControllerClose(s_pads[i]);
            s_pads[i] = NULL;
        }
        if (s_joys[i] && SDL_JoystickInstanceID(s_joys[i]) == id) {
            SDL_JoystickClose(s_joys[i]);
            s_joys[i] = NULL;
        }
    }
}

static uint16_t key_bit(SDL_Keycode k) {
    switch (k) {
    case SDLK_x: return PAD_A;
    case SDLK_z: return PAD_B;
    case SDLK_s: return PAD_X;
    case SDLK_a: return PAD_Y;
    case SDLK_q: return PAD_L;
    case SDLK_w: return PAD_R;
    case SDLK_RETURN: return PAD_START;
    case SDLK_RSHIFT: case SDLK_BACKSPACE: return PAD_SELECT;
    case SDLK_UP: return PAD_UP;
    case SDLK_DOWN: return PAD_DOWN;
    case SDLK_LEFT: return PAD_LEFT;
    case SDLK_RIGHT: return PAD_RIGHT;
    default: return 0;
    }
}

void input_event(const SDL_Event *e) {
    switch (e->type) {
    case SDL_QUIT: s_quit = true; break;
    case SDL_CONTROLLERDEVICEADDED: break; // also reported as SDL_JOYDEVICEADDED, which opens it
    case SDL_JOYDEVICEADDED: open_device(e->jdevice.which); break;
    case SDL_JOYDEVICEREMOVED: close_device(e->jdevice.which); break;
    case SDL_JOYBUTTONDOWN:
        for (int i = 0; i < MAX_PADS; i++) {
            if (s_joys[i] && SDL_JoystickInstanceID(s_joys[i]) == e->jbutton.which) {
                port_log("input: joystick button %d", e->jbutton.button);
            }
        }
        break;
    case SDL_KEYDOWN:
        if (e->key.repeat || !g_cfg.keyboard) break;
        if (e->key.keysym.sym == SDLK_ESCAPE) s_quit = true;
        else if (e->key.keysym.sym == SDLK_TAB) s_swap = true;
        else if (e->key.keysym.sym == SDLK_F11 ||
                 (e->key.keysym.sym == SDLK_RETURN && (e->key.keysym.mod & KMOD_ALT))) s_fullscreen = true;
        else s_keys |= key_bit(e->key.keysym.sym);
        break;
    case SDL_KEYUP:
        if (g_cfg.keyboard) s_keys &= (uint16_t) ~key_bit(e->key.keysym.sym);
        break;
    case SDL_MOUSEBUTTONDOWN:
        if (e->button.button == SDL_BUTTON_LEFT) s_key_touch = true;
        s_mouse_x = e->button.x;
        s_mouse_y = e->button.y;
        break;
    case SDL_MOUSEBUTTONUP:
        if (e->button.button == SDL_BUTTON_LEFT) s_key_touch = false;
        break;
    case SDL_MOUSEMOTION:
        s_mouse_x = e->motion.x;
        s_mouse_y = e->motion.y;
        break;
    }
}

static float axis(int v) {
    int dz = g_cfg.deadzone;
    if (v > -dz && v < dz) return 0;
    float a = (float) (v > 0 ? v - dz : v + dz) / (32767.0f - (float) dz);
    return a < -1 ? -1 : a > 1 ? 1 : a;
}

void input_update(const int touch_rect[4], float pixel_scale, FrontInput *out) {
    uint16_t buttons = s_keys;
    bool l2 = false, stick_touch = false, guide = false;
    float rx = 0, ry = 0;
    for (int i = 0; i < MAX_PADS; i++) {
        SDL_GameController *c = s_pads[i];
        if (c) {
            static const struct {
                SDL_GameControllerButton b;
                uint16_t bit;
            } map[] = {{SDL_CONTROLLER_BUTTON_B, PAD_A},          {SDL_CONTROLLER_BUTTON_A, PAD_B},
                       {SDL_CONTROLLER_BUTTON_Y, PAD_X},          {SDL_CONTROLLER_BUTTON_X, PAD_Y},
                       {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, PAD_L}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, PAD_R},
                       {SDL_CONTROLLER_BUTTON_START, PAD_START},  {SDL_CONTROLLER_BUTTON_BACK, PAD_SELECT},
                       {SDL_CONTROLLER_BUTTON_DPAD_UP, PAD_UP},   {SDL_CONTROLLER_BUTTON_DPAD_DOWN, PAD_DOWN},
                       {SDL_CONTROLLER_BUTTON_DPAD_LEFT, PAD_LEFT}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, PAD_RIGHT}};
            for (size_t k = 0; k < sizeof(map) / sizeof(map[0]); k++) {
                if (SDL_GameControllerGetButton(c, map[k].b)) buttons |= map[k].bit;
            }
            float lx = axis(SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTX));
            float ly = axis(SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTY));
            if (lx < -0.4f) buttons |= PAD_LEFT;
            if (lx > 0.4f) buttons |= PAD_RIGHT;
            if (ly < -0.4f) buttons |= PAD_UP;
            if (ly > 0.4f) buttons |= PAD_DOWN;
            rx += axis(SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_RIGHTX));
            ry += axis(SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_RIGHTY));
            // Triggers are axes on most pads and buttons on some handhelds' mappings (then 0 or 32767).
            l2 |= SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 16000;
            stick_touch |= SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000 ||
                           SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_RIGHTSTICK);
            guide |= SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_GUIDE);
        }
        SDL_Joystick *j = s_joys[i];
        if (j) {
            int n = SDL_JoystickNumButtons(j);
            for (int b = 0; b < n && b < 32; b++) {
                if (s_joy_map[b] && SDL_JoystickGetButton(j, b)) buttons |= s_joy_map[b];
            }
            if (SDL_JoystickNumHats(j) > 0) {
                Uint8 h = SDL_JoystickGetHat(j, 0);
                if (h & SDL_HAT_UP) buttons |= PAD_UP;
                if (h & SDL_HAT_DOWN) buttons |= PAD_DOWN;
                if (h & SDL_HAT_LEFT) buttons |= PAD_LEFT;
                if (h & SDL_HAT_RIGHT) buttons |= PAD_RIGHT;
            }
            if (SDL_JoystickNumAxes(j) >= 2) {
                float lx = axis(SDL_JoystickGetAxis(j, 0)), ly = axis(SDL_JoystickGetAxis(j, 1));
                if (lx < -0.4f) buttons |= PAD_LEFT;
                if (lx > 0.4f) buttons |= PAD_RIGHT;
                if (ly < -0.4f) buttons |= PAD_UP;
                if (ly > 0.4f) buttons |= PAD_DOWN;
            }
        }
    }
    // The menu button with Start quits (the game is saved first).
    if (guide && (buttons & PAD_START)) s_quit = true;
    if (l2 && !s_was_l2) s_swap = true;
    s_was_l2 = l2;

    // The right stick's cursor: speed grows with the tilt (fine moves near the centre).
    uint32_t now = SDL_GetTicks();
    if (rx != 0 || ry != 0) {
        float speed = 4.0f;
        s_cx += rx * fabsf(rx) * speed;
        s_cy += ry * fabsf(ry) * speed;
        s_cx = s_cx < 0 ? 0 : s_cx > 255 ? 255 : s_cx;
        s_cy = s_cy < 0 ? 0 : s_cy > 191 ? 191 : s_cy;
        s_cursor_shown_at = now;
    }
    if (stick_touch) s_cursor_shown_at = now;
    bool cursor = s_cursor_shown_at && now - s_cursor_shown_at < 3000;

    PortInput in = {0};
    in.buttons = buttons;
    if (s_key_touch && touch_rect[2] > 0) {
        // The mouse, in window coordinates (pixel_scale: drawable pixels per window coordinate, HiDPI).
        float x = ((float) s_mouse_x * pixel_scale - (float) touch_rect[0]) * 256.0f / (float) touch_rect[2];
        float y = ((float) s_mouse_y * pixel_scale - (float) touch_rect[1]) * 192.0f / (float) touch_rect[3];
        if (x >= 0 && x < 256 && y >= 0 && y < 192) {
            in.touching = true;
            in.touch_x = (uint16_t) x;
            in.touch_y = (uint16_t) y;
        }
    } else if (stick_touch) {
        in.touching = true;
        in.touch_x = (uint16_t) s_cx;
        in.touch_y = (uint16_t) s_cy;
    }

    // The game reads its input from memory it can address (the 64-bit builds' guest is below 4 GiB).
    static PortInput *shared;
    if (!shared) {
        extern void *host_low_alloc(size_t size);
        shared = host_low_alloc(sizeof(*shared));
    }
    *shared = in;
    guest_input_set(shared);

    out->quit = s_quit;
    out->swap_pressed = s_swap;
    out->toggle_fullscreen = s_fullscreen;
    out->cursor_visible = cursor;
    out->cursor_x = s_cx;
    out->cursor_y = s_cy;
    s_swap = s_fullscreen = false;
}
