// Linux front end (SDL2), for handhelds (Knulli, PortMaster) and PCs.
//
// Usage: mkds-sdl [rom.nds] [--config FILE] [--save FILE] [--language auto|en|fr|de|it|es] [--scale N]
//                 [--overlay-size PERCENT] [--overlay-border PIXELS] [--swap] [--fullscreen | --windowed] [--software]
//                 [--window WxH]
// Settings come from mkds.cfg next to the program (or --config), then from the command line.
#include "front.h"
#include "frame.h"
#include "gpu2d.h"
#include "guest_if.h"
#include "port.h"
#include "present.h"

#include <GLES3/gl3.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

Config g_cfg = {
    .language = 0, // auto
    .scale = 0,
    .overlay_size = 40,
    .overlay_border = 1,
    .deadzone = 8000,
    .keyboard = true,
};

static volatile sig_atomic_t s_signal_quit;
static void on_signal(int sig) {
    (void) sig;
    s_signal_quit = 1;
}

// ------------------------------------------------------------------------------------------------ settings
static int language_of(const char *v) {
    static const char *codes[] = {"en", "fr", "de", "it", "es"};
    if (!v || !*v) return 0;
    for (int i = 0; i < 5; i++) {
        if (!SDL_strncasecmp(v, codes[i], 2)) return i + 1;
    }
    return 0; // auto (or unknown: the system's)
}

static char s_rom_buf[1024], s_save_buf[1024];

static void set_option(const char *key, const char *value) {
    if (!strcmp(key, "rom")) SDL_strlcpy(s_rom_buf, value, sizeof(s_rom_buf)), g_cfg.rom = s_rom_buf;
    else if (!strcmp(key, "save")) SDL_strlcpy(s_save_buf, value, sizeof(s_save_buf)), g_cfg.save = s_save_buf;
    else if (!strcmp(key, "language")) g_cfg.language = language_of(value);
    else if (!strcmp(key, "scale")) g_cfg.scale = atoi(value);
    else if (!strcmp(key, "overlay_size")) g_cfg.overlay_size = atoi(value);
    else if (!strcmp(key, "overlay_border")) g_cfg.overlay_border = atoi(value);
    else if (!strcmp(key, "swap")) g_cfg.swap = atoi(value) != 0;
    else if (!strcmp(key, "fullscreen")) g_cfg.fullscreen = atoi(value) != 0;
    else if (!strcmp(key, "software")) g_cfg.software = atoi(value) != 0;
    else if (!strcmp(key, "deadzone")) g_cfg.deadzone = atoi(value);
    else if (!strcmp(key, "keyboard")) g_cfg.keyboard = atoi(value) != 0;
    else if (!strcmp(key, "window")) sscanf(value, "%dx%d", &g_cfg.window_w, &g_cfg.window_h);
    else if (!strcmp(key, "mapping")) SDL_strlcpy(g_cfg.mapping, value, sizeof(g_cfg.mapping));
    else if (!strcmp(key, "joy_buttons")) SDL_strlcpy(g_cfg.joy_buttons, value, sizeof(g_cfg.joy_buttons));
    else port_log("config: unknown setting %s", key);
}

static void load_config(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return;
    port_log("config: %s", path);
    char line[1200];
    while (fgets(line, sizeof(line), f)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == ';' || *p == '\n' || !*p) continue;
        char *eq = strchr(p, '=');
        if (!eq) continue;
        *eq = 0;
        char *key = p, *value = eq + 1;
        for (char *e = eq - 1; e >= key && (*e == ' ' || *e == '\t'); e--) *e = 0;
        while (*value == ' ' || *value == '\t') value++;
        size_t n = strlen(value);
        while (n && (value[n - 1] == '\n' || value[n - 1] == '\r' || value[n - 1] == ' ')) value[--n] = 0;
        set_option(key, value);
    }
    fclose(f);
}

static void parse_args(int argc, char **argv) {
    const char *config = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--config") && i + 1 < argc) config = argv[++i];
    }
    if (config) {
        load_config(config);
    } else {
        char *base = SDL_GetBasePath(); // the program's folder
        char path[1100];
        snprintf(path, sizeof(path), "%smkds.cfg", base ? base : "./");
        SDL_free(base);
        load_config(path);
    }
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--config")) i++;
        else if (!strcmp(a, "--fullscreen")) g_cfg.fullscreen = true;
        else if (!strcmp(a, "--windowed")) g_cfg.fullscreen = false;
        else if (!strcmp(a, "--swap")) g_cfg.swap = true;
        else if (!strcmp(a, "--software")) g_cfg.software = true;
        else if (!strncmp(a, "--", 2) && i + 1 < argc) {
            char key[64];
            SDL_strlcpy(key, a + 2, sizeof(key));
            for (char *c = key; *c; c++) if (*c == '-') *c = '_';
            set_option(key, argv[++i]);
        } else if (a[0] != '-') {
            SDL_strlcpy(s_rom_buf, a, sizeof(s_rom_buf));
            g_cfg.rom = s_rom_buf;
        }
    }
    if (!g_cfg.language) {
        // The system's language (LANG=it_IT.UTF-8 ...), English otherwise.
        const char *lang = getenv("LC_ALL");
        if (!lang || !*lang) lang = getenv("LC_MESSAGES");
        if (!lang || !*lang) lang = getenv("LANG");
        g_cfg.language = language_of(lang);
        if (!g_cfg.language) g_cfg.language = 1;
    }
    if (g_cfg.overlay_size < 10) g_cfg.overlay_size = 10;
    if (g_cfg.overlay_size > 100) g_cfg.overlay_size = 100;
    if (g_cfg.scale < 0) g_cfg.scale = 0;
    if (g_cfg.scale > 8) g_cfg.scale = 8;
}

// The European game (AMCP) is the one the port is made from: its code and data must match.
static bool check_rom(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        port_log("ERROR: cannot open the ROM %s", path);
        return false;
    }
    char code[5] = {0};
    bool ok = fseek(f, 12, SEEK_SET) == 0 && fread(code, 1, 4, f) == 4;
    fclose(f);
    if (!ok || memcmp(code, "AMCP", 4) != 0) {
        port_log("ERROR: %s is not Mario Kart DS (Europe), game code AMCP (it is \"%s\"): only the European version "
                 "works with this port", path, code);
        return false;
    }
    return true;
}

// ------------------------------------------------------------------------------------------------ layout
typedef struct Layout {
    int main[4], overlay[4]; // x, y, w, h (y down)
} Layout;

static Layout layout_for(int w, int h) {
    Layout l;
    // The main screen: as large as fits, 4:3, centred; the other one in its lower right corner.
    int mw = w, mh = w * 3 / 4;
    if (mh > h) {
        mh = h;
        mw = h * 4 / 3;
    }
    l.main[0] = (w - mw) / 2;
    l.main[1] = (h - mh) / 2;
    l.main[2] = mw;
    l.main[3] = mh;
    int oh = mh * g_cfg.overlay_size / 100, ow = oh * 4 / 3;
    l.overlay[0] = l.main[0] + mw - ow;
    l.overlay[1] = l.main[1] + mh - oh;
    l.overlay[2] = ow;
    l.overlay[3] = oh;
    return l;
}

// ------------------------------------------------------------------------------------------------ software drawing
// Without OpenGL ES 3: the screens drawn on the CPU at the DS resolution (soft3d for the 3D) and shown with SDL's 2D
// renderer.
static SDL_Renderer *s_renderer;
static SDL_Texture *s_soft_tex[2];

static void soft_frame(const FrameSnapshot *f) {
    static uint32_t screens[2][GPU2D_MAX_W * 192], layer3d[256 * 192];
    soft3d_render(&f->frame3d, f, layer3d);
    gpu2d_render(f, layer3d, screens[0], screens[1], 0);
    for (int i = 0; i < 2; i++) SDL_UpdateTexture(s_soft_tex[i], NULL, screens[i], 256 * 4);
}

static void soft_draw(const Layout *l, bool swapped) {
    SDL_SetRenderDrawColor(s_renderer, 0, 0, 0, 255);
    SDL_RenderClear(s_renderer);
    SDL_Rect big = {l->main[0], l->main[1], l->main[2], l->main[3]};
    SDL_Rect small = {l->overlay[0], l->overlay[1], l->overlay[2], l->overlay[3]};
    int b = g_cfg.overlay_border;
    SDL_Rect frame = {small.x - b, small.y - b, small.w + 2 * b, small.h + 2 * b};
    SDL_RenderCopy(s_renderer, s_soft_tex[swapped ? 1 : 0], NULL, &big);
    SDL_RenderFillRect(s_renderer, &frame);
    SDL_RenderCopy(s_renderer, s_soft_tex[swapped ? 0 : 1], NULL, &small);
}

// ------------------------------------------------------------------------------------------------ cursor
// The right stick's touch cursor: a small cross, white on black, drawn with scissored clears (no shader needed).
static void fill_gl(int x, int y, int w, int h, int surface_h, float c) {
    glScissor(x, surface_h - y - h, w, h);
    glClearColor(c, c, c, 1);
    glClear(GL_COLOR_BUFFER_BIT);
}

static void draw_cursor(const int *r, float cx, float cy, int surface_h) {
    int x = r[0] + (int) (cx * (float) r[2] / 256.0f), y = r[1] + (int) (cy * (float) r[3] / 192.0f);
    int s = r[3] / 24 > 6 ? r[3] / 24 : 6, t = s / 4 > 1 ? s / 4 : 1;
    if (s_renderer) {
        SDL_SetRenderDrawColor(s_renderer, 0, 0, 0, 255);
        SDL_Rect o[2] = {{x - s - 1, y - t / 2 - 1, 2 * s + 2, t + 2}, {x - t / 2 - 1, y - s - 1, t + 2, 2 * s + 2}};
        SDL_RenderFillRects(s_renderer, o, 2);
        SDL_SetRenderDrawColor(s_renderer, 255, 255, 255, 255);
        SDL_Rect i[2] = {{x - s, y - t / 2, 2 * s, t}, {x - t / 2, y - s, t, 2 * s}};
        SDL_RenderFillRects(s_renderer, i, 2);
        return;
    }
    glEnable(GL_SCISSOR_TEST);
    fill_gl(x - s - 1, y - t / 2 - 1, 2 * s + 2, t + 2, surface_h, 0);
    fill_gl(x - t / 2 - 1, y - s - 1, t + 2, 2 * s + 2, surface_h, 0);
    fill_gl(x - s, y - t / 2, 2 * s, t, surface_h, 1);
    fill_gl(x - t / 2, y - s, t, 2 * s, surface_h, 1);
    glDisable(GL_SCISSOR_TEST);
}

// ------------------------------------------------------------------------------------------------ main
int main(int argc, char **argv) {
    setvbuf(stderr, NULL, _IOLBF, 0);
    // The DS memory map and the game image go to fixed low addresses: reserved before anything else can take them.
    bool memory_ok = port_mem_init() && guest_load();

    parse_args(argc, argv);
    if (!g_cfg.rom) {
        fprintf(stderr, "usage: %s rom.nds [--fullscreen] [--language it] [--scale 2] [--swap] ...\n", argv[0]);
        return 1;
    }
    if (!memory_ok) {
        port_log("ERROR: the game's memory could not be reserved at its addresses (0x02000000-0x08000000)");
        return 1;
    }
    if (!check_rom(g_cfg.rom)) return 1;
    // The save file: next to the ROM, named after it (game.nds: game.sav), unless given.
    if (!g_cfg.save) {
        snprintf(s_save_buf, sizeof(s_save_buf), "%s", g_cfg.rom);
        char *dot = strrchr(s_save_buf, '.'), *slash = strrchr(s_save_buf, '/');
        if (dot && (!slash || dot > slash)) *dot = 0;
        SDL_strlcat(s_save_buf, ".sav", sizeof(s_save_buf));
        g_cfg.save = s_save_buf;
    }

    SDL_SetHint(SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) != 0) {
        port_log("ERROR: SDL: %s", SDL_GetError());
        return 1;
    }
    SDL_DisplayMode mode;
    bool have_mode = SDL_GetDesktopDisplayMode(0, &mode) == 0;
    port_log("video: %s, display %dx%d", SDL_GetCurrentVideoDriver(), have_mode ? mode.w : 0, have_mode ? mode.h : 0);
    // A window of three times the DS size where it fits (PCs); the whole display on handhelds.
    int win_w = 1024, win_h = 768;
    if (have_mode && (win_h > mode.h * 85 / 100 || win_w > mode.w * 85 / 100)) {
        win_h = mode.h * 85 / 100;
        win_w = win_h * 4 / 3;
    }
    if (g_cfg.window_w > 0 && g_cfg.window_h > 0) {
        win_w = g_cfg.window_w;
        win_h = g_cfg.window_h;
    }
    Uint32 flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | (g_cfg.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    SDL_Window *window = NULL;
    SDL_GLContext gl = NULL;
    if (!g_cfg.software) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
        SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
        SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
        window = SDL_CreateWindow("Mario Kart DS", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, win_w, win_h,
                                  flags | SDL_WINDOW_OPENGL);
        if (window) gl = SDL_GL_CreateContext(window);
        if (gl) {
            const char *version = (const char *) glGetString(GL_VERSION);
            port_log("video: %s, %s", (const char *) glGetString(GL_RENDERER), version ? version : "?");
            if (!version || !strstr(version, "OpenGL ES 3")) {
                SDL_GL_DeleteContext(gl);
                gl = NULL;
            }
        }
        if (!gl) {
            port_log("video: no OpenGL ES 3 (%s): drawing in software", SDL_GetError());
            if (window) SDL_DestroyWindow(window);
            window = NULL;
        }
    }
    if (!gl) {
        window = SDL_CreateWindow("Mario Kart DS", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, win_w, win_h, flags);
        if (window) s_renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_PRESENTVSYNC);
        if (!s_renderer) {
            port_log("ERROR: cannot open a window: %s", SDL_GetError());
            return 1;
        }
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
        for (int i = 0; i < 2; i++) {
            s_soft_tex[i] = SDL_CreateTexture(s_renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, 256, 192);
        }
    } else {
        SDL_GL_SetSwapInterval(1);
        present_init();
    }
    SDL_ShowCursor(g_cfg.fullscreen ? SDL_DISABLE : SDL_ENABLE);
    input_init();

    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGHUP, on_signal);

    // The game.
    if (!port_rom_open(g_cfg.rom)) {
        port_log("ERROR: the ROM could not be read");
        return 1;
    }
    port_save_set_path(g_cfg.save);
    port_log("save file: %s", g_cfg.save);
    guest_set_language(g_cfg.language);
    guest_set_vblank_rate(59826);
    guest_start_game();
    audio_start();

    bool swapped = g_cfg.swap, fullscreen = g_cfg.fullscreen;
    uint32_t last_flush = SDL_GetTicks();
    uint64_t last_frame = 0;
    for (;;) {
        uint32_t t0 = SDL_GetTicks();
        SDL_Event e;
        while (SDL_PollEvent(&e)) input_event(&e);
        int w, h, ww, wh;
        if (gl) SDL_GL_GetDrawableSize(window, &w, &h);
        else SDL_GetRendererOutputSize(s_renderer, &w, &h);
        SDL_GetWindowSize(window, &ww, &wh);
        Layout l = layout_for(w, h);
        const int *touch = swapped ? l.main : l.overlay;
        FrontInput in;
        input_update(touch, ww > 0 ? (float) w / (float) ww : 1.0f, &in);
        if (in.quit || s_signal_quit) break;
        if (in.swap_pressed) swapped = !swapped;
        if (in.toggle_fullscreen) {
            fullscreen = !fullscreen;
            SDL_SetWindowFullscreen(window, fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
            SDL_ShowCursor(fullscreen ? SDL_DISABLE : SDL_ENABLE);
        }

        const FrameSnapshot *f = guest_frame_acquire();
        if (f) {
            if (last_frame && f->number > last_frame + 1 && getenv("MKDS_SKIPLOG")) {
                port_log("skipped %llu frames", (unsigned long long) (f->number - last_frame - 1));
            }
            last_frame = f->number;
            if (gl) {
                int scale = g_cfg.scale ? g_cfg.scale : (l.main[3] + 191) / 192;
                if (scale > 4 && !g_cfg.scale) scale = 4;
                if (scale < 1) scale = 1;
                present_update(f, scale);
            } else {
                soft_frame(f);
            }
        }
        if (gl) {
            // present_draw takes the top screen's rectangle, then the bottom one's; the large one is drawn first.
            int rects[8];
            memcpy(rects, swapped ? l.overlay : l.main, sizeof(l.main));
            memcpy(rects + 4, swapped ? l.main : l.overlay, sizeof(l.main));
            present_set_overlay(swapped, g_cfg.overlay_border);
            present_draw(rects, w, h, 1.0f);
            if (in.cursor_visible) draw_cursor(touch, in.cursor_x, in.cursor_y, h);
            SDL_GL_SwapWindow(window);
        } else {
            soft_draw(&l, swapped);
            if (in.cursor_visible) draw_cursor(touch, in.cursor_x, in.cursor_y, h);
            SDL_RenderPresent(s_renderer);
        }
        // Without vertical sync (some drivers ignore it) the loop would spin: at most one picture per 60 Hz frame.
        uint32_t spent = SDL_GetTicks() - t0;
        if (spent < 15) SDL_Delay(15 - spent);
        // The game marks its save as changed when it writes it: written to the file every two seconds.
        if (SDL_GetTicks() - last_flush > 2000) {
            guest_save_flush();
            last_flush = SDL_GetTicks();
        }
    }
    port_log("quitting: saving");
    audio_stop();
    guest_save_flush();
    // The game's threads never end: leave without running the C library's exit handlers under them.
    _exit(0);
}
