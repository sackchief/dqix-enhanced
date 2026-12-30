/* SDL2 frontend: a window with both screens, keyboard / mouse / gamepad
 * input, audio output and pacing to the DS frame rate (~59.83 fps).
 *
 * Keys (DS button <- keyboard):
 *   D-pad <- arrow keys     A <- X      B <- Z      X <- S      Y <- A
 *   L <- Q                  R <- W      START <- Enter         SELECT <- Right Shift / Backspace
 *   touch screen <- left mouse button on the bottom screen
 *   Tab = fast forward (on/off) F11 or Alt+Enter = fullscreen (mouse at the top edge shows the menu bar)
 *   F2 = layout: stacked, side by side, top screen in the corner, widescreen, widescreen dynamic (two windows)
 *   U = single screen (widescreen: hide the small one)   F9 = swap the screens (widescreen: hold to see the other)
 *   K / I / O = widescreen's small screen: corner, size, opacity    Ctrl+R = reset   - / = = volume
 *   Every key and controller button can be changed (controls.c, Game > Controls).
 *   F3 = window size 1x..4x       F4 = 3D resolution 1x..4x (Enhanced)  F5 = Classic / Enhanced
 *   F6 = DS Lite screen filter    F7 = DS Lite console around the screens   P = pause
 *   F8 = actual size (the screens as big as a real DS Lite's)
 *   F12 = screenshot (screenshots/dqix-<date-time>.png: the window as shown)
 *   F10 = bug report (reports/<date-time>/: screenshot, inputs, saves, log)
 *   Esc = leave fullscreen, or quit (it asks first; confirm_quit in settings.ini)
 * On Windows every setting is also in the menu bar (menu_win32 below).
 * A game controller works too (Nintendo layout by position: right face button = A). */
#define SDL_MAIN_HANDLED
#include "SDL.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#include <time.h>
#include <stdarg.h>
#include <sys/stat.h>                                       /* mkdir, stat (the in-game file list) */
#ifdef _WIN32
#include <direct.h>                                         /* _mkdir */
#endif
#include "nds.h"
#include "relay.h"
#include "chat.h"
#include "saveslots.h"
#include "snapshot.h"
#include "mod_ui.h"
#include "research.h"
#include "frontend.h"
#include "gl_render.h"
#include "discord.h"
#include "music.h"
#include "transmog.h"
#include "recreate.h"
#include "rceditor.h"
#include "modstore.h"
#include "enemy_info.h"
#include "battle_log.h"
#include "cheats.h"
#define DISCORD_INVITE "https://discord.gg/CczgRv36NK"                   /* the players' Discord server (Help > Join the Discord) */
#include "text_hd.h"
#include "menu.h"
#include "version.h"
#include "session.h"
#include "air.h"
#include "update.h"
#include "text.h"
#include "controls.h"
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>                                          /* ShellExecuteA */
#else
#include <unistd.h>
#include <pthread.h>
#include <limits.h>                                         /* PATH_MAX (file_url) */
#include <ctype.h>
#endif

#define DS_FPS 59.8261

static SDL_Window* g_win;
static SDL_Renderer* g_ren;
static SDL_Texture* g_tex;
static SDL_AudioDeviceID g_audio;
static SDL_GameController* g_pad;
static int g_side_by_side, g_corner, g_scale = 2, g_fullscreen;   /* g_corner: the top screen small, beside the bottom one */
static int g_fs_exclusive;                                     /* settings.ini fullscreen_exclusive: the old fullscreen (Windows; #81) */
static int g_wide;                                                /* widescreen: the 3D screen wider than the DS's, the other small in its corner */
static float g_wide_mix = 1.0f;                                   /* widescreen: 1 = the field wide, 0 = beside the small screen (2D under its corner) */
static int g_small_blank;                                         /* widescreen: the small screen shows nothing (all black): not drawn */
static int g_swap;                                                /* the screens trade places (F9) */
static int g_two;                                                 /* two windows, one screen in each (two monitors) */
static SDL_Window* g_win2;                                        /* ...the second one (the top screen, or the bottom one when swapped) */
static int g_win2_full, g_win2_rect[4];                           /* ...fullscreen; where it was as a window (w = 0: not yet) */
static int g_wide_pop;                                            /* widescreen: the small screen in its own window (the field alone) */
static int g_smooth = 0;                                          /* Enhanced: smooth (filtered) textures */
static int g_discord = 1;                                         /* Modern > Show on Discord what I'm playing (discord.c) */
static int g_tex_pack = 1, g_tex_up = 0, g_tex_dump = 0;           /* Mods (gl_render.c) */
static int g_lcd_test;                                  /* Screen > Test pattern (not kept: 0 at each start) */
static int g_mus_pack = 1, g_mus_names = 0, g_mus_vol = 70;      /* Mods: music packs (music.c) */
static char g_mus_in_use[48];                                     /* the downloaded pack played (music/packs/<it>), "" the music folder */
static int g_transmog = 1;                                        /* Mods: transmog (transmog.c, mods/transmog: the outfits, wearing.ini) */
/* Transmog's files are in a folder of their own, mods/transmog/ next to the game. transmog_folder()
 * makes it and moves transmog_items.txt of earlier versions, next to the game, into it (one that is
 * already there stays). An old transmog.ini stays where it is: transmog.c makes it outfits and renames
 * it transmog_old.ini there. */
#define TM_DIR "mods/transmog"
static void transmog_readme_write(void);
static void outfits_check(void);
static const char* tm_name_for(int id);
static void transmog_converted_message(void);
static void transmog_folder(void) {
#ifdef _WIN32
    _mkdir("mods"); _mkdir(TM_DIR);
#else
    mkdir("mods", 0755); mkdir(TM_DIR, 0755);
#endif
    static const char* const FILES[] = { "transmog_items.txt" };
    for (size_t i = 0; i < sizeof FILES / sizeof FILES[0]; i++) {
        char to[64]; snprintf(to, sizeof to, TM_DIR "/%s", FILES[i]);
        FILE* f = fopen(FILES[i], "r");
        if (!f) continue;
        fclose(f);
        if ((f = fopen(to, "r"))) { fclose(f); continue; }
        rename(FILES[i], to);
    }
}
static int g_enemy_info = 1;                                      /* Mods: enemy info in battles (enemy_info.c, mods/enemy_info/enemy_info.ini) */
static int g_battle_log = 0;                                      /* Mods: battle log (battle_log.c, mods/battle_log/battle_log.ini) */

/* The mods' own files (enemy info, battle log) are in the mods folder next to the game, each mod in a
 * folder of its own: mods/enemy_info/, mods/battle_log/ (mods_folder() makes them). */
#define MODS_DIR "mods"
#define EI_DIR MODS_DIR "/enemy_info"                              /* each mod in a folder of its own */
#define BL_DIR MODS_DIR "/battle_log"
static void make_dir(const char* d) {
#ifdef _WIN32
    _mkdir(d);
#else
    mkdir(d, 0755);
#endif
}
static void mods_folder(void) { make_dir(MODS_DIR); make_dir(EI_DIR); make_dir(BL_DIR); }
static int g_hd_text = 0;                                            /* Enhanced: the game's letters redrawn at full resolution (text_hd.h) */
static int g_res_auto = 0;                                        /* 3D resolution: as sharp as the screen shows it (else g_scale3d; a new install: 4x, v34.2) */
static int g_small_opacity = 50;                                  /* widescreen: how solid the small screen over the field is (O), % */
static int g_wide_dyn;                                            /* widescreen: 0 basic (the corner stays), 1 dynamic (experimental: the game's windows move right) */
static int g_small_corner;                                        /* basic widescreen: 0 top left, 1 top right, 2 bottom right, 3 bottom left */
static int g_small_size = 1;                                      /* ...0 small, 1 medium, 2 large */
static int g_small_hide;                                          /* widescreen: no small screen (left trigger / U) */
static int g_peek;                                                /* widescreen: the other screen big while the swap button is held */
static int g_single;                                              /* one screen only (the bottom one, or the top one swapped) */
static int g_hud = 0;                                             /* widescreen battles: the party's panels and the commands over the 3D (hud_update) */
static int g_hud_n, g_hud_band[8][2];                             /* ...the panels found on the commands screen: first row, end row */
static int g_hud_whole, g_hud_solo_h = 71;                                           /* ...a submenu's windows across them (spells, items): the panels in one piece */
static int g_hud_win[4];                                          /* ...or a window alone there (experience, level up): x, y, w, h (w 0: none) */
static int g_volume = 100, g_mute;                                /* Game > Volume */
static int g_switched_to_dyn;                                     /* v35.1: this start moved an old default setup to Dynamic Widescreen (said once) */
static char g_notice[160]; static uint64_t g_notice_until;        /* a short message in the title bar */
static float g_small_alpha = 1.0f;                                /* ...as shown now (solid while the mouse is on it) */
static uint64_t g_next_frame, g_perf_freq;
static int g_fast;
static uint32_t g_fps_frames; static uint64_t g_fps_t0;
static int g_headless;          /* DQIX_NOWINDOW: run without a window (still uses SDL audio off) */
static int g_hidden;            /* another player's console in a session: no window, no sound, no pacing */
static int g_gl;                /* OpenGL renderer active (else SDL_Renderer + software 3D) */
static SDL_GLContext g_glctx;
static int g_scale3d = 4;                                         /* Enhanced's 3D resolution on a new install (a choice in settings.ini wins) */
extern void (*g_report_capture)(uint32_t out[2][256 * 192]);
extern void (*g_report_perf)(FILE* f);
static void perf_write(FILE* f);
static int g_classic = 1;       /* Classic: the DS's own 3D renderer, exact; Enhanced: 3D on the GPU at 1-4x */
extern int g_comp_gl;
static int g_paused, g_turbo;   /* Game > Pause, Game > Fast forward (latched) */
static int g_ff_hold;           /* fast forward while Tab is held (0: Tab switches it on and off) */

/* How the screens are shown (View and Screen menus). The DS Lite parts need OpenGL. */
static struct {
    int lcd;                     /* DS Lite screen filter */
    int lcd_color, grid, ghost;  /* ... its LCD colours, pixel grid, motion blur */
    int backlight;               /* 1 (low) .. 4 (max) */
    int gap;                     /* the real distance between the screens */
    int shell;                   /* draw the console around the screens */
    int shell_color;             /* index into SHELLS */
    int integer;                 /* whole-number scaling only */
    int actual;                  /* screens as big as a real DS Lite's */
    float monitor_width_mm;      /* settings.ini override for the monitor's width (0 = ask the monitor) */
    int dlc;                     /* switch on the downloadable quests and special guests when the save loads */
} g_opt = { 0, 1, 1, 1, 4, 0, 1, 0, 0, 0, 0, 0 };   /* a new install: no DS Lite screen filter (v35.2; Classic Mode's presets turn it on), the console photo when shown (settings.ini keeps each player's choice) */

/* Actual size: a DS Lite pixel is 0.238 mm (a 3-inch 4:3 screen, 256 pixels
 * across = 60.96 mm). Window pixels per DS pixel on the current monitor. */
#define DSLITE_MM_PER_PIXEL (60.96f / 256.0f)
static float g_actual_sc;        /* 0 = monitor size unknown */
static void update_actual(void) {
    g_actual_sc = 0;
    if (!g_win) return;
    float mm = 0;
    if (g_opt.monitor_width_mm > 0) {
        SDL_DisplayMode dm;
        if (SDL_GetCurrentDisplayMode(SDL_GetWindowDisplayIndex(g_win), &dm) == 0 && dm.w > 0) mm = g_opt.monitor_width_mm / (float)dm.w;
    } else mm = display_mm_per_pixel(g_win);
    if (mm > 0) g_actual_sc = DSLITE_MM_PER_PIXEL / mm;
}

/* DS Lite colours: lid, base, buttons, hinge (sRGB). */
typedef struct { const char* name; const char* key; uint32_t lid, base, btn, hinge; } Shell;
static const Shell SHELLS[] = {
    { "Polar White", "white", 0xECECEA, 0xECECEA, 0xDCDCDA, 0xCFCFCC },
    { "Jet Black", "black", 0x222225, 0x222225, 0x2E2E32, 0x161618 },
    { "Ice Blue", "ice_blue", 0xBCD6E6, 0xBCD6E6, 0xE4EDF2, 0xA6C0D0 },
    { "Coral Pink", "coral_pink", 0xF0B7C1, 0xF0B7C1, 0xF6E1E5, 0xDBA0AB },
    { "Enamel Navy", "navy", 0x24314F, 0x24314F, 0x313E5F, 0x1A2440 },
    { "Crimson / Black", "crimson", 0xB21F2B, 0x222225, 0x2E2E32, 0x161618 },
};
#define N_DRAWN ((int)(sizeof SHELLS / sizeof SHELLS[0]))

/* Console photos: skins/<name>.png with skins/<name>.txt giving where the
 * screens are in the picture ("top x y w h", "bottom x y w h", optional
 * "name ..."). Listed after the drawn colours. */
#define MAX_SKINS 10
typedef struct { char file[200], name[64]; float top[4], bot[4]; int w, h; } Skin;
static Skin g_skins[MAX_SKINS];
static int g_nskins;
static int g_skin_loaded = -1;                 /* which photo is in the GPU */
#define N_SHELLS (N_DRAWN + g_nskins)

static void skin_add(const char* png) {
    if (g_nskins >= MAX_SKINS) return;
    Skin* k = &g_skins[g_nskins];
    memset(k, 0, sizeof *k);
    snprintf(k->file, sizeof k->file, "skins/%s", png);
    char txt[220]; snprintf(txt, sizeof txt, "%s", k->file);
    char* dot = strrchr(txt, '.'); if (!dot) return;
    strcpy(dot, ".txt");
    FILE* f = fopen(txt, "r");
    if (!f) return;
    char line[256]; int got = 0;
    snprintf(k->name, sizeof k->name, "%.*s (photo)", (int)(strrchr(png, '.') - png), png);
    while (fgets(line, sizeof line, f)) {
        float a, b, c, d;
        if (sscanf(line, " top %f %f %f %f", &a, &b, &c, &d) == 4) { k->top[0] = a; k->top[1] = b; k->top[2] = c; k->top[3] = d; got |= 1; }
        else if (sscanf(line, " bottom %f %f %f %f", &a, &b, &c, &d) == 4) { k->bot[0] = a; k->bot[1] = b; k->bot[2] = c; k->bot[3] = d; got |= 2; }
        else if (!strncmp(line, "name ", 5)) { snprintf(k->name, sizeof k->name, "%s", line + 5); k->name[strcspn(k->name, "\r\n")] = 0; }
    }
    fclose(f);
    if (got == 3 && k->top[2] > 0) g_nskins++;
}

#ifdef _WIN32
#include <io.h>
static void skins_scan(void) {
    struct _finddata_t fd; intptr_t h = _findfirst("skins/*.png", &fd);
    if (h == -1) return;
    do skin_add(fd.name); while (_findnext(h, &fd) == 0);
    _findclose(h);
}
#else
#include <dirent.h>
static void skins_scan(void) {
    DIR* d = opendir("skins");
    if (!d) return;
    struct dirent* e;
    while ((e = readdir(d))) { size_t n = strlen(e->d_name); if (n > 4 && !strcmp(e->d_name + n - 4, ".png")) skin_add(e->d_name); }
    closedir(d);
}
#endif

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO_WARNINGS
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO_WARNINGS
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "stb_image_write.h"                                  /* public domain (Sean Barrett): the report's window.png */
#include "menu_ingame.h"
#include "self_exe.h"
#ifdef _WIN32
#define PATH_SEP '\\'
#else
#define PATH_SEP '/'
#endif                                      /* the in-game menu (Esc, the controller's Home) */
#pragma GCC diagnostic pop

/* The photo for the chosen console colour (if it is one), in the GPU. */
static const Skin* current_skin(void) {
    int i = g_opt.shell_color - N_DRAWN;
    if (i < 0 || i >= g_nskins || !g_gl) return NULL;
    if (g_skin_loaded != i) {
        int w, h, n;
        uint8_t* px = stbi_load(g_skins[i].file, &w, &h, &n, 4);
        if (!px) { fprintf(stderr, "can't load %s\n", g_skins[i].file); return NULL; }
        gl_set_skin(px, w, h);
        stbi_image_free(px);
        g_skins[i].w = w; g_skins[i].h = h;
        g_skin_loaded = i;
    }
    return &g_skins[i];
}
static const float BACKLIGHT[5] = { 0, 0.36f, 0.56f, 0.78f, 1.0f };
static const char* BACKLIGHT_NAME[5] = { "", "low", "medium", "high", "max" };

/* Canvas (in DS pixels) for the current layout, and where the screens sit on it.
 * The DS Lite: 0.24 mm per pixel; the lid and base are 133 mm wide; the
 * screens are 90 pixels (21.5 mm) apart. */
/* ---------------------------------------------------------------- scenes with their own widescreen
 * Some scenes are built only for the DS's width (beyond it the set ends: the
 * new game's starry sky, the Observatory): widescreen shows them with black
 * sides. A few use both screens as one picture (the great tree's movie):
 * widescreen shows them stacked while they play. The scene is the map or the
 * movie the game is loading (card.c). Built-in list below; players add their
 * own in widescreen.txt next to the game ("bars map NAME", "stacked movie NAME"),
 * or with Modern > "Widescreen: this place with black sides". */
extern char g_scene_map[32], g_scene_movie[32];
extern uint64_t g_scene_movie_frame;
typedef struct { char what, kind; char name[30]; char night; } SceneRule;   /* night: only while the 3D is mostly dark */   /* what: 'b' bars, 's' stacked; kind: 'm' map, 'v' movie */
static const SceneRule SCENE_RULES[] = {
    { 'b', 'm', "M01M12", 1 },                                    /* the starry sky (a new game's start, the story's turns): while it shows */
    /* (X01M01 had black sides too, taken for the way up to the Observatory; it is the
     * Observatory's own top floor, walked about in: widescreen like everywhere, v34.2) */
    { 0, 0, "", 0 }                                               /* (end) */
};
static SceneRule g_user_rules[128]; static int g_n_user_rules = -1;
static void scene_rules_load(void) {
    g_n_user_rules = 0;
    FILE* f = fopen("widescreen.txt", "r"); if (!f) return;
    char line[200];
    while (fgets(line, sizeof line, f) && g_n_user_rules < 128) {
        char w[16], k[16], n[64];
        if (line[0] == '#' || sscanf(line, "%15s %15s %63s", w, k, n) != 3) continue;
        SceneRule r = { !strcmp(w, "stacked") ? 's' : !strcmp(w, "bars") ? 'b' : !strcmp(w, "wide") ? 'w' : 0, !strcmp(k, "movie") ? 'v' : !strcmp(k, "map") ? 'm' : 0, "" };
        if (!r.what || !r.kind) continue;
        snprintf(r.name, sizeof r.name, "%s", n);
        g_user_rules[g_n_user_rules++] = r;
    }
    fclose(f);
}
static int scene_movie_playing(void) { return g_scene_movie[0] && g_frame - g_scene_movie_frame < 90; }
static int scene_rule(void) {                                     /* 0, 'b' or 's' */
    if (g_n_user_rules < 0) scene_rules_load();
    for (int pass = 0; pass < 2; pass++) {                        /* a playing movie first, then the map */
        const char* name = pass == 0 ? (scene_movie_playing() ? g_scene_movie : NULL) : g_scene_map;
        char kind = pass == 0 ? 'v' : 'm';
        if (!name || !name[0]) continue;
        for (int i = 0; i < g_n_user_rules; i++) if (g_user_rules[i].kind == kind && !strcmp(g_user_rules[i].name, name)) return g_user_rules[i].what == 'w' ? 0 : g_user_rules[i].what;
        for (int i = 0; SCENE_RULES[i].what; i++) if (SCENE_RULES[i].kind == kind && !strcmp(SCENE_RULES[i].name, name)) {
            if (SCENE_RULES[i].night) {                           /* only while its starry sky shows (the prologue's other scenes share the map: widescreen, v34.2) */
                static int sky;                                    /* the sky has its 3D on the top screen; the village's scenes, on the bottom one */
                int sd, w = g_gl ? gl_wide_shown(&sd) : -1;        /* (none shown: as it was) */
                if (w >= 0) sky = w == 0;
                if (!sky) continue;
            }
            return SCENE_RULES[i].what;
        }
        /* A movie (the game's animated cutscenes) is one picture over both screens:
         * shown stacked, as on the DS, unless widescreen.txt says "wide movie NAME" */
        if (pass == 0) return 's';
    }
    return 0;
}
static int g_scene_stack;                                         /* this frame: show stacked (both screens are one picture) */
static int g_title_on;                                            /* dynamic widescreen, the title screen: stacked, the bottom screen cropped */
static int g_menu_on;                                             /* ...the main menu (before an adventure): stacked, with backdrops/menu.png beside it */
static float g_bd_alpha, g_bd_alpha2[2], g_bd_white, g_bd_white2[2];                    /* ...how much of that art shows (it fades), how white (the game's fades to white), how well it fits */
static int g_bd_w, g_bd_h;                                        /* its size (0: none) */
static int g_bd_n = -1, g_bd_cur = -1;                            /* how many images (one per time of day); the one shown (-1: none) */
static int g_bd_w_of[GL_MAX_BACKDROPS], g_bd_h_of[GL_MAX_BACKDROPS];   /* each image's size */
static int g_cg_cur = -1;                                         /* a screen of its own's art (chargen.png, equip.png), its slot when shown (-1: not) */
static int g_cg_chargen;                                          /* the art shown is character creation's */
static int g_eq_panel, g_eq_screen, g_eq_slot = -1;                           /* Equip: the item's panel on the top screen (equip_panel_update); equip.png's slot */
static int g_big_plain, g_big_top;                                /* dynamic widescreen: the big screen 4:3 at the right (and whether it is the top one) */
static float g_crop[2] = { 0, 192 };                            /* ...to these rows (movie_crop_update) */
static int g_cgui;                                                /* character creation as its own screen (cgui_update): 0 off, 1 steps 1-7, 2 the name, 3 its question, 4 the hero's flight */
static int g_cgui_box[4];                                         /* ...the step's own panel on the bottom screen: x, y, w, h */
static uint64_t g_logo_end = (uint64_t)-1;                        /* when the logos last ended (the title next: movie_crop_update) */
static int g_logo_on;                                             /* the companies' logos at the start: side by side (logo_update) */
static int g_menu_after;                                          /* frames left just after the main menu (movie_crop_update) */
static int g_ui_plain;                                            /* dynamic widescreen: a menu screen of its own: the DS's picture as it is, 4:3 at the right */
static int g_hud_right, g_hud_top;                                            /* the battle panels' right edge on the canvas (0: none) */
static uint64_t g_last_battle;                                    /* the frame the battle panels were last seen */
static void notice(const char* fmt, ...);
static int preset_current(void);
/* (was Modern > "Widescreen: black sides in this place"; off the menus since v34.2, widescreen.txt still read) */
static void scene_toggle_bars(void) {
    if (g_n_user_rules < 0) scene_rules_load();
    if (!g_scene_map[0]) { notice("No place to remember here"); return; }
    int found = -1;
    for (int i = 0; i < g_n_user_rules; i++) if (g_user_rules[i].kind == 'm' && !strcmp(g_user_rules[i].name, g_scene_map)) found = i;
    if (found >= 0) { g_user_rules[found] = g_user_rules[--g_n_user_rules]; notice("Widescreen as usual here (%s)", g_scene_map); }
    else if (g_n_user_rules < 128) {
        SceneRule r = { 'b', 'm', "" }; snprintf(r.name, sizeof r.name, "%s", g_scene_map);
        g_user_rules[g_n_user_rules++] = r; notice("Black sides here from now on (%s)", g_scene_map);
    }
    FILE* f = fopen("widescreen.txt", "w"); if (!f) return;
    fprintf(f, "# Scenes with their own widescreen (Modern > Widescreen: black sides in this place).\n");
    fprintf(f, "# bars map NAME: black sides in that place; stacked movie NAME: both screens stacked while it plays\n# (movies are stacked anyway); wide movie NAME: that movie widescreen instead.\n");
    for (int i = 0; i < g_n_user_rules; i++)
        fprintf(f, "%s %s %s\n", g_user_rules[i].what == 's' ? "stacked" : "bars", g_user_rules[i].kind == 'v' ? "movie" : "map", g_user_rules[i].name);
    fclose(f);
}

/* Is the Alchemimicon (the recipe book, overlay 6) open? Its recipe list is on the
 * bottom screen: shown big instead (DQIX_NO_ALCHEMY_SWAP: tests, not). */
static int g_krak_pot;
static int alchemimicon_open(void) {
    static int off = -1; if (off < 0) off = getenv("DQIX_NO_ALCHEMY_SWAP") != NULL;
    if (off) return 0;
    extern uint64_t overlays_loaded_mask(void); extern int gpu3d_poly_count(void);
    return ((overlays_loaded_mask() >> 6) & 1) && gpu3d_poly_count() == 0 && !g_krak_pot;   /* (not the Krak Pot, which has it too) */
}
/* The Krak Pot loads the Alchemimicon too, but there the description (and the
 * pot) stay big and the list small: it opens straight from the field, Stella's
 * from her own screen. Once a frame (present_gl). */
static void alchemy_track(void) {
    extern uint64_t overlays_loaded_mask(void); extern int gpu3d_poly_count(void);
    extern int g_ui_scene, g_ui_area3d;
    static uint64_t field_seen, loaded; static int was;
    int six = (overlays_loaded_mask() >> 6) & 1;
    if (!six && g_ui_scene >= 576 && g_ui_area3d < 1000) field_seen = g_frame;   /* the field (not a screen of its own) */
    if (six && !was) { loaded = g_frame; g_krak_pot = g_frame - field_seen <= 30; }
    if (six && g_frame - loaded >= 10 && gpu3d_poly_count() > 0) g_krak_pot = 1;   /* (and its pot is 3D) */
    if (!six) g_krak_pot = 0;
    was = six;
}
int mod_alchemy_pot_open(void) { return g_krak_pot; }

/* Widescreen: DS pixels to add left and right of the 3D picture. 16:9 in a
 * window; in fullscreen, as wide as the monitor (up to 2:1 more). */
static int wide_side_target(void) {
    if (!(g_gl && g_wide && !g_side_by_side) || g_scene_stack) return 0;
    int side = 43;                                                /* (192 * 16 / 9 - 256) / 2 */
    if (g_fullscreen && g_win) {
        int w, h; SDL_GetWindowSize(g_win, &w, &h);
        if (h > 0) side = (int)lroundf(((float)w / (float)h * 192.0f - 256.0f) / 2.0f);
    }
    return side < 0 ? 0 : side > 128 ? 128 : side;
}

/* Fullscreen (F11). On Windows, a window exactly the monitor's size that draws with OpenGL is taken
 * over by the graphics driver as exclusive fullscreen: alt-tab is slow, the screen flickers, and HDR
 * is switched off (#81). So it is a borderless window one row taller than the monitor instead (the
 * row is off the screen), which Windows and the driver leave alone. fullscreen_exclusive = 1 in
 * settings.ini: the old way. Elsewhere SDL's own (a borderless window of the desktop's size). */
static void window_fullscreen(SDL_Window* w, int on) {
    if (!w) return;
#ifdef _WIN32
    if (!g_fs_exclusive) {
        if (on) {
            int d = SDL_GetWindowDisplayIndex(w); SDL_Rect r;
            if (d < 0 || SDL_GetDisplayBounds(d, &r) != 0) { SDL_SetWindowFullscreen(w, SDL_WINDOW_FULLSCREEN_DESKTOP); return; }
            SDL_SetWindowFullscreen(w, 0);
            SDL_SetWindowResizable(w, SDL_FALSE);
            SDL_SetWindowBordered(w, SDL_FALSE);
            SDL_SetWindowPosition(w, r.x, r.y);
            SDL_SetWindowSize(w, r.w, r.h + 1);
            SDL_RaiseWindow(w);
        } else {
            SDL_SetWindowFullscreen(w, 0);
            SDL_SetWindowBordered(w, SDL_TRUE);
            SDL_SetWindowResizable(w, SDL_TRUE);
        }
        return;
    }
#endif
    SDL_SetWindowFullscreen(w, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
}

/* second: the layout of the second window (two windows) */
static void canvas_layout_for(GlPresent* v, int ww, int wh, int second) {
    memset(v, 0, sizeof *v);
    int two = g_gl && g_two && !g_side_by_side && !g_single;
    int wide = g_gl && g_wide && !g_side_by_side && !two && !g_scene_stack;
    int single = g_single && !wide;                               /* one screen (in widescreen the left trigger hides the small one instead) */
    int corner = g_gl && g_corner && !g_side_by_side && !wide && !two && !single;
    int shell = g_gl && g_opt.shell && !g_side_by_side && !corner && !wide && !two && !single && !(g_wide && g_scene_stack);   /* (a movie in widescreen: plain stacked, no console) */
    int side = 0, which = -1;
    if (g_gl) which = gl_wide_shown(&side);                       /* how the last picture was composed */
    if (which < 0 && g_menu_after > 0) {                          /* just after the (stacked) main menu: nothing composed wide yet; */
        uint16_t pw; memcpy(&pw, &g_io[0x304], 2);                /* the 3D's screen as it will be (no frame with the other one big) */
        uint32_t d0; memcpy(&d0, &g_io[0], 4);
        if (d0 & 8) which = (pw >> 15) ? 0 : 1;
    }
    int flip = alchemimicon_open();                               /* the Alchemimicon: its recipe list (the bottom screen) big */
    v->topx[0] = v->botx[0] = (float)side; v->topx[1] = v->botx[1] = 256;
    if (wide) {
        /* Modern: the screen with the 3D (the field, or the battle) fills the
         * window, wider than the DS's; the other screen sits small in a corner
         * over it, like a minimap (see-through: O).
         * Basic: in the corner the player picks (K) at the size they pick (I).
         * Dynamic (experimental): the map top left; the field never moves:
         * the game's windows move right instead (gpu3d.c, ui_shift_classify;
         * a screen without 3D sits at the right); in battles the party's
         * panels sit stacked in the bottom left (the battle HUD, always on),
         * cut to their names and HP/MP while the attacks play.
         * Left trigger / U hides the small screen; holding the swap button
         * shows it big in the middle (g_peek). */
        float S = (float)wide_side_target();
        int pop = g_wide_pop;                                     /* the small screen in the second window */
        int dyn = g_wide_dyn && !pop && !g_small_hide && !g_peek;
        float t = 1.0f;                                           /* (the field no longer slides: the game's windows move instead, gl_set_ui_shift) */
        v->cw = 256 + 2 * S; v->ch = 192;
        int topbig = (which == 0) != flip;
        float* big = topbig ? v->top : v->bot, *small = topbig ? v->bot : v->top;
        float* bigx = topbig ? v->topx : v->botx;
        float wx0 = dyn ? 2 * S : S, wtx0 = (float)side, ww = 256;   /* wide: the field (or, without 3D, the DS's picture: dynamic, at the right) */
        if (which >= 0 && !flip && !(dyn && (g_ui_plain || g_menu_after > 0))) { wx0 = S - (float)side; wtx0 = 0; ww = 256 + 2 * (float)side; }   /* (a submenu: 4:3, at the right, black beside it) */
        float cx0 = v->cw - 256, ctx0 = (float)side, cww = 256;   /* corner: the DS's picture at the right */
        big[0] = cx0 + (wx0 - cx0) * t; big[2] = cww + (ww - cww) * t;
        bigx[0] = ctx0 + (wtx0 - ctx0) * t; bigx[1] = big[2];
        big[1] = 0; big[3] = 192;
        /* the DS's picture 4:3 at the right with black beside it (a screen of its own, like character
         * creation): its art beside it when there is some for it (backdrops/chargen.png, chargen_update) */
        g_big_plain = dyn && !(which >= 0 && !flip && !(dyn && (g_ui_plain || g_menu_after > 0))); g_big_top = topbig;
        if (g_gl && g_big_plain && g_cg_cur >= 0 && (g_bd_alpha2[0] > 0 || g_bd_white2[0] > 0)) {
            float k = (float)g_bd_h_of[g_cg_cur] / 192.0f;
            v->bd[2] = (float)g_bd_w_of[g_cg_cur] / k; v->bd[3] = 192; v->bd[0] = big[0] + 256 - v->bd[2]; v->bd[1] = 0;
            v->bd_which = g_cg_cur; v->bd_pix = 48; v->bd_scr[0] = big[0]; v->bd_scr[1] = 0; v->bd_scr[2] = 256; v->bd_scr[3] = 192;
            v->bd_alpha = g_bd_alpha; v->bd_alpha2[0] = v->bd_alpha2[1] = g_bd_alpha2[0];
            v->bd_white = g_bd_white; v->bd_white2[0] = v->bd_white2[1] = g_bd_white2[0];
        }
        if (!g_wide_dyn) {
            static const float SW[3] = { 64, 256.0f / 3, 128 }, SH[3] = { 48, 64, 96 };
            int z = g_small_size < 0 || g_small_size > 2 ? 1 : g_small_size, c = g_small_corner & 3;
            small[2] = SW[z]; small[3] = SH[z];
            small[0] = c == 0 || c == 3 ? 2 : v->cw - small[2] - 2;
            small[1] = c < 2 ? 2 : 192 - small[3] - 2;
        } else if (which == 0 && !dyn) { small[2] = 128; small[3] = 96; small[0] = small[1] = 2; }   /* battles: top left, over the sky */
        else if (which == 0 && g_last_battle && g_frame - g_last_battle < 60 * 10) small[2] = small[3] = 0;   /* dynamic, battles: the panels only, no small screen */
        else { small[0] = 0; small[1] = 2; small[2] = 256.0f / 3; small[3] = 64; }   /* top left; the windows start right of it */
        if (g_small_blank && t > 0.99f) small[2] = small[3] = 0;   /* black (battle intros, fades): leave the field whole */
        v->front = small == v->bot;                               /* the small one in front */
        v->alpha = 1.0f + (g_small_alpha - 1.0f) * t;            /* see-through (O) while it is over the field */
        if (g_small_hide && !pop) small[2] = small[3] = 0;
        if (g_peek && !pop) { small[0] = (v->cw - 256) / 2; small[1] = 0; small[2] = 256; small[3] = 192; v->alpha = 1.0f; }   /* the other screen, whole */
        if (pop) {                                                /* first window: the field alone; second: the small screen, whole */
            v->alpha = 1.0f;
            if (second) { v->cw = 256; v->ch = 192; big[0] = big[1] = big[2] = big[3] = 0; small[0] = small[1] = 0; small[2] = 256; small[3] = 192; }
            else small[0] = small[1] = small[2] = small[3] = 0;
        }
        if (g_gl && dyn && !topbig && g_big_plain && g_eq_screen && !second && !g_peek && !pop && big[0] >= 40) {
            /* Equip as its own screen (equip.png shown, the item's panel on the top screen: equip_panel_update):
             * the panel cut into its parts down the left, beside the hero (the user's layout) */
            small[0] = small[1] = small[2] = small[3] = 0;               /* (no small screen while its art shows: not while the panel fades in or out either) */
            float f = fminf(1.0f, big[0] / 85.3f);                /* (narrower than 16:9: all of it smaller) */
            #define EQ_PIECE(sx, sy, sw, sh, dx, dy, k) do { if (v->npiece < GL_MAX_PIECES) {                 v->piece_mode[v->npiece] = 0; float* q_ = v->piece[v->npiece++];                 q_[4] = 0; q_[5] = (sx); q_[6] = (sy); q_[7] = (sw); q_[8] = (sh);                 q_[0] = (dx) * f; q_[1] = (dy) * f; q_[2] = (sw) * (k) * f; q_[3] = (sh) * (k) * f; q_[9] = 0; } } while (0)
            if (g_eq_panel) {
                EQ_PIECE(16, 8, 128, 16, 4, 3, 0.86f);            /* the icon and the name */
                EQ_PIECE(178, 10, 71, 14, 4, 23, 0.86f);          /* Rarity */
                EQ_PIECE(16, 28, 160, 71, 3, 43, 0.54f);          /* the description */
                /* Used by and the numbers side by side, together as wide as the description above them
                 * (3 to 3 + 160 * 0.54): the numbers' names with room for the longest (German "Magische
                 * Medizin" ends at 95), their values beside them, always the same size */
                const float uk = 0.55f, ux = 3 + 57 * uk + 2, nk = (3 + 160 * 0.54f - ux) / (84 + 54);
                EQ_PIECE(184, 34, 57, 144, 3, 85, uk);            /* Used by */
                EQ_PIECE(16, 103, 84, 74, ux, 85, nk);
                EQ_PIECE(122, 103, 54, 74, ux + 84 * nk, 85, nk);
            }
            #undef EQ_PIECE
        } else
        if (g_gl && g_cgui && dyn && topbig && (g_cgui == 4 || (g_big_plain && g_cg_chargen)) && !second && !g_peek && !pop) {
            /* character creation as its own screen (cgui_update): pieces of the touch screen around the hero */
            small[0] = small[1] = small[2] = small[3] = 0;
            #define CG_PIECE(sx, sy, sw, sh, dx, dy, k, see, mode) do { if (v->npiece < GL_MAX_PIECES) {                 v->piece_mode[v->npiece] = (mode); float* q_ = v->piece[v->npiece++];                 q_[4] = 1; q_[5] = (sx); q_[6] = (sy); q_[7] = (sw); q_[8] = (sh);                 q_[0] = (dx); q_[1] = (dy); q_[2] = (sw) * (k); q_[3] = (sh) * (k); q_[9] = (see); } } while (0)
            float cx = v->cw / 2;                                 /* the middle of the window */
            if (g_cgui != 4) {                                    /* the steps' numbers, the step's name: the top left */
                CG_PIECE(118, 7, 132, 18, 4, 3, 0.6f, 0, 3);
                CG_PIECE(12, 7, 86, 18, 4, 17, 0.9f, 0, 3);
            }
            if (g_cgui == 1 || g_cgui == 2) {                     /* the hints along the bottom left (closer together) */
                CG_PIECE(12, 165, 58, 17, 4, 176, 0.7f, 0, 1);
                CG_PIECE(139, 165, 50, 17, 47, 176, 0.7f, 0, 1);
                CG_PIECE(197, 165, 38, 17, 86, 176, 0.7f, 0, 1);
            }
            if (g_cgui == 1 && g_cgui_box[2] > 0) {               /* the step's panel under them, as wide as the left side allows */
                float w = (float)g_cgui_box[2], h = (float)g_cgui_box[3], k = fminf(1.0f, fminf(112.0f / w, 118.0f / h));
                CG_PIECE(g_cgui_box[0], g_cgui_box[1], w, h, 4, 50, k, 0, 2);
            }
            if (g_cgui == 2) {                                    /* the name, the keyboard: big in the middle, see-through */
                CG_PIECE(78, 31, 100, 20, cx - 50 * 0.9f, 46, 0.9f, 0, 2);
                CG_PIECE(10, 50, 236, 108, cx - 118 * 0.9f, 66, 0.9f, 0.72f, 2);
            }
            if (g_cgui == 3) {                                    /* the question: big in the middle, its yes / no over it */
                CG_PIECE(1, 115, 254, 76, cx - 127 * 0.82f, 128, 0.82f, 0.85f, 2);
                CG_PIECE(205, 70, 50, 47, cx + 127 * 0.82f - 50 * 0.82f, 128 - 47 * 0.82f - 2, 0.82f, 0.85f, 2);
            }
            #undef CG_PIECE
        } else
        if (which == 0 && (g_hud_n > 0 || g_hud_win[2]) && !g_peek && !(g_small_hide && !pop)) {
            /* Battle HUD: the commands screen cut into its panels, over the 3D,
             * stacked in the bottom left at half size: the one whose turn it
             * is (the tall panel, with the commands) on top, the others below
             * it in the party's order.
             * The map window keeps the last map (gl_hold() in present_gl). */
            if (second) {
                if (pop) { v->held = 1; v->bot[0] = v->bot[1] = v->bot[2] = v->bot[3] = 0; v->top[0] = v->top[1] = 0; v->top[2] = 256; v->top[3] = 192; v->topx[0] = (float)side; v->topx[1] = 256; v->front = 0; }
            } else {
                small[0] = small[1] = small[2] = small[3] = 0;
                if (g_hud_win[2]) {                                   /* a window alone: big, at the top in the middle */
                    float* q = v->piece[v->npiece++], w = (float)g_hud_win[2], h = (float)g_hud_win[3], kw = fminf(1.0f, fminf(200.0f / w, 110.0f / h));
                    q[4] = 1; q[5] = (float)g_hud_win[0]; q[6] = (float)g_hud_win[1]; q[7] = w; q[8] = h;
                    q[2] = w * kw; q[3] = h * kw; q[0] = (v->cw - q[2]) / 2; q[1] = 6; q[9] = 0.7f;   /* (see-through like the panels) */
                }
                const float k = 0.5f, gap = 2, see = 0.7f;            /* half size; the fill 70% solid, white lines and letters solid */
                float total = 0;
                int tall = 0;
                for (int i = 0; i < g_hud_n; i++) { total += (float)(g_hud_band[i][1] - g_hud_band[i][0]) * k + gap; if (g_hud_band[i][1] - g_hud_band[i][0] >= 50) tall = 1; }
                if (tall && g_hud_whole) {                            /* a submenu over them (spells, items): all of it as on the DS, so its windows stay whole */
                    float h = (float)(g_hud_band[g_hud_n - 1][1] - g_hud_band[0][0]);
                    float* q = v->piece[v->npiece++];
                    q[4] = 1; q[5] = 4; q[6] = (float)g_hud_band[0][0]; q[7] = 250; q[8] = h;
                    q[0] = 4; q[1] = 192 - h * k - gap; q[2] = 250 * k; q[3] = h * k; q[9] = see;
                    total = h * k + gap;
                    if (g_hud_n == 1) { float t = 192 - g_hud_solo_h * k - gap - (40 * k + gap); if (t < q[1]) q[1] = t; total = 192 - q[1]; }   /* alone: its top where the panel's is (higher only if the windows below need it) */
                }
                else if (g_hud_n == 1) total += 40 * k + gap;         /* alone in the party: a panel's height higher, easier to see */
                float y = 192 - total;
                if (!(tall && g_hud_whole))                           /* in the party's order, as on the DS (the one choosing stays in its place) */
                    for (int i = 0; i < g_hud_n && v->npiece + 2 <= GL_MAX_PIECES; i++) {
                        float h = (float)(g_hud_band[i][1] - g_hud_band[i][0]);
                        float* q = v->piece[v->npiece++];
                        if (tall) {                                   /* choosing commands: the whole panels */
                            q[4] = 1; q[5] = 6; q[6] = (float)g_hud_band[i][0]; q[7] = 244; q[8] = h;
                            q[0] = 4; q[1] = y; q[2] = 244 * k; q[3] = h * k; q[9] = see;
                        } else {                                      /* the attacks: each panel's name and HP/MP only (its third box left out), */
                            q[4] = 1; q[5] = 6; q[6] = (float)g_hud_band[i][0]; q[7] = 113; q[8] = h;   /* with the panel's own right edge after them */
                            q[0] = 4; q[1] = y; q[2] = 113 * k; q[3] = h * k; q[9] = see;
                            float* e = v->piece[v->npiece++];
                            e[4] = 1; e[5] = 241; e[6] = q[6]; e[7] = 9; e[8] = h;
                            e[0] = q[0] + q[2]; e[1] = y; e[2] = 9 * k; e[3] = q[3]; e[9] = see;
                        }
                        y += q[3] + gap;
                    }
                if (!second) { g_hud_right = 0; g_hud_top = 0; for (int i = 0; i < v->npiece; i++) if (v->piece[i][1] > 80 && v->piece[i][0] + v->piece[i][2] > g_hud_right) g_hud_right = (int)(v->piece[i][0] + v->piece[i][2]);
                    if (tall) g_hud_top = (int)(192 - total); }   /* (choosing commands: their top, for a message too wide to pass them) */
            }
        }
    } else if (two || single) {
        v->cw = 256; v->ch = 192;                                /* one screen; the other is in the other window, or not shown */
    } else if (corner) {
        /* Modern: the bottom screen (the field) as big as the window allows, the
         * top screen (map, party) a third of its size in the top left corner:
         * the canvas is 16:9 */
        v->cw = 256 + 256.0f / 3; v->ch = 192;
        v->top[0] = 0; v->top[1] = 0; v->bot[0] = 256.0f / 3; v->bot[1] = 0;
    } else if (g_side_by_side && !single) {
        v->cw = 512; v->ch = 192;
        v->top[0] = 0; v->bot[0] = 256; v->top[1] = v->bot[1] = 0;
    } else if (shell && current_skin()) {
        /* the photo: canvas units are DS pixels at the photo's top-screen scale */
        const Skin* k = current_skin();
        float kk = k->top[2] / 256.0f;
        v->cw = (float)k->w / kk; v->ch = (float)k->h / kk;
        v->top[0] = k->top[0] / kk; v->top[1] = k->top[1] / kk;
        v->bot[0] = k->bot[0] / kk; v->bot[1] = k->bot[1] / kk;
        v->skin = 1; v->skin_k = kk;
    } else if (shell) {
        v->cw = 560; v->ch = 630;
        v->top[0] = v->bot[0] = 152; v->top[1] = 78; v->bot[1] = 78 + 192 + 90;
    } else if (g_gl && g_scene_stack && g_logo_on && !second) {
        /* dynamic widescreen, the logos at the start: side by side, the window around them in their colour (logo_update) */
        v->cw = 512; v->ch = 192;
        if (ww > 0 && wh > 0 && (float)wh / (float)ww * 512.0f > 192.0f) v->ch = (float)wh / (float)ww * 512.0f;   /* (the canvas the window's shape) */
        v->top[0] = 0; v->bot[0] = 256; v->top[1] = v->bot[1] = floorf((v->ch - 192) / 2);
        v->fill_on = 1;
    } else if (g_gl && g_scene_stack && g_title_on) {
        /* dynamic widescreen, the title screen: the top screen as big as the window
         * allows, of the bottom one only "Begin your adventure" and START (movie_crop_update) */
        float h = g_crop[1] - g_crop[0], gap = (g_opt.gap ? 90.0f : 0.0f) * h / 192.0f;
        v->cw = 256; v->ch = 192 + gap + h;
        v->top[0] = v->bot[0] = 0; v->top[1] = 0; v->bot[1] = 192 + gap - g_crop[0];
        v->bclip[0] = 192 + gap; v->bclip[1] = h > 0.01f ? 192 + gap + h : 0.01f;   /* (nothing of it: an empty band) */
    } else {
        int gap = g_gl && g_opt.gap ? 90 : 0;
        if (g_menu_on) gap = 0;                                   /* (the art is drawn for the screens touching) */
        v->cw = 256; v->ch = (float)(384 + gap);
        v->top[0] = v->bot[0] = 0; v->top[1] = 0; v->bot[1] = (float)(192 + gap);
        if (g_gl && g_menu_on && g_bd_h > 0 && (g_bd_alpha > 0 || g_bd_white > 0)) {   /* the main menu's art: its height the two screens', the DS's picture in its middle */
            float k = (float)g_bd_h / 384.0f;
            v->bd[2] = (float)g_bd_w / k; v->bd[3] = 384; v->bd[0] = (256 - v->bd[2]) / 2; v->bd[1] = 0;
            v->bd_which = g_bd_cur; v->bd_pix = 48; v->bd_scr[0] = 0; v->bd_scr[1] = 0; v->bd_scr[2] = 256; v->bd_scr[3] = 384; v->bd_alpha = g_bd_alpha; v->bd_alpha2[0] = g_bd_alpha2[0]; v->bd_alpha2[1] = g_bd_alpha2[1]; v->bd_white = g_bd_white; v->bd_white2[0] = g_bd_white2[0]; v->bd_white2[1] = g_bd_white2[1];
        }
    }
    if (!wide) { v->top[2] = v->bot[2] = 256; v->top[3] = v->bot[3] = 192; }
    if (corner) { v->top[2] = 256.0f / 3; v->top[3] = 64; }
    if (two || single) {                                         /* this window's screen: the bottom one in the first, unless swapped */
        int sw = g_swap != flip;
        float* off = (second ? !sw : sw) ? v->bot : v->top;
        off[0] = off[1] = off[2] = off[3] = 0;
    } else if (((g_swap && !(g_gl && g_wide && !g_side_by_side)) != flip) && !wide) {   /* F9: the screens trade places
                                                                   * (not in widescreen, where F9 is something else: a movie
                                                                   * shown stacked there keeps the DS's order, v34.2) */
        for (int i = 0; i < 4; i++) { float t = v->top[i]; v->top[i] = v->bot[i]; v->bot[i] = t; }
        for (int i = 0; i < 2; i++) { float t = v->topx[i]; v->topx[i] = v->botx[i]; v->botx[i] = t; }
    }
    v->win_w = ww; v->win_h = wh;
    {   static int lg = -1; static float last[6]; if (lg < 0) lg = getenv("DQIX_MAPLOG") != NULL;   /* tests: the layout as it changes */
        float now[6] = { v->top[0], v->top[2], v->bot[0], v->bot[2], v->topx[0], v->botx[0] };
        if (lg && !second && memcmp(now, last, sizeof now)) { memcpy(last, now, sizeof now);
            fprintf(stderr, "lay f%llu top %.0f+%.0f bot %.0f+%.0f tx %.0f bx %.0f cw %.0f\n", (unsigned long long)g_frame, now[0], now[1], now[2], now[3], now[4], now[5], v->cw); } }
    float sc = fminf((float)ww / v->cw, (float)wh / v->ch);
    if (g_opt.actual && g_actual_sc > 0) { if (g_actual_sc < sc) sc = g_actual_sc; }   /* real size (smaller if it doesn't fit) */
    else if (g_opt.integer && sc >= 1.0f) sc = floorf(sc);
    v->sc = sc;
    v->ox = floorf(((float)ww - v->cw * sc) / 2); v->oy = floorf(((float)wh - v->ch * sc) / 2);
    v->shell = shell;
    v->lcd = g_gl && g_opt.lcd;
    v->lcd_color = g_opt.lcd_color; v->grid = g_opt.grid; v->ghost = g_opt.ghost; v->lcd_test = g_lcd_test;
    v->backlight = BACKLIGHT[g_opt.backlight];
    const Shell* sh = &SHELLS[g_opt.shell_color < N_DRAWN ? g_opt.shell_color : 1];
    uint32_t cols[4] = { sh->lid, sh->base, sh->btn, sh->hinge };
    float* dst[4] = { v->lid, v->base, v->btn, v->hinge };
    for (int i = 0; i < 4; i++) for (int k = 0; k < 3; k++) dst[i][k] = (float)((cols[i] >> (16 - 8 * k)) & 255) / 255.0f;
}
static void canvas_layout(GlPresent* v, int ww, int wh) { canvas_layout_for(v, ww, wh, 0); }

/* ---------------------------------------------------------------- settings.ini
 * Remembers the player's choices between launches (next to the game). */
static const char* SETTINGS = "settings.ini";

/* Wireless: the community servers that replace Nintendo Wi-Fi Connection.
 * The DS finds a server through its DNS setting (firmware_set_ap), exactly
 * as players set it up by hand on a real DS. */
static const struct { const char* key; const char* dns; } WFC[] = {
    { "builtin", "10.64.0.2" },          /* wfc.c answers; the DNS is the virtual network's */
    { "altwfc", "172.104.88.237" },
    { "wiimmfi", "164.132.44.106" },
};
static char g_wfc_server[64] = "builtin";       /* a key above or a DNS address */
static char g_player_name[32] = "";              /* sessions: what friends see */
static int g_session_port = SESSION_PORT;
static int g_update_auto = 1;                    /* look for a new stable version at start */
static int g_battle_overlay = 0;                 /* Cheats > Battle overlay: life bars, status icons and the Effects button on the 3D picture in a battle (mod_hud.c) */
int mod_overlay_on(void) { return g_battle_overlay; }
static int g_grotto_overlay = 0, g_alchemy_overlay = 0;     /* Cheats > Grotto overlay / Alchemy overlay: a small panel in the field (mod_hud.c) */
int mod_overlay_field(int which) { return which == 1 ? g_grotto_overlay : which == 2 ? g_alchemy_overlay : 0; }
/* the game's language as the columns of game/cheats/monsters-lang.tsv: 0 en, 1 de, 2 fr, 3 es, 4 it (g_fw_language: 1 en, 2 fr, 3 de, 4 it, 5 es) */
int mod_hud_game_language(void) { static const int col[6] = { 0, 0, 2, 1, 4, 3 }; return col[g_fw_language >= 1 && g_fw_language <= 5 ? g_fw_language : 1]; }
static int g_snap_slot = 1;                      /* snapshots: the quick slot (Ctrl+F5 takes, Ctrl+F7 loads), 1..8 */
static int g_snap_auto;                          /* snapshots: an automatic one every 5 minutes of play */
static int sn_blocked(void);
/* ---------------------------------------------------------------- the daily player count
 * (Help > Count me...; README "The player count"): once a day the relay counts this game.
 * Sent: the version, the system, the game's region, and the day and number the relay gave
 * last time (it makes a new number each day); the relay keeps each day's totals only. */
static int g_count_me = 1;
static char g_count_day[16], g_count_id[40];
static volatile int g_count_done;                /* the visit's answer came: saved by the main thread */
static const char* count_system(void) {
#ifdef _WIN32
    return "windows";
#elif defined(__APPLE__)
    return "mac";
#else
    const char* e = getenv("SteamDeck");                        /* (set by Steam on the Deck) */
    if (e && atoi(e)) return "steamdeck";
    FILE* f = fopen("/sys/devices/virtual/dmi/id/board_vendor", "r");
    char v[32] = ""; if (f) { if (!fgets(v, sizeof v, f)) v[0] = 0; fclose(f); }
    return !strncmp(v, "Valve", 5) ? "steamdeck" : "linux";
#endif
}
/* Research mode (research.c, Help > Research mode): on, asked already (-1: settings.ini doesn't say:
 * a player from before), how many times the game was started (a new player is asked the second time) */
static int g_research, g_research_asked = -1, g_play_sessions, g_settings_existed;
#ifdef _WIN32
static DWORD WINAPI count_thread(LPVOID a) {
#else
static void* count_thread(void* a) {
#endif
    (void)a;
    char day[16], id[40];
    snprintf(day, sizeof day, "%s", g_count_day); snprintf(id, sizeof id, "%s", g_count_id);
    if (relay_count(count_system(), g_rom && rom_is_eur() ? "eur" : "usa", g_research, day, sizeof day, id, sizeof id)) {
        snprintf(g_count_day, sizeof g_count_day, "%s", day); snprintf(g_count_id, sizeof g_count_id, "%s", id);
        g_count_done = 1;
    }
    return 0;
}
static void player_count_start(void) {
    if (!g_count_me || g_headless || getenv("DQIX_MENU_TEST") || getenv("DQIX_INPUT_FILE") || getenv("DQIX_NO_COUNT")) return;   /* (not tests or replays) */
#ifdef _WIN32
    HANDLE h = CreateThread(NULL, 0, count_thread, NULL, 0, NULL); if (h) CloseHandle(h);
#else
    pthread_t t; if (pthread_create(&t, NULL, count_thread, NULL) == 0) pthread_detach(t);
#endif
}
static int g_confirm_quit = 1;                   /* Esc / closing the window asks first */
static void research_start(void);
static void research_ask(void);
static void research_frame(void);
static char g_update_skip[32];                   /* ...but not this one (the player said so) */
static int g_net_want = 1;                     /* the menu's "connect" check: on for a new install (settings.ini keeps each player's choice) */
static const char* wfc_dns(void) {
    for (unsigned i = 0; i < sizeof WFC / sizeof WFC[0]; i++) if (!strcmp(g_wfc_server, WFC[i].key)) return WFC[i].dns;
    return g_wfc_server;
}
static int wfc_custom(void) {
    for (unsigned i = 0; i < sizeof WFC / sizeof WFC[0]; i++) if (!strcmp(g_wfc_server, WFC[i].key)) return 0;
    return 1;
}
static void wireless_apply(int boot) {
    g_wireless.online = g_net_want;
    g_wireless.builtin = !strcmp(g_wfc_server, "builtin");
    snprintf(g_wireless.dns, sizeof g_wireless.dns, "%s", wfc_dns());
    if (!boot) {
        firmware_set_ap(g_wireless.online, g_wireless.dns); net_enable(g_wireless.online);
        wfc_enable(g_wireless.online && g_wireless.builtin, NULL);
    }
}
/* every console has its own MAC address, and the servers tell players apart
 * by it: one is made up the first time (Nintendo's prefix, random rest) */
static void wireless_mac_new(void) {
    uint32_t r = (uint32_t)time(NULL) ^ (uint32_t)SDL_GetPerformanceCounter() ^ (uint32_t)(uintptr_t)&r;
    for (int i = 0; i < 8; i++) r = r * 1103515245u + 12345u;
    g_wireless.mac[0] = 0x00; g_wireless.mac[1] = 0x09; g_wireless.mac[2] = 0xBF;
    for (int i = 3; i < 6; i++) { r = r * 1103515245u + 12345u; g_wireless.mac[i] = (uint8_t)(r >> 16); }
    g_wireless.mac_set = 1;
}
/* the console around the screens until the player picks another: the photo of a real DS Lite */
static int g_color_chosen;
static void default_console_color(void) {
    for (int i = 0; i < g_nskins; i++) if (!strcmp(g_skins[i].file + 6, "dslite_black.png")) g_opt.shell_color = N_DRAWN + i;
}
/* settings.ini's names for g_fw_language (1-5), and the menu's */
static const char* const LANGUAGE_KEY[6] = { "", "english", "french", "german", "italian", "spanish" };
static const char* const LANGUAGE_NAME[6] = { "", "English", "Fran\xc3\xa7" "ais", "Deutsch", "Italiano", "Espa\xc3\xb1ol" };
static void settings_load(void) {
    FILE* f = fopen(SETTINGS, "r");
    if (!f) return;
    g_settings_existed = 1;
    char line[200], color[64] = "";
    int seen_rs = 0;                                              /* render_scale (v29) wins over the older resolution_3d */
    int opacity_chosen = 0, opacity_saved = 0;                    /* v31: the small screen's opacity counts once picked (before, 100 was saved either way) */
    int from_v351 = 0;                                            /* settings_version: saved by v35.1 or later */
    char from_ver[32] = "";
    while (fgets(line, sizeof line, f)) {
        char key[64]; char val[64];
        if (line[0] == '#' || sscanf(line, " %63[^= ] = %63s", key, val) != 2) continue;
        if (!strcmp(key, "player_name")) {                       /* the whole rest of the line (may have spaces) */
            const char* v = strchr(line, '=') + 1; while (*v == ' ') v++;
            snprintf(g_player_name, sizeof g_player_name, "%s", v);
            g_player_name[strcspn(g_player_name, "\r\n")] = 0;
            continue;
        }
        if (!strcmp(key, "settings_version")) { from_v351 = 1; snprintf(from_ver, sizeof from_ver, "%s", val); continue; }
        if (!strcmp(key, "update_check")) { g_update_auto = atoi(val) != 0; continue; }
        if (!strcmp(key, "battle_overlay")) { g_battle_overlay = atoi(val) != 0; continue; }
        if (!strcmp(key, "grotto_overlay")) { g_grotto_overlay = atoi(val) != 0; continue; }
        if (!strcmp(key, "alchemy_overlay")) { g_alchemy_overlay = atoi(val) != 0; continue; }
        if (!strcmp(key, "player_count")) { g_count_me = atoi(val) != 0; continue; }
        if (!strcmp(key, "research_mode")) { g_research = atoi(val) != 0; continue; }
        if (!strcmp(key, "research_asked")) { g_research_asked = atoi(val) != 0; continue; }
        if (!strcmp(key, "play_sessions")) { g_play_sessions = atoi(val); continue; }
        if (!strcmp(key, "player_count_day")) { snprintf(g_count_day, sizeof g_count_day, "%s", val); continue; }
        if (!strcmp(key, "player_count_number")) { snprintf(g_count_id, sizeof g_count_id, "%s", val); continue; }
        if (!strcmp(key, "confirm_quit")) { g_confirm_quit = atoi(val) != 0; continue; }
        if (!strcmp(key, "fast_forward")) { g_ff_hold = !strcmp(val, "hold"); continue; }
        if (!strcmp(key, "update_skip")) { snprintf(g_update_skip, sizeof g_update_skip, "%s", val); continue; }
        if (!strcmp(key, "session_port")) { int v = atoi(val); if (v > 0 && v < 65536) g_session_port = v; continue; }
        if (!strcmp(key, "session_consoles")) { if (!strcmp(val, "processes")) { static char e[] = "DQIX_PROCESSES=1"; putenv(e); } continue; }
        if (!strcmp(key, "mode")) g_classic = strcmp(val, "enhanced") != 0;
        else if (!strcmp(key, "resolution_3d")) { int v = atoi(val); if (v >= 1 && v <= 4) { g_scale3d = v; if (!seen_rs) g_res_auto = v == 4; } }   /* before v29: 4 was the most (now Auto) */
        else if (!strcmp(key, "render_scale")) { seen_rs = 1; int v = atoi(val); g_res_auto = !strcmp(val, "auto") || v < 1; if (!g_res_auto) g_scale3d = v > GL_MAX_SCALE ? GL_MAX_SCALE : v; }
        else if (!strcmp(key, "window_scale")) { int v = atoi(val); if (v >= 1 && v <= 8) g_scale = v; }
        else if (!strcmp(key, "layout")) { g_side_by_side = !strcmp(val, "side_by_side"); g_corner = !strcmp(val, "corner"); g_wide = !strcmp(val, "wide") || !strcmp(val, "wide_dynamic"); g_wide_dyn = !strcmp(val, "wide_dynamic"); g_two = !strcmp(val, "two_windows"); }
        else if (!strcmp(key, "single_screen")) g_single = atoi(val) != 0;
        else if (!strcmp(key, "small_screen_corner")) g_small_corner = atoi(val) & 3;
        else if (!strcmp(key, "small_screen_size")) { int v = atoi(val); if (v >= 0 && v <= 2) g_small_size = v; }
        else if (!strcmp(key, "small_screen_hidden")) g_small_hide = atoi(val) != 0;
        else if (!strcmp(key, "small_screen_opacity_chosen")) opacity_chosen = atoi(val) != 0;
        else if (!strcmp(key, "volume")) { int v = atoi(val); if (v >= 0 && v <= 100) g_volume = v; }
        else if (!strcmp(key, "mute")) g_mute = atoi(val) != 0;
        else if (!strcmp(key, "swap_screens")) g_swap = atoi(val) != 0;
        else if (!strcmp(key, "widescreen_popout")) g_wide_pop = atoi(val) != 0;
        else if (!strcmp(key, "widescreen_battle_hud")) g_hud = atoi(val) != 0;
        else if (!strcmp(key, "smooth_textures")) g_smooth = atoi(val) != 0;
        else if (!strcmp(key, "outlines")) g_gl_outline = !strcmp(val, "medium") ? 2 : !strcmp(val, "ds") ? 0 : 1;
        else if (!strcmp(key, "soft_shadows")) g_gl_soft_alpha = atoi(val) != 0;
        else if (!strcmp(key, "smooth_shading")) g_gl_soft_shade = atoi(val) != 0;
        else if (!strcmp(key, "hd_text")) g_hd_text = atoi(val) != 0;
        else if (!strcmp(key, "texture_packs")) g_tex_pack = atoi(val) != 0;
        else if (!strcmp(key, "music_packs")) g_mus_pack = atoi(val) != 0;
        else if (!strcmp(key, "music_pack_in_use")) snprintf(g_mus_in_use, sizeof g_mus_in_use, "%s", strchr(val, '/') || strchr(val, '\\') || strstr(val, "..") ? "" : val);
        else if (!strcmp(key, "transmog")) g_transmog = atoi(val) != 0;
        else if (!strcmp(key, "enemy_info")) g_enemy_info = atoi(val) != 0;
        else if (!strcmp(key, "battle_log")) g_battle_log = atoi(val) != 0;
        else if (!strcmp(key, "music_song_names")) g_mus_names = atoi(val) != 0;
        else if (!strcmp(key, "music_pack_volume")) { int v = atoi(val); if (v >= 0 && v <= 200) g_mus_vol = v; }
        else if (!strcmp(key, "discord")) g_discord = atoi(val) != 0;
        else if (!strcmp(key, "snapshot_slot")) { int v = atoi(val); if (v >= 1 && v <= 8) g_snap_slot = v; }
        else if (!strcmp(key, "snapshot_auto")) g_snap_auto = atoi(val) != 0;
        else if (!strcmp(key, "discord_app_id")) discord_set_app_id(val);
        else if (!strcmp(key, "upscale_textures")) g_tex_up = atoi(val) != 0;
        else if (!strcmp(key, "hd_text_shadows")) g_tx_shadows = atoi(val) != 0;
        else if (!strcmp(key, "small_screen_opacity")) { int v = atoi(val); if (v >= 10 && v <= 100) opacity_saved = v; }
        else if (!strcmp(key, "second_window")) { int r[4]; if (sscanf(val, "%d,%d,%d,%d", &r[0], &r[1], &r[2], &r[3]) == 4 && r[2] > 0 && r[3] > 0) memcpy(g_win2_rect, r, sizeof r); }
        else if (!strcmp(key, "second_window_fullscreen")) g_win2_full = atoi(val) != 0;
        else if (!strcmp(key, "walk_any_direction")) g_analog_walk = atoi(val) != 0;   /* (the older analog_walk, off by default then, is ignored) */
        else if (!strcmp(key, "fullscreen")) g_fullscreen = atoi(val) != 0;
        else if (!strcmp(key, "fullscreen_exclusive")) g_fs_exclusive = atoi(val) != 0;
        else if (!strcmp(key, "dslite_filter")) g_opt.lcd = atoi(val) != 0;
        else if (!strcmp(key, "lcd_colors")) g_opt.lcd_color = atoi(val) != 0;
        else if (!strcmp(key, "pixel_grid")) g_opt.grid = atoi(val) != 0;
        else if (!strcmp(key, "motion_blur")) g_opt.ghost = atoi(val) != 0;
        else if (!strcmp(key, "backlight")) { for (int i = 1; i <= 4; i++) if (!strcmp(val, BACKLIGHT_NAME[i])) g_opt.backlight = i; }
        else if (!strcmp(key, "screen_gap")) g_opt.gap = atoi(val) != 0;
        else if (!strcmp(key, "console")) g_opt.shell = atoi(val) != 0;
        else if (!strcmp(key, "console_color")) snprintf(color, sizeof color, "%s", val);
        else if (!strcmp(key, "console_color_chosen")) g_color_chosen = atoi(val) != 0;
        else if (!strcmp(key, "integer_scaling")) g_opt.integer = atoi(val) != 0;
        else if (!strcmp(key, "actual_size")) g_opt.actual = atoi(val) != 0;
        else if (!strcmp(key, "monitor_width_mm")) g_opt.monitor_width_mm = (float)atof(val);
        else if (!strcmp(key, "downloadable_content")) g_opt.dlc = atoi(val) != 0;
        else if (!strcmp(key, "language")) { for (int i = 1; i <= 5; i++) if (!strcmp(val, LANGUAGE_KEY[i])) g_fw_language = i; }
        else if (!strcmp(key, "wireless")) g_net_want = atoi(val) != 0;
        else if (!strcmp(key, "wfc_server")) snprintf(g_wfc_server, sizeof g_wfc_server, "%s", val);
        else if (!strcmp(key, "wireless_mac")) {
            unsigned b[6];
            if (sscanf(val, "%x:%x:%x:%x:%x:%x", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) == 6) {
                for (int i = 0; i < 6; i++) g_wireless.mac[i] = (uint8_t)b[i];
                g_wireless.mac_set = 1;
            }
        }
    }
    fclose(f);
    if (opacity_chosen && opacity_saved) g_small_opacity = opacity_saved;
    /* Once, v35.1: settings from before it start over in the new default, Dynamic Widescreen
     * (Enhanced, 4x), whatever layout they had (old mixes of the Modern switches clashed), with a
     * word about Presets. From then on nothing is changed (settings_version is saved). */
    if (!from_v351 && !g_headless) {
        g_classic = 0; g_wide = 1; g_wide_dyn = 1; g_wide_pop = 0; g_res_auto = 0; g_scale3d = 4;
        g_side_by_side = g_corner = g_two = g_single = 0; g_small_hide = 0; g_opt.lcd = 0; g_swap = 0;
        g_switched_to_dyn = 1;
    }
    /* v35.1 left the DS Lite screen filter on (the old default) in widescreen: off, once (v35.2) */
    if (!strcmp(from_ver, "v35.1") && !g_classic && g_wide) g_opt.lcd = 0;
    /* the colour counts once the player picked one (before nightly5 it was saved either way) */
    if (g_color_chosen) {
        for (int i = 0; i < N_DRAWN; i++) if (!strcmp(color, SHELLS[i].key)) g_opt.shell_color = i;
        for (int i = 0; i < g_nskins; i++) if (!strcmp(color, g_skins[i].file + 6)) g_opt.shell_color = N_DRAWN + i;   /* a photo, by file name */
    }
}
static void settings_save(void) {
    if (g_headless || getenv("DQIX_NO_SETTINGS")) return;
    FILE* f = fopen(SETTINGS, "w");
    if (!f) return;
    fprintf(f, "# Dragon Quest IX (PC) settings. The game saves this when you change something.\n");
    fprintf(f, "settings_version = %s\n", DQIX_VERSION);       /* (v35.1: its one change of an old default setup is done) */
    fprintf(f, "# mode: classic (exactly like the DS) or enhanced (sharper 3D on the graphics card). F5 switches.\n");
    fprintf(f, "mode = %s\n", g_classic ? "classic" : "enhanced");
    fprintf(f, "# 3D resolution in enhanced mode: 1 to 12, or auto (as sharp as the window shows it; F4)\n");
    if (g_res_auto) fprintf(f, "render_scale = auto\n"); else fprintf(f, "render_scale = %d\n", g_scale3d);
    fprintf(f, "resolution_3d = %d\n", g_res_auto || g_scale3d > 4 ? 4 : g_scale3d);   /* for versions before v29 */
    fprintf(f, "# enhanced: smooth textures (filtered) instead of the DS's blocky texels: 0 or 1\n");
    fprintf(f, "smooth_textures = %d\n", g_smooth);
    fprintf(f, "# enhanced above 1x: character outlines thin, medium or ds (the DS's own rule, thicker)\n");
    fprintf(f, "outlines = %s\n", g_gl_outline == 2 ? "medium" : g_gl_outline == 0 ? "ds" : "thin");
    fprintf(f, "# enhanced above 1x: shadows, glows and light with soft edges as a smooth gradient: 0 or 1\n");
    fprintf(f, "soft_shadows = %d\n", g_gl_soft_alpha != 0);
    fprintf(f, "# enhanced above 1x: the shading on characters as a smooth ramp instead of the DS's steps: 0 or 1\n");
    fprintf(f, "smooth_shading = %d\n", g_gl_soft_shade != 0);
    fprintf(f, "# enhanced: HD text, the game's letters drawn again at full resolution from fonts/main.ttf and fonts/small.ttf: 0 or 1 (F1)\n");
    fprintf(f, "hd_text = %d\n", g_hd_text);
    fprintf(f, "# show on Discord what you're playing (when the Discord app is running): 0 or 1\n");
    fprintf(f, "discord = %d\n", g_discord);
    fprintf(f, "# Mods: texture packs (PNGs in the textures folder drawn instead of the game's): 0 or 1\n");
    fprintf(f, "texture_packs = %d\n", g_tex_pack);
    fprintf(f, "# Mods: music packs (OGG / FLAC recordings in the music folder played instead of the game's songs): 0 or 1\n");
    fprintf(f, "music_packs = %d\n", g_mus_pack);
    fprintf(f, "music_pack_in_use = %s\n", g_mus_in_use);
    fprintf(f, "# Mods: transmog (characters look as if they wore other equipment: Mods > Outfits; mods/transmog/README.txt): 0 or 1\n");
    fprintf(f, "transmog = %d\n", g_transmog);
    fprintf(f, "# Mods: enemy info in battles (HP, weaknesses, resistances; more in mods/enemy_info/enemy_info.ini): 0 or 1\n");
    fprintf(f, "enemy_info = %d\n", g_enemy_info);
    fprintf(f, "# Mods: battle log (the current battle's lines in a panel; more in mods/battle_log/battle_log.ini): 0 or 1\n");
    fprintf(f, "battle_log = %d\n", g_battle_log);
    fprintf(f, "# Mods: a notice with each song's name as it starts (to find which file replaces it): 0 or 1\n");
    fprintf(f, "music_song_names = %d\n", g_mus_names);
    fprintf(f, "# Mods: how loud the recordings are against the game's sounds, in %% (0 to 200)\n");
    fprintf(f, "music_pack_volume = %d\n", g_mus_vol);
    fprintf(f, "# Mods: the 3D textures upscaled 4x with xBR: 0 or 1\n");
    fprintf(f, "upscale_textures = %d\n", g_tex_up);
    fprintf(f, "# HD text: keep the letters' shadows and outlines (0: plain letters)\n");
    fprintf(f, "hd_text_shadows = %d\n", g_tx_shadows);
    fprintf(f, "# widescreen: the small screen (map, battle commands) in a window of its own: 0 or 1\n");
    fprintf(f, "widescreen_popout = %d\n", g_wide_pop);
    fprintf(f, "# widescreen battles (experimental): the party's panels and the commands stacked in the bottom left, over the 3D: 0 or 1\n");
    fprintf(f, "widescreen_battle_hud = %d\n", g_hud);
    fprintf(f, "# window size: 1 to 8 times the DS screens (F3)\n");
    fprintf(f, "window_scale = %d\n", g_scale);
    fprintf(f, "# stacked, side_by_side, corner (the top screen small beside the field), wide (Basic Widescreen),\n");
    fprintf(f, "# wide_dynamic (Dynamic Widescreen, experimental: the game's windows moved right of the map) or two_windows (one screen in each); F2\n");
    fprintf(f, "layout = %s\n", g_side_by_side ? "side_by_side" : g_wide ? (g_wide_dyn ? "wide_dynamic" : "wide") : g_corner ? "corner" : g_two ? "two_windows" : "stacked");
    fprintf(f, "# one screen only (U / left trigger): 0 or 1\n");
    fprintf(f, "single_screen = %d\n", g_single);
    fprintf(f, "# widescreen's small screen: corner 0 top left, 1 top right, 2 bottom right, 3 bottom left (K / right stick click);\n");
    fprintf(f, "# size 0 small, 1 medium, 2 large (I); hidden 0 or 1 (U / left trigger)\n");
    fprintf(f, "small_screen_corner = %d\n", g_small_corner);
    fprintf(f, "small_screen_size = %d\n", g_small_size);
    fprintf(f, "small_screen_hidden = %d\n", g_small_hide);
    fprintf(f, "# volume 0 to 100 (- and =), and mute\n");
    fprintf(f, "volume = %d\n", g_volume);
    fprintf(f, "mute = %d\n", g_mute);
    fprintf(f, "# the screens trade places (F9): 0 or 1\n");
    fprintf(f, "swap_screens = %d\n", g_swap);
    fprintf(f, "# widescreen: how solid the small screen over the field is, in %% (O / left stick click): 100, 75, 50 or 25\n");
    fprintf(f, "small_screen_opacity = %d\n", g_small_opacity);
    fprintf(f, "small_screen_opacity_chosen = 1\n");
    fprintf(f, "# two windows: where the second one goes (x,y,width,height) and whether it is fullscreen\n");
    fprintf(f, "second_window = %d,%d,%d,%d\n", g_win2_rect[0], g_win2_rect[1], g_win2_rect[2], g_win2_rect[3]);
    fprintf(f, "second_window_fullscreen = %d\n", g_win2_full);
    fprintf(f, "# snapshots (Game > Snapshots): the quick slot 1 to 8 (Ctrl+F5 takes, Ctrl+F7 loads), and an automatic one every 5 minutes of play (0 or 1)\n");
    fprintf(f, "snapshot_slot = %d\nsnapshot_auto = %d\n", g_snap_slot, g_snap_auto);
    fprintf(f, "# Modern: the left stick walks in any direction, like the stylus (0 or 1)\n");
    fprintf(f, "walk_any_direction = %d\n", g_analog_walk);
    fprintf(f, "# 0 or 1 (F11)\n");
    fprintf(f, "fullscreen = %d\n", g_fullscreen);
    fprintf(f, "# Windows: 1 for the old fullscreen the graphics driver takes over (0: a borderless window, quick to alt-tab, keeps HDR)\n");
    fprintf(f, "fullscreen_exclusive = %d\n", g_fs_exclusive);
    fprintf(f, "# DS Lite screen filter (F6) and its parts: 0 or 1; backlight: low, medium, high, max\n");
    fprintf(f, "dslite_filter = %d\n", g_opt.lcd);
    fprintf(f, "lcd_colors = %d\n", g_opt.lcd_color);
    fprintf(f, "pixel_grid = %d\n", g_opt.grid);
    fprintf(f, "motion_blur = %d\n", g_opt.ghost);
    fprintf(f, "backlight = %s\n", BACKLIGHT_NAME[g_opt.backlight]);
    fprintf(f, "# the real gap between the screens; the DS Lite drawn around them (F7) and its colour:\n");
    fprintf(f, "# white, black, ice_blue, coral_pink, navy, crimson, or a photo in the skins folder by file name\n");
    fprintf(f, "screen_gap = %d\n", g_opt.gap);
    fprintf(f, "console = %d\n", g_opt.shell);
    fprintf(f, "console_color_chosen = %d\n", g_color_chosen);
    fprintf(f, "console_color = %s\n", g_opt.shell_color < N_DRAWN ? SHELLS[g_opt.shell_color].key : g_skins[g_opt.shell_color - N_DRAWN].file + 6);
    fprintf(f, "# whole-number scaling only (every DS pixel the same size): 0 or 1\n");
    fprintf(f, "integer_scaling = %d\n", g_opt.integer);
    fprintf(f, "# screens as big as a real DS Lite's (F8): 0 or 1. The size of your monitor is read from the\n");
    fprintf(f, "# monitor itself; if it comes out wrong, put its visible width in millimetres here (0 = automatic)\n");
    fprintf(f, "actual_size = %d\n", g_opt.actual);
    fprintf(f, "monitor_width_mm = %g\n", g_opt.monitor_width_mm);
    fprintf(f, "# switch on every downloadable quest and special guest at start, without connecting: 0 or 1\n");
    fprintf(f, "downloadable_content = %d\n", g_opt.dlc);
    fprintf(f, "# the game's language (European version; the USA version is in English): english, french, german, italian or spanish\n");
    fprintf(f, "language = %s\n", LANGUAGE_KEY[g_fw_language >= 1 && g_fw_language <= 5 ? g_fw_language : 1]);
    fprintf(f, "# Wireless menu: connect to a community Nintendo Wi-Fi Connection server: 0 or 1\n");
    fprintf(f, "wireless = %d\n", g_net_want);
    fprintf(f, "# which server: builtin (offline, the files in the wfc folder), altwfc, wiimmfi, or another's DNS address\n");
    fprintf(f, "wfc_server = %s\n", g_wfc_server);
    fprintf(f, "# playing with friends far away: your name, and the port friends connect to when you host\n");
    fprintf(f, "player_name = %s\n", g_player_name);
    fprintf(f, "# updates: look for a new stable version when the game starts (Help menu); a version not to offer again\n");
    fprintf(f, "update_check = %d\n", g_update_auto);
    fprintf(f, "# Cheats menu: the battle overlay (life bars under the enemies, their status icons, an Effects button): 0 or 1\n");
    fprintf(f, "battle_overlay = %d\n", g_battle_overlay);
    fprintf(f, "# Cheats menu: a small panel in the field with the rank, floors, boss and seed of the grotto you are in / the Alchemiracle chance in the Krak Pot: 0 or 1\n");
    fprintf(f, "grotto_overlay = %d\nalchemy_overlay = %d\n", g_grotto_overlay, g_alchemy_overlay);
    fprintf(f, "# the daily player count (anonymous: the version, the system, the game's region; README, The player count): 0 = off\n");
    fprintf(f, "player_count = %d\n", g_count_me);
    fprintf(f, "player_count_day = %s\nplayer_count_number = %s\n", g_count_day, g_count_id);
    fprintf(f, "# research mode (Help menu): each play session sent when the game closes, to help decompile the game; asked once\n");
    fprintf(f, "research_mode = %d\nresearch_asked = %d\nplay_sessions = %d\n", g_research, g_research_asked > 0, g_play_sessions);
    fprintf(f, "# Esc or closing the window asks before quitting (0: quits at once)\n");
    fprintf(f, "confirm_quit = %d\n", g_confirm_quit);
    fprintf(f, "# Tab (fast forward): toggle (press once on, once off) or hold\n");
    fprintf(f, "fast_forward = %s\n", g_ff_hold ? "hold" : "toggle");
    fprintf(f, "update_skip = %s\n", g_update_skip[0] ? g_update_skip : "-");
    fprintf(f, "session_port = %d\n", g_session_port);
    fprintf(f, "# how your friends' DSes run on this PC: thread (one thread, the usual) or processes (if thread misbehaves)\n");
    fprintf(f, "session_consoles = %s\n", getenv("DQIX_PROCESSES") ? "processes" : "thread");
    fprintf(f, "# this copy's own MAC address (made up the first time; the servers know you by it)\n");
    if (g_wireless.mac_set)
        fprintf(f, "wireless_mac = %02x:%02x:%02x:%02x:%02x:%02x\n", g_wireless.mac[0], g_wireless.mac[1],
                g_wireless.mac[2], g_wireless.mac[3], g_wireless.mac[4], g_wireless.mac[5]);
    fclose(f);
}

/* Classic or Enhanced: which 3D renderer runs. Without OpenGL 3.3 only Classic exists. */
static void apply_mode(void) {
    if (!g_gl) g_classic = 1;
    if (g_classic) {
        g_renderer3d = NULL; g_comp_gl = 0; g_report_capture = NULL;
    } else {
        g_renderer3d = gl_renderer3d(); g_comp_gl = 1; g_report_capture = gl_read_screens;
    }
}

/* Audio drives the pacing: the game runs ~100 ms ahead of what is being
 * heard, so a slow frame only eats into that cushion instead of causing a
 * dropout. If the buffer still runs dry, output pauses until it refills
 * (a clean gap rather than stutter). */
#define AUDIO_TARGET (32768u / 10)        /* stereo frames queued ahead (~100 ms) */
static volatile int g_audio_priming = 1;

static void audio_cb(void* u, Uint8* stream, int len) {
    (void)u;
    int16_t* out = (int16_t*)stream;
    uint32_t frames = (uint32_t)len / 4;
    if (g_audio_priming) {
        if (sound_buffered() < AUDIO_TARGET / 2) { memset(stream, 0, (size_t)len); return; }
        g_audio_priming = 0;
    }
    uint32_t got = sound_read(out, frames);
    if (got < frames) {                                   /* ran dry: fade the tail, then wait to refill */
        int16_t l = got ? out[(got - 1) * 2] : 0, r = got ? out[(got - 1) * 2 + 1] : 0;
        for (uint32_t i = got; i < frames; i++) {
            int k = (int)(frames - i);
            out[i * 2] = (int16_t)(l * k / (int)(frames - got + 1)); out[i * 2 + 1] = (int16_t)(r * k / (int)(frames - got + 1));
        }
        g_audio_priming = 1;
    }
    int v = g_mute ? 0 : g_volume;                        /* Game > Volume: by ear (loudness follows the square) */
    if (v < 100) {
        int32_t gain = v * v * 65536 / 10000;               /* 16.16 */
        for (uint32_t i = 0; i < frames * 2; i++) out[i] = (int16_t)(((int32_t)out[i] * gain) >> 16);
    }
}

/* Window size = canvas x scale, made smaller if it would not fit on the screen. */
static void menu_sync(void);
static int menu_value_get(int id, char* out, size_t n);
static void menu_value_adjust(int id, int dir);
/* keep: the layout changed (swap, single screen, another layout): keep the
 * size the player gave the window - the same if the picture keeps its shape,
 * else the new shape at the same zoom. Otherwise (window size, actual size,
 * the start) the chosen size. */
static float g_last_cw, g_last_ch;                              /* the canvas the window was last sized for */
static void layout_window_keep(int keep) {
    GlPresent v; canvas_layout(&v, 1, 1);
    int w = (int)v.cw, h = (int)v.ch;
    if (!g_gl) SDL_RenderSetLogicalSize(g_ren, w, h);
    float lw = g_last_cw, lh = g_last_ch;
    g_last_cw = v.cw; g_last_ch = v.ch;
    if (g_fullscreen) return;
    float s = g_opt.actual && g_actual_sc > 0 ? g_actual_sc : (float)g_scale;
    if (keep && lw > 0 && lh > 0) {
        if (fabsf(lw - v.cw) < 0.5f && fabsf(lh - v.ch) < 0.5f) return;   /* same shape: nothing to do */
        int ww, wh; SDL_GetWindowSize(g_win, &ww, &wh);
        float cur = fminf((float)ww / lw, (float)wh / lh);       /* the zoom the window has now */
        if (cur > 0.25f) s = cur;
    }
    SDL_Rect r;
    if (SDL_GetDisplayUsableBounds(SDL_GetWindowDisplayIndex(g_win), &r) == 0) {
        float fit = fminf((float)(r.w - 16) / (float)w, (float)(r.h - 64) / (float)h);   /* room for the title and menu bars */
        if (s > fit) s = fit;
    }
    SDL_SetWindowSize(g_win, (int)ceilf((float)w * s), (int)ceilf((float)h * s));
}
static void layout_window(void) { layout_window_keep(0); }

/* OpenGL: a 3.3 core context; on any failure fall back to SDL_Renderer + software 3D. */
static int try_gl(void) {
    if (getenv("DQIX_SOFTWARE")) return 0;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#ifdef __APPLE__
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);   /* macOS: core 3.2+ only this way (gives 4.1) */
#endif
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    g_win = SDL_CreateWindow("Dragon Quest IX", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 256 * g_scale, 384 * g_scale,
                             SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!g_win) return 0;
    g_glctx = SDL_GL_CreateContext(g_win);
    if (!g_glctx) { fprintf(stderr, "OpenGL 3.3 not available (%s): using the software renderer\n", SDL_GetError()); SDL_DestroyWindow(g_win); g_win = NULL; return 0; }
    SDL_GL_SetSwapInterval(0);                                   /* pacing follows the audio clock */
    const char* e = getenv("DQIX_SCALE3D");
    if (e) { g_scale3d = atoi(e); g_res_auto = 0; }
    if (getenv("DQIX_SMOOTH")) g_smooth = atoi(getenv("DQIX_SMOOTH")) != 0;   /* tests */
    if (getenv("DQIX_OUTLINE")) g_gl_outline = atoi(getenv("DQIX_OUTLINE"));   /* tests: 1 thin, 2 medium, 0 DS */
    if (getenv("DQIX_SOFTALPHA")) g_gl_soft_alpha = atoi(getenv("DQIX_SOFTALPHA"));   /* tests */
    if (getenv("DQIX_SOFTSHADE")) g_gl_soft_shade = atoi(getenv("DQIX_SOFTSHADE"));   /* tests */
    gl_set_smooth(g_smooth);
    if (getenv("DQIX_HDTEXT")) g_hd_text = atoi(getenv("DQIX_HDTEXT")) != 0;   /* tests */
    gl_hd_fonts(getenv("DQIX_TXFONTS") ? getenv("DQIX_TXFONTS") : "fonts");   /* (tests: replays run elsewhere) */
    gl_set_hd_text(g_hd_text);
    gl_set_texture_pack(g_tex_pack); gl_set_tex_upscale(g_tex_up);
    if (!gl_render_init(g_res_auto ? (getenv("DQIX_AUTO_FROM") ? 2 : 4) : g_scale3d)) {
        fprintf(stderr, "OpenGL renderer failed to start: using the software renderer\n");
        SDL_GL_DeleteContext(g_glctx); SDL_DestroyWindow(g_win); g_win = NULL; return 0;
    }
    g_gl = 1;
    g_renderer3d_verify = getenv("DQIX_GL_VERIFY") != NULL;
    return 1;
}

/* The window's icon: the game's own, the 32x32 picture the DS menu shows for
 * the cartridge (in the ROM's banner). On Windows, dqix.exe normally carries
 * it already (made from the ROM by the build), and Windows takes it from there
 * at every size; this is for other systems and builds without it. */
static void window_icon_for(SDL_Window* win) {
#ifdef _WIN32
    if (FindResourceA(NULL, MAKEINTRESOURCEA(1), (LPCSTR)RT_GROUP_ICON)) return;
#endif
    extern size_t g_rom_size;
    if (!g_rom || g_rom_size < 0x200 || !win) return;
    uint32_t off; memcpy(&off, g_rom + 0x68, 4);
    if (off == 0 || off + 0x240 > g_rom_size) return;
    const uint8_t* bits = g_rom + off + 0x20;                  /* 4x4 tiles of 8x8, 4 bits a pixel */
    uint32_t pal[16];
    for (int i = 0; i < 16; i++) {                               /* BGR555; colour 0 is see-through */
        uint16_t c; memcpy(&c, g_rom + off + 0x220 + i * 2, 2);
        uint32_t r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
        pal[i] = (i ? 0xFF000000u : 0) | ((r << 3 | r >> 2) << 16) | ((g << 3 | g >> 2) << 8) | (b << 3 | b >> 2);
    }
    enum { N = 64 };                                             /* doubled, sharp pixels */
    static uint32_t px[N * N];
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            int sx = x / 2, sy = y / 2, t = (sy / 8) * 4 + sx / 8;
            uint8_t v = bits[t * 32 + (sy & 7) * 4 + (sx & 7) / 2];
            px[y * N + x] = pal[(sx & 1) ? v >> 4 : v & 15];
        }
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormatFrom(px, N, N, 32, N * 4, SDL_PIXELFORMAT_ARGB8888);
    if (s) { SDL_SetWindowIcon(win, s); SDL_FreeSurface(s); }
}
static void window_icon(void) { window_icon_for(g_win); }

/* ---------------------------------------------------------------- two windows
 * One screen in each, for two monitors: the first window (with the menu bar)
 * shows the bottom screen, the second the top one; F9 swaps them. The second
 * window shares the first one's OpenGL context and opens on another monitor
 * if there is one (then where it was left). */
static void second_window_title(void) {
    if (g_win2) SDL_SetWindowTitle(g_win2, g_wide ? "Dragon Quest IX - map and commands" : g_swap ? "Dragon Quest IX - bottom screen" : "Dragon Quest IX - top screen");
}
static void second_window_keep_rect(void) {                     /* remember where it is (as a window) */
    if (!g_win2 || g_win2_full) return;
    SDL_GetWindowPosition(g_win2, &g_win2_rect[0], &g_win2_rect[1]);
    SDL_GetWindowSize(g_win2, &g_win2_rect[2], &g_win2_rect[3]);
}
static void second_window_sync(void) {
    int want = g_gl && ((g_two && !g_single) || (g_wide && g_wide_pop)) && !g_side_by_side && g_win && !g_headless;
    if (!want && g_win2) {
        second_window_keep_rect();
        SDL_GL_MakeCurrent(g_win, g_glctx);
        SDL_DestroyWindow(g_win2); g_win2 = NULL;
        return;
    }
    if (!want || g_win2) { second_window_title(); return; }
    int x = SDL_WINDOWPOS_CENTERED, y = SDL_WINDOWPOS_CENTERED, w = 256 * g_scale, h = 192 * g_scale, placed = 0;
    if (g_win2_rect[2] > 0) {                                    /* where it was, if that is still on a monitor */
        for (int d = 0; d < SDL_GetNumVideoDisplays(); d++) {
            SDL_Rect r;
            if (SDL_GetDisplayBounds(d, &r) == 0 && g_win2_rect[0] + 40 > r.x && g_win2_rect[0] + 40 < r.x + r.w && g_win2_rect[1] + 10 >= r.y && g_win2_rect[1] + 10 < r.y + r.h) placed = 1;
        }
        if (placed) { x = g_win2_rect[0]; y = g_win2_rect[1]; w = g_win2_rect[2]; h = g_win2_rect[3]; }
    }
    if (!placed && SDL_GetNumVideoDisplays() > 1) {              /* another monitor than the game's */
        int d = SDL_GetWindowDisplayIndex(g_win) == 0 ? 1 : 0;
        x = y = SDL_WINDOWPOS_CENTERED_DISPLAY(d); placed = 1;
    }
    if (!placed) {                                                /* one monitor: beside the game's window */
        int mx, my, mw, mh; SDL_GetWindowPosition(g_win, &mx, &my); SDL_GetWindowSize(g_win, &mw, &mh);
        SDL_Rect r;
        if (SDL_GetDisplayUsableBounds(SDL_GetWindowDisplayIndex(g_win), &r) == 0 && mx + mw + 16 + w <= r.x + r.w) { x = mx + mw + 16; y = my; }
    }
    g_win2 = SDL_CreateWindow("Dragon Quest IX", x, y, w, h, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!g_win2) { fprintf(stderr, "second window: %s\n", SDL_GetError()); return; }
    window_icon_for(g_win2);
    menu_init_second(g_win2);                                    /* its own bar: Fullscreen */
    second_window_title();
    if (SDL_GL_MakeCurrent(g_win2, g_glctx) == 0) SDL_GL_SetSwapInterval(0);
    SDL_GL_MakeCurrent(g_win, g_glctx);
    if (g_win2_full) { menu_show_second(0); window_fullscreen(g_win2, 1); }
    SDL_RaiseWindow(g_win);                                      /* the keyboard stays with the game's window */
}
static void second_window_fullscreen(void) {
    if (!g_win2) return;
    if (!g_win2_full) second_window_keep_rect();
    g_win2_full = !g_win2_full;
    menu_show_second(!g_win2_full);
    window_fullscreen(g_win2, g_win2_full);
}

static void lobby_hook(void);
static void idle_pump(void);
static void handle_events(void);
static int g_cap_action;
static int controls_ingame(void);
static void capture_key(SDL_Scancode k, Uint16 mod);
static void capture_pad(int pad);
void frontend_init(int argc, char** argv) {
    (void)argc; (void)argv;
    SDL_SetMainReady();
    g_report_perf = perf_write;
    g_headless = getenv("DQIX_NOWINDOW") != NULL;
    if (getenv("DQIX_HIDDEN")) { g_hidden = g_headless = 1; return; }
    g_analog_walk = 1;                                          /* Presets: walking with the stick is on unless turned off */
    skins_scan();
    default_console_color();
    if (getenv("DQIX_NO_SETTINGS")) controls_defaults(); else controls_load();
    if (!getenv("DQIX_NO_SETTINGS")) {
        if (!g_headless) { g_classic = 0; g_wide = 1; g_wide_dyn = 1; }   /* a new install: Dynamic Widescreen (Enhanced, 4x); settings.ini keeps each player's choice (v34.2) */
        settings_load();
        if (!g_wireless.mac_set && !g_headless) { wireless_mac_new(); settings_save(); }
    }
    wireless_apply(1);                                          /* read by firmware_init */
    if (!g_headless) { char md[300]; modstore_folder(g_mus_in_use, md, sizeof md); music_set_folder(md); music_set_volume(g_mus_vol); music_enable(g_mus_pack); }   /* music packs (music.c; off in replays and sessions) */
    if (!g_headless) { transmog_folder(); transmog_readme_write(); transmog_set_item_names(tm_name_for); transmog_load(TM_DIR "/wearing.ini"); transmog_enable(g_transmog); }   /* transmog (transmog.c; off in replays and sessions) */
    mods_folder();                                              /* the mods' folders: mods/<mod>/ */
    enemy_info_load(EI_DIR "/enemy_info.ini"); enemy_info_set(g_enemy_info);   /* Mods: enemy info in battles */
    battle_log_load(BL_DIR "/battle_log.ini"); battle_log_set(g_battle_log);   /* Mods: battle log */
    cheats_load("cheats.ini"); cheats_block(g_headless);        /* the Cheats menu (cheats.c; off in replays and sessions) */
    if (g_opt.dlc) backup_unlock_dlc();                        /* before the game reads the save */
    if (getenv("DQIX_MODE")) g_classic = strcmp(getenv("DQIX_MODE"), "enhanced") != 0;   /* tests */
    /* real pixels on high-DPI Windows setups (not stretched by the system), so
     * the pixel grid and actual size are drawn on the monitor's own pixels */
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    /* Controllers: the buttons by position (right = A, bottom = B, like the DS)
     * for every brand. SDL otherwise reports Nintendo controllers (Switch Pro,
     * Joy-Cons) by their labels, which would swap A/B and X/Y on them. */
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_COMBINE_JOY_CONS, "1");   /* two Joy-Cons are one controller */
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");      /* fullscreen: the menu strip takes the focus for a moment */
    /* No system on-screen keyboard (Steam's in Game Mode came up by itself): the game has its own for
     * controllers, and a keyboard types as before. SDL_ENABLE_SCREEN_KEYBOARD=1 in the environment wins. */
    SDL_SetHint("SDL_ENABLE_SCREEN_KEYBOARD", "0");
    if (SDL_Init((g_headless ? 0 : SDL_INIT_VIDEO) | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        exit(1);
    }
    atexit(SDL_Quit);
    if (!g_headless) {
        const char* sc = getenv("DQIX_SCALE");
        if (sc) { g_scale = atoi(sc); if (g_scale < 1) g_scale = 1; if (g_scale > 8) g_scale = 8; }
        if (!try_gl()) {
            g_win = SDL_CreateWindow("Dragon Quest IX", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 256 * g_scale, 384 * g_scale,
                                     SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
            if (!g_win) { fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError()); exit(1); }
            g_ren = SDL_CreateRenderer(g_win, -1, SDL_RENDERER_ACCELERATED);
            if (!g_ren) g_ren = SDL_CreateRenderer(g_win, -1, SDL_RENDERER_SOFTWARE);
            SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
            g_tex = SDL_CreateTexture(g_ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 256, 384);
        }
        window_icon();
        {   /* started again by the program itself (reset, sessions): the window where it was */
            const char* wp = getenv("DQIX_WINPOS"); int x, y;
            if (wp && sscanf(wp, "%d,%d", &x, &y) == 2) SDL_SetWindowPosition(g_win, x, y);
        }
        apply_mode();
        const char* names[N_DRAWN + MAX_SKINS];
        for (int i = 0; i < N_DRAWN; i++) names[i] = SHELLS[i].name;
        for (int i = 0; i < g_nskins; i++) names[N_DRAWN + i] = g_skins[i].name;
        menu_init(g_win, names, N_SHELLS);
        {   static const char* keep[N_DRAWN + MAX_SKINS];             /* (the in-game menu keeps them) */
            for (int i = 0; i < N_SHELLS; i++) keep[i] = names[i];
            ingame_menu_set_shells(keep, N_SHELLS);
            ingame_menu_set_values(menu_value_get, menu_value_adjust); }
        if (g_update_auto && !session_requested() && update_project_dir()) update_check_async();
        player_count_start();
        update_actual();
        menu_sync();
        layout_window();
        if (g_fullscreen) { menu_show(0); window_fullscreen(g_win, 1); }
        second_window_sync();
        atexit(settings_save);
        atexit(enemy_info_save);                                   /* what was tried on each monster (enemy_info_learned.txt) */
        atexit(battle_log_save);                                   /* (keep_file = 1: the battle that was going on) */
        research_start();
        session_lobby_hook = lobby_hook;
        air_idle_hook = idle_pump;
    }
    if (g_headless && getenv("DQIX_RESEARCH_TEST")) research_start();   /* tests (headless) */
    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = 32768; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024; want.callback = audio_cb;
    g_audio = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);           /* SDL converts to the device's format */
    if (g_audio) SDL_PauseAudioDevice(g_audio, 0);
    else fprintf(stderr, "no audio: %s\n", SDL_GetError());
    for (int i = 0; i < SDL_NumJoysticks(); i++) if (SDL_IsGameController(i)) { g_pad = SDL_GameControllerOpen(i); break; }
    g_perf_freq = SDL_GetPerformanceFrequency();
    g_next_frame = SDL_GetPerformanceCounter();
    g_fps_t0 = g_next_frame;
}

static uint16_t key_bits(const Uint8* ks) { return controls_ds_keys(ks); }   /* Game > Controls (controls.c) */

static uint16_t pad_bits(void) {
    if (!g_pad) { g_fe_stick_x = g_fe_stick_y = g_fe_rstick_x = 0; g_fe_stick_keys = 0; return 0; }
    SDL_GameController* p = g_pad;
    uint16_t k = controls_ds_pad(p);                           /* the buttons: Game > Controls (by position by default, like a DS) */
    int lx = SDL_GameControllerGetAxis(p, SDL_CONTROLLER_AXIS_LEFTX), ly = SDL_GameControllerGetAxis(p, SDL_CONTROLLER_AXIS_LEFTY);
    uint16_t s = 0;                                              /* the stick as a D-pad (input.c decides) */
    if (lx > 16000) s |= 1 << 4; if (lx < -16000) s |= 1 << 5;
    if (ly < -16000) s |= 1 << 6; if (ly > 16000) s |= 1 << 7;
    g_fe_stick_x = lx; g_fe_stick_y = ly; g_fe_stick_keys = s;
    g_fe_rstick_x = SDL_GameControllerGetAxis(p, SDL_CONTROLLER_AXIS_RIGHTX);
    return k;
}

/* Window pixel -> bottom-screen pixel; returns 0 when outside it, unless
 * clamp is set (a drag that started on the screen stays on its edge, as a
 * stylus would at the rim). */
static int to_touch_in(SDL_Window* win, int wx, int wy, int* tx, int* ty, int clamp) {
    float lx, ly;
    GlPresent v;
    if (!win || (win != g_win && win != g_win2)) win = g_win;
    if (g_gl) {                                                  /* same layout as gl_present() */
        int ww, wh; SDL_GetWindowSize(win, &ww, &wh);
        canvas_layout_for(&v, ww, wh, win == g_win2);
        lx = ((float)wx + 0.5f - v.ox) / v.sc; ly = ((float)wy + 0.5f - v.oy) / v.sc;
    } else { canvas_layout(&v, 1, 1); SDL_RenderWindowToLogical(g_ren, wx, wy, &lx, &ly); }
    int touch_pieces = 0;                                         /* (pieces of the top screen, like Equip's panel, aren't touched) */
    for (int i = 0; i < v.npiece; i++) touch_pieces += v.piece[i][4] == 1;
    if (touch_pieces) {                                           /* the battle HUD's panels: back to where they are on the touch screen */
        static int last;                                          /* the panel last touched: a drag off it stays on its edge */
        int hit = -1;
        for (int i = v.npiece - 1; i >= 0 && hit < 0; i--) {
            const float* q = v.piece[i];
            if (q[4] == 1 && lx >= q[0] && lx < q[0] + q[2] && ly >= q[1] && ly < q[1] + q[3]) hit = i;
        }
        if (last >= v.npiece || v.piece[last][4] != 1) last = v.npiece;
        if (hit < 0 && !(clamp && last < v.npiece)) return 0;   /* the rest of the commands screen isn't shown */
        if (hit >= 0) last = hit;
        const float* q = v.piece[last];
        float px = fminf(fmaxf(lx, q[0]), q[0] + q[2] - 0.01f), py = fminf(fmaxf(ly, q[1]), q[1] + q[3] - 0.01f);
        int x = (int)floorf(q[5] + (px - q[0]) * q[7] / q[2]), y = (int)floorf(q[6] + (py - q[1]) * q[8] / q[3]);
        if (x < 0 || x > 255 || y < 0 || y > 191) return 0;
        *tx = x; *ty = y;
        return 1;
    }
    if (v.front == 0 && v.top[2] < 256 && lx >= v.top[0] && lx < v.top[0] + v.top[2] && ly >= v.top[1] && ly < v.top[1] + v.top[3])
        return 0;                                                 /* on the small top screen in front of it */
    int side = 0; if (g_gl) gl_wide_shown(&side);
    if (g_gl && v.bot[2] <= 0) return 0;                         /* not shown */
    if (v.bclip[1] > 0) {                                         /* only some of its rows shown (movie_crop) */
        if (clamp) ly = fminf(fmaxf(ly, v.bclip[0]), v.bclip[1] - 0.01f);
        else if (ly < v.bclip[0] || ly >= v.bclip[1]) return 0;
    }
    float bw = v.bot[2] > 0 ? v.bot[2] : 256, bh = v.bot[3] > 0 ? v.bot[3] : 192, bx = v.botx[1] > 0 ? v.botx[1] : 256;
    int x = (int)floorf((lx - v.bot[0]) * bx / bw + (g_gl ? v.botx[0] - (float)side : 0)), y = (int)floorf((ly - v.bot[1]) * 192.0f / bh);
    if (g_gl && gl_wide_shown(&side) == 1 && y >= 0 && y < 192) {   /* dynamic widescreen: a window moved right is touched where it really is */
        extern int gpu3d_ui_unshift(int*, int);
        if (!gpu3d_ui_unshift(&x, y)) gl_ui_unshift(&x, y);
    }
    if (clamp) { x = x < 0 ? 0 : x > 255 ? 255 : x; y = y < 0 ? 0 : y > 191 ? 191 : y; }
    if (x < 0 || x > 255 || y < 0 || y > 191) return 0;
    *tx = x; *ty = y;
    return 1;
}
static int to_touch(int wx, int wy, int* tx, int* ty, int clamp) { return to_touch_in(g_win, wx, wy, tx, ty, clamp); }

static int g_shot_req;
static void save_bmp_screens(const uint32_t scr[2][256 * 192], const char* path) {
    SDL_Surface* sf = SDL_CreateRGBSurfaceWithFormat(0, 256, 384, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!sf) return;
    for (int y = 0; y < 384; y++) memcpy((uint8_t*)sf->pixels + y * sf->pitch, &scr[y / 192][(y % 192) * 256], 256 * 4);
    SDL_SaveBMP(sf, path);
    SDL_FreeSurface(sf);
}

/* F12: the window as you see it, at full size, as a PNG in the screenshots
 * folder, named by date and time (not the in-game menu, the mouse or the
 * title bar). */
static void save_screenshot(void) {
    int w = 0, h = 0;
    uint8_t* rgb = NULL;
    if (g_gl && g_win) {
        SDL_GL_GetDrawableSize(g_win, &w, &h);
        if (w <= 0 || h <= 0) return;
        if (g_win2) SDL_GL_MakeCurrent(g_win, g_glctx);           /* (two windows: the main one) */
        GlPresent v; canvas_layout(&v, w, h); v.again = 1;       /* drawn again (not shown), as in a bug report */
        gl_present(&v);
        rgb = gl_read_window(w, h);
    } else if (g_ren) {
        SDL_GetRendererOutputSize(g_ren, &w, &h);
        if (w <= 0 || h <= 0) return;
        rgb = malloc((size_t)w * h * 3);
        if (rgb && SDL_RenderReadPixels(g_ren, NULL, SDL_PIXELFORMAT_RGB24, rgb, w * 3) != 0) { free(rgb); rgb = NULL; }
    }
    if (!rgb) return;
#ifdef _WIN32
    _mkdir("screenshots");
#else
    mkdir("screenshots", 0755);
#endif
    time_t now = time(NULL); struct tm* t = localtime(&now);
    char base[64], path[96];
    snprintf(base, sizeof base, "screenshots/dqix-%04d-%02d-%02d-%02d%02d%02d", t->tm_year + 1900, t->tm_mon + 1, t->tm_mday,
             t->tm_hour, t->tm_min, t->tm_sec);
    snprintf(path, sizeof path, "%s.png", base);
    for (int k = 2; k < 100; k++) {                              /* more than one in the same second */
        FILE* f = fopen(path, "rb"); if (!f) break; fclose(f);
        snprintf(path, sizeof path, "%s-%d.png", base, k);
    }
    if (stbi_write_png(path, w, h, 3, rgb, w * 3)) { fprintf(stderr, "screenshot: %s\n", path); notice("Screenshot saved: %s", path); }
    else notice("The screenshot couldn't be saved (%s)", path);
    free(rgb);
}

/* tests: DQIX_MEMFIND="frame,hex,hex...": at that frame, the main RAM / DTCM
 * addresses holding each 32-bit value, and the projection matrix */
static void memfind_hook(void) {
    static long long at = -2; static unsigned vals[8]; static int nv;
    if (at == -2) {
        at = -1; const char* e = getenv("DQIX_MEMFIND");
        if (e) { at = atoll(e); const char* c = e; while ((c = strchr(c, ',')) && nv < 8) { c++; vals[nv++] = (unsigned)strtoul(c, NULL, 16); } }
    }
    {   /* DQIX_RAMDUMP=frame[,frame...]: the main RAM to ram<frame>.bin (tests) */
        static char rl[400]; static int ri;
        if (!ri) { ri = 1; const char* e = getenv("DQIX_RAMDUMP"); if (e) snprintf(rl, sizeof rl, ",%s,", e); }
        char key[32]; snprintf(key, sizeof key, ",%llu,", (unsigned long long)g_frame);
        if (rl[0] && strstr(rl, key)) {
            char path[64]; snprintf(path, sizeof path, "ram%llu.bin", (unsigned long long)g_frame);
            FILE* f = fopen(path, "wb"); if (f) { fwrite(g_main_ram, 1, MAIN_RAM_SIZE, f); fclose(f); }
        }
    }
    if (at < 0 || g_frame != (uint64_t)at) return;
    extern void gpu3d_debug_proj(void);
    gpu3d_debug_proj();
    {   const char* d = getenv("DQIX_MEMDUMP");                  /* "addr,addr,...": 0x20 bytes before and after each */
        while (d && *d) { uint32_t a = (uint32_t)strtoul(d, NULL, 16) & 0x3FFFFC;
            fprintf(stderr, "dump %08x:", 0x02000000u + a - 0x20); for (int i = -8; i < 8; i++) { uint32_t v; memcpy(&v, g_main_ram + a + i * 4, 4); fprintf(stderr, " %08x", v); } fprintf(stderr, "\n");
            d = strchr(d, ','); if (d) d++; } }
    for (int k = 0; k < nv; k++) {
        int n = 0;
        for (uint32_t a = 0; a + 4 <= MAIN_RAM_SIZE && n < 200; a += 2) { uint32_t v; memcpy(&v, g_main_ram + a, 4); if (v == vals[k]) { fprintf(stderr, "memfind %08x at %08x\n", vals[k], 0x02000000u + a); n++; } }
        for (uint32_t a = 0; a + 4 <= DTCM_SIZE; a += 2) { uint32_t v; memcpy(&v, g_dtcm + a, 4); if (v == vals[k]) fprintf(stderr, "memfind %08x at dtcm+%04x\n", vals[k], a); }
    }
}

static void do_action(int id);
static uint64_t g_test_click_until; static int g_test_cx, g_test_cy;   /* (tests: a click, below) */
/* tests: DQIX_TEST_ACTIONS="frame:menu id;frame:resize:w:h;frame:click:x:y;...": menu actions, window resizes and mouse clicks at given frames */
static void test_actions_hook(void) {
    static const char* e = (const char*)-1; if (e == (const char*)-1) e = getenv("DQIX_TEST_ACTIONS");
    static uint64_t done = ~0ull;                                 /* (once per frame: an action that waits inside, like a question, draws frames itself) */
    if (!e || done == g_frame) return;
    done = g_frame;
    for (const char* c = e; c && *c; ) {
        unsigned long long f = strtoull(c, NULL, 10); const char* a = strchr(c, ':');
        if (a && f == g_frame) {
            int w, h;
            if (!strncmp(a + 1, "resize:", 7) && sscanf(a + 8, "%d:%d", &w, &h) == 2) SDL_SetWindowSize(g_win, w, h);
            else if (!strncmp(a + 1, "click:", 6) && sscanf(a + 7, "%d:%d", &w, &h) == 2) {   /* the mouse held there (window pixels) for 6 frames */
                g_test_click_until = g_frame + 6; g_test_cx = w; g_test_cy = h;
            }
            else do_action(atoi(a + 1));
        }
        c = strchr(c, ';'); if (c) c++;
    }
}

/* tests: DQIX_TEST_PAD="ms:button:hold_ms;..." a virtual controller (SDL's), its buttons pressed
 * then (SDL_CONTROLLER_BUTTON_*: 0 A, 1 B, 11 up, 12 down, 13 left, 14 right) */
static void test_pad_hook(void) {
    static const char* e = (const char*)-1; static SDL_Joystick* vj; static int ups[32]; static Uint32 up_at[32];
    if (e == (const char*)-1) {
        e = getenv("DQIX_TEST_PAD");
        if (e) {
            int idx = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0);
            if (idx >= 0) { vj = SDL_JoystickOpen(idx); if (!g_pad && SDL_IsGameController(idx)) g_pad = SDL_GameControllerOpen(idx); }
        }
    }
    { static int clip; const char* c = getenv("DQIX_TEST_CLIP"); if (c && !clip && g_win) { clip = 1; SDL_SetClipboardText(c); } }
    {   /* tests: DQIX_TEST_KEYS="ms:scancode;..." real key presses (down then up) into the window's events */
        static const char* k = (const char*)-1; static const char* p;
        if (k == (const char*)-1) { k = getenv("DQIX_TEST_KEYS"); p = k; }
        while (p && *p && g_win) {
            unsigned at = (unsigned)atoi(p); if (SDL_GetTicks() < at) break;
            const char* c = strchr(p, ':'); int sc = c ? atoi(c + 1) : 0;
            SDL_Event e; memset(&e, 0, sizeof e);
            e.type = SDL_KEYDOWN; e.key.windowID = SDL_GetWindowID(g_win); e.key.state = SDL_PRESSED;
            e.key.keysym.scancode = (SDL_Scancode)sc; e.key.keysym.sym = SDL_GetKeyFromScancode((SDL_Scancode)sc);
            SDL_PushEvent(&e); e.type = SDL_KEYUP; e.key.state = SDL_RELEASED; SDL_PushEvent(&e);
            fprintf(stderr, "testkey %d at %u\n", sc, SDL_GetTicks());
            p = strchr(p, ';'); if (p) p++;
        }
    }
    if (!e || !vj) return;
    Uint32 now = SDL_GetTicks();
    for (int i = 0; i < 32; i++) if (ups[i] && now >= up_at[i]) { SDL_JoystickSetVirtualButton(vj, i, 0); ups[i] = 0; }
    static const char* p; if (!p) p = e;
    while (p && *p) {
        unsigned at = (unsigned)atoi(p); if (now < at) break;
        int b = 0, hold = 100; const char* c = strchr(p, ':'); if (c) sscanf(c + 1, "%d:%d", &b, &hold);
        if (b >= 0 && b < 32) { SDL_JoystickSetVirtualButton(vj, b, 1); ups[b] = 1; up_at[b] = now + (Uint32)hold; }
        p = strchr(p, ';'); if (p) p++;
    }
}

static char g_report_shot_dir[300];                              /* (below: report_window_shot) */
static char g_report_shot_file[64];
static int to_touch_in(SDL_Window* win, int wx, int wy, int* tx, int* ty, int clamp);
static void test_hooks(void) {
    test_pad_hook();
    {   /* tests: DQIX_TEST_TOUCHMAP="frame:x:y;..." where window point x, y touches the DS (stderr) */
        const char* e = getenv("DQIX_TEST_TOUCHMAP");
        for (const char* c = e; c && *c; ) {
            unsigned long long f = strtoull(c, NULL, 10); int x = 0, y = 0; const char* a = strchr(c, ':');
            if (a && f == g_frame && sscanf(a + 1, "%d:%d", &x, &y) == 2) {
                int tx = -1, ty = -1, ok = to_touch_in(g_win, x, y, &tx, &ty, 0);
                fprintf(stderr, "touchmap f%llu (%d,%d) -> %s %d,%d\n", f, x, y, ok ? "touch" : "none", tx, ty);
            }
            c = strchr(c, ';'); if (c) c++;
        }
    }
    memfind_hook();
    test_actions_hook();
    {   static int told;                                         /* once: an old transmog.ini became outfits */
        if (!told && g_frame > 120 && g_gl && g_win && !g_hidden) { told = 1; transmog_converted_message(); }
    }
    static long long report_at = -2;
    if (report_at == -2) { const char* e = getenv("DQIX_REPORT_AT"); report_at = e ? atoll(e) : -1; }
    if (report_at >= 0 && g_frame == (uint64_t)report_at) report_write("DQIX_REPORT_AT (test)");
    static long long shot_at = -2;
    if (shot_at == -2) { const char* e = getenv("DQIX_SHOT_AT"); shot_at = e ? atoll(e) : -1; }
    if (g_shot_req || (shot_at >= 0 && g_frame == (uint64_t)shot_at)) { save_screenshot(); g_shot_req = 0; }
    /* DQIX_WINSHOTS="dir,frame,frame,...": the window as shown (like a report's
     * window.png) at those frames, as dir/f<frame>.png (tests: replaying reports) */
    static char ws_dir[300]; static long long ws_at[256]; static int ws_n = -1;
    if (ws_n < 0) {
        ws_n = 0;
        const char* e = getenv("DQIX_WINSHOTS");
        if (e) {
            const char* c = strchr(e, ',');
            size_t n = c ? (size_t)(c - e) : strlen(e); if (n >= sizeof ws_dir) n = sizeof ws_dir - 1;
            memcpy(ws_dir, e, n); ws_dir[n] = 0;
            while (c && ws_n < 256) { ws_at[ws_n++] = atoll(c + 1); c = strchr(c + 1, ','); }
        }
    }
    for (int i = 0; i < ws_n; i++) if (g_frame == (uint64_t)ws_at[i]) {
        snprintf(g_report_shot_dir, sizeof g_report_shot_dir, "%s", ws_dir);
        snprintf(g_report_shot_file, sizeof g_report_shot_file, "f%06lld.png", ws_at[i]);
    }
}

/* DQIX_GL_DUMP="dir,every": write the GL-composed screens (256x384) like DQIX_DUMP (tests) */
static void gl_dump_hook(void) {
    static int every = -1; static char dir[400];
    if (every < 0) {
        const char* e = getenv("DQIX_GL_DUMP");
        every = 0;
        if (e) { const char* c = strchr(e, ','); size_t n = c ? (size_t)(c - e) : strlen(e); if (n >= sizeof dir) n = sizeof dir - 1; memcpy(dir, e, n); dir[n] = 0; every = c ? atoi(c + 1) : 60; }
    }
    if (every <= 0 || g_frame % (uint64_t)every) return;
    char path[600]; snprintf(path, sizeof path, "%s/f%06llu.ppm", dir, (unsigned long long)g_frame);
    FILE* f = fopen(path, "wb");
    if (!f) return;
    if (getenv("DQIX_GL_DUMP_FULL")) {                       /* at the rendering resolution */
        int w, h; uint8_t* rgb = gl_read_full(&w, &h);
        fprintf(f, "P6\n%d %d\n255\n", w, h);
        fwrite(rgb, 1, (size_t)w * h * 3, f);
        free(rgb);
    } else {                                                 /* native 256x384, for comparisons */
        static uint32_t scr[2][256 * 192];
        gl_read_screens(scr);
        fprintf(f, "P6\n256 384\n255\n");
        for (int sc = 0; sc < 2; sc++) for (int i = 0; i < 256 * 192; i++) { uint32_t c = scr[sc][i]; uint8_t rgb[3] = { (uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c }; fwrite(rgb, 1, 3, f); }
    }
    fclose(f);
}

/* ---------------------------------------------------------------- frame timings (for bug reports) */
#define PERF_N 1800                                          /* the last 30 seconds */
typedef struct { uint64_t frame; float busy, gl, upload, present, wait, d2; int uploads, polys, audio_ms; uint8_t fast; } PerfRec;
static PerfRec g_perf[PERF_N];
static unsigned g_perf_pos;
static uint64_t g_perf_end;                                  /* end of the previous frame (after pacing) */
static double ticks_ms(uint64_t t) { return (double)t * 1000.0 / (double)g_perf_freq; }

static void perf_write(FILE* f) {
    fprintf(f, "mode: %s\n", g_classic ? "classic (DS 3D renderer)" : "enhanced (3D on the GPU)");
    fprintf(f, "renderer: %s\n", g_gl ? gl_renderer_name() : "software (no OpenGL 3.3)");
    if (g_gl && !g_classic) fprintf(f, "3D resolution: %dx\n", gl_render_scale());
    fprintf(f, "audio: %s\n\n", g_audio ? "on" : "off");
    fprintf(f, "Per frame, in ms. A frame must take under 16.7 ms in total (busy + present) to keep full speed.\n");
    fprintf(f, "busy = all work for the frame: game = game code, 2d = 2D layers, gl = 3D on the GPU, upload = new textures (inside gl),\n");
    fprintf(f, "present = showing the frame, wait = idle time to keep the pace, audio = sound queued.\n\n");
    unsigned n = g_perf_pos < PERF_N ? g_perf_pos : PERF_N - 1;     /* the slot at g_perf_pos is the frame in progress */
    unsigned slow = 0; double worst = 0; uint64_t worst_f = 0;
    for (unsigned k = n; k > 0; k--) {
        const PerfRec* r = &g_perf[(g_perf_pos - k) % PERF_N];
        double t = r->busy + r->present;
        if (t > 16.7) slow++;
        if (t > worst) { worst = t; worst_f = r->frame; }
    }
    fprintf(f, "frames: %u, over 16.7 ms: %u, worst %.1f ms at frame %llu\n\n", n, slow, worst, (unsigned long long)worst_f);
    fprintf(f, "  frame    busy    game      2d      gl  upload (n)   polys  present    wait  audio\n");
    for (unsigned k = n; k > 0; k--) {
        const PerfRec* r = &g_perf[(g_perf_pos - k) % PERF_N];
        fprintf(f, "%7llu %7.1f %7.1f %7.1f %7.1f %7.1f (%3d) %6d %8.1f %7.1f %6d%s%s\n", (unsigned long long)r->frame, r->busy,
                r->busy - r->d2 - r->gl, r->d2, r->gl, r->upload, r->uploads,
                r->polys, r->present, r->wait, r->audio_ms, r->fast ? " fast" : "", r->busy + r->present > 16.7 ? "  <-- slow" : "");
    }
}

/* A bug report also keeps the window as it looked (window.png, at most 1920
 * pixels wide): the DS screens alone (screenshot.bmp) don't show the layout,
 * widescreen's sides or the scaling (GitHub #18). */
static char g_report_shot_dir[300];
static char g_report_shot_file[64] = "window.png";              /* (tests: DQIX_WINSHOTS names them by frame) */
static void report_window_shot(int w, int h) {
    if (!g_report_shot_dir[0] || w <= 0 || h <= 0) return;
    uint8_t* rgb = gl_read_window(w, h);
    int k = (w + 1919) / 1920; if (k < 1) k = 1;
    int ow = w / k, oh = h / k;
    uint8_t* out = malloc((size_t)ow * oh * 3);
    if (out) {
        for (int y = 0; y < oh; y++) for (int x = 0; x < ow; x++) for (int c = 0; c < 3; c++) {
            unsigned sum = 0;
            for (int j = 0; j < k; j++) for (int i = 0; i < k; i++) sum += rgb[((size_t)(y * k + j) * w + (x * k + i)) * 3 + c];
            out[((size_t)y * ow + x) * 3 + c] = (uint8_t)(sum / (unsigned)(k * k));
        }
        char path[400]; snprintf(path, sizeof path, "%s/%s", g_report_shot_dir, g_report_shot_file);
        stbi_write_png(path, ow, oh, 3, out, ow * 3);
        free(out);
    }
    free(rgb);
    g_report_shot_dir[0] = 0;
}

/* ... and the display settings (display.txt): the settings that change what
 * is on screen, nothing personal (no names, addresses or Wi-Fi ID). */
static void settings_save(void);
static void report_display(const char* dir) {
    static const char* KEEP[] = { "mode", "render_scale", "smooth_textures", "outlines", "soft_shadows", "smooth_shading", "hd_text", "widescreen_popout", "window_scale", "layout",
        "single_screen", "small_screen_corner", "small_screen_size", "small_screen_hidden", "small_screen_opacity", "swap_screens",
        "second_window", "second_window_fullscreen", "walk_any_direction", "fullscreen", "dslite_filter", "lcd_colors", "pixel_grid",
        "motion_blur", "backlight", "screen_gap", "console", "integer_scaling", "actual_size" };
    char path[400]; snprintf(path, sizeof path, "%s/display.txt", dir);
    FILE* out = fopen(path, "w");
    if (!out) return;
    if (g_win) {
        int w, h, dw, dh; SDL_GetWindowSize(g_win, &w, &h); SDL_GL_GetDrawableSize(g_win, &dw, &dh);
        SDL_DisplayMode m; int disp = SDL_GetWindowDisplayIndex(g_win);
        if (disp < 0 || SDL_GetCurrentDisplayMode(disp, &m) != 0) m.w = m.h = 0;
        fprintf(out, "window: %dx%d (drawn at %dx%d)%s, display %dx%d, renderer %s\n", w, h, dw, dh, g_fullscreen ? " fullscreen" : "",
                m.w, m.h, g_gl ? "OpenGL" : "software");
    }
    settings_save();
    FILE* in = fopen("settings.ini", "r");
    char line[400];
    while (in && fgets(line, sizeof line, in)) {
        if (line[0] == '#') continue;
        char key[64]; if (sscanf(line, " %63[a-z_0-9]", key) != 1) continue;
        for (size_t i = 0; i < sizeof KEEP / sizeof KEEP[0]; i++) if (!strcmp(key, KEEP[i])) { fputs(line, out); break; }
    }
    if (in) fclose(in);
    fclose(out);
}

/* DQIX_WINSHOT_AT=frame[,frame...]: save the whole window as shown (tests) */
static void window_shot_hook(int w, int h, int second) {
    static char list[20000]; static int init;
    if (!init) { init = 1; const char* e = getenv("DQIX_WINSHOT_AT"); if (e) snprintf(list, sizeof list, ",%s,", e); }
    if (!list[0]) return;
    char key[32]; snprintf(key, sizeof key, ",%llu,", (unsigned long long)g_frame);
    if (!strstr(list, key)) return;
    uint8_t* rgb = gl_read_window(w, h);
    char path[64]; snprintf(path, sizeof path, second ? "win%06llu_2.ppm" : "win%06llu.ppm", (unsigned long long)g_frame);
    FILE* f = fopen(path, "wb");
    if (f) { fprintf(f, "P6\n%d %d\n255\n", w, h); fwrite(rgb, 1, (size_t)w * h * 3, f); fclose(f); }
    free(rgb);
}

/* Widescreen: is there 2D (a menu, the title) where the small screen sits on
 * the big one? Then slide to the corner layout, and back when it's only the
 * field again. From the 3D screen's last picture: pixels where no 2D layer
 * covers the 3D are the field. */
extern uint8_t g_comp_info[256 * 192 * 4];
extern int g_comp_has3d;
extern uint32_t g_engine_out[2][256 * 192];
static void wide_update(int a_on_top) {
    if (!g_wide || g_wide_pop) { g_wide_mix = 1.0f; if (!g_wide) return; }
    int side = 0, which = gl_wide_shown(&side);
    {   /* the small screen: the one without the 3D (engine B), or the top one */
        int small_top = which != 0;
        int eng = small_top == a_on_top ? 0 : 1;
        const uint32_t* px = g_engine_out[eng];
        int blank = 1;
        for (int i = 0; i < 256 * 192 && blank; i += 7) if (px[i] & 0xFFFFFF) blank = 0;
        g_small_blank = blank;
    }
    int covered = 1;
    if (which == 0) covered = 0;                                  /* 3D on the top screen: no sliding */
    else if (which == 1 && g_comp_has3d) {
        int n2d = 0, n = 0;
        for (int y = 2; y < 66; y += 2)
            for (int x = 0; x < 46; x += 2) { n++; if ((g_comp_info[(y * 256 + x) * 4] & 3) == 0) n2d++; }
        covered = n2d * 20 > n;                                   /* more than 5% */
    }
    static int frames;                                            /* how long it has been like this */
    static int last = -1;
    if (covered != last) { last = covered; frames = 0; } else frames++;
    float target = g_wide_mix;
    if (covered && frames >= 1) target = 0.0f;                   /* make room quickly */
    if (!covered && frames >= 20) target = 1.0f;                  /* back to wide once it stays clear */
    float step = 1.0f / 12.0f;
    if (g_wide_mix < target) g_wide_mix = fminf(target, g_wide_mix + step);
    else if (g_wide_mix > target) g_wide_mix = fmaxf(target, g_wide_mix - step);
}

/* The main menu's art (backdrops/menu*.png, made for it, one for each time of day the
 * menu's picture is shown at): the two screens stacked in its middle, at its height; the
 * rest of it fills the window beside them. Which one, and whether any: each image's
 * colours next to the screens against the screens' own edge colours, at the brightness
 * that fits best. The game fades its screens in and out (one after the other): the art
 * beside each goes with it, frame by frame. Another picture (character creation): none.
 * DQIX_NO_BACKDROP (tests): never. */
#define BD_MAX GL_MAX_BACKDROPS
#define BD_MENU 5                                                 /* the main menu's slots; then the screens of their own (PLAIN_ARTS) */
static uint8_t g_bd_sig[BD_MAX][2][96][3];                        /* their colours by the left and right edge, every 4th DS row */
static void menu_backdrop_load(void) {
    g_bd_n = 0;
    if (getenv("DQIX_NO_BACKDROP")) return;
    static const char* const NAMES[BD_MENU] = { "menu.png", "menu-2.png", "menu-3.png", "menu-4.png", "menu-5.png" };   /* (the last slots: PLAIN_ARTS) */
    for (int f = 0; f < BD_MENU; f++) {
        char path[64]; snprintf(path, sizeof path, "backdrops/%s", NAMES[f]);
        int w, h, n;
        uint8_t* px = stbi_load(path, &w, &h, &n, 4);
        if (!px) continue;
        float k = (float)h / 384.0f, x0 = ((float)w - 256 * k) / 2;
        if (x0 < 4 || (g_bd_n && (w != g_bd_w || h != g_bd_h))) { stbi_image_free(px); continue; }   /* (all the same size) */
        for (int i = 0; i < 96; i++)
            for (int sdx = 0; sdx < 2; sdx++) {
                int y = (int)((i * 4 + 2) * k), x = sdx ? (int)(x0 + 256 * k) + 2 : (int)x0 - 3;
                for (int c = 0; c < 3; c++) {
                    int t = 0;
                    for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
                        int yy = y + dy < 0 ? 0 : y + dy >= h ? h - 1 : y + dy, xx = x + dx < 0 ? 0 : x + dx >= w ? w - 1 : x + dx;
                        t += px[((size_t)yy * w + xx) * 4 + c];
                    }
                    g_bd_sig[g_bd_n][sdx][i][c] = (uint8_t)(t / 9);
                }
            }
        gl_set_backdrop(g_bd_n, px, w, h);
        stbi_image_free(px);
        g_bd_w_of[g_bd_n] = w; g_bd_h_of[g_bd_n] = h;
        g_bd_w = w; g_bd_h = h; g_bd_n++;
    }
}
/* one screen (h: 0 top, 1 bottom) against image b: the brightness that fits best and the
 * median difference at it (against the colours' own brightness: a few rows of detail don't count) */
/* a screen pixel as shown: where its engine's 3D shows, the picture holds it before the master
 * brightness (the shader applies that to the 3D), so it is applied here the same way */
static uint32_t shown_px(uint32_t c, int is3d, uint16_t mb) {
    if (!is3d) return c;
    int mode = mb >> 14, f = mb & 31; if (f > 16) f = 16;
    if (mode != 1 && mode != 2) return c;
    uint32_t o = 0;
    for (int sh = 0; sh <= 16; sh += 8) {
        int v = (int)((c >> sh) & 255);
        v = mode == 2 ? v - v * f / 16 : v + (255 - v) * f / 16;
        o |= (uint32_t)v << sh;
    }
    return o;
}
static void menu_backdrop_fit(int b, int h, const uint32_t* scr, const uint8_t* info3d, uint16_t mb, double* gain, double* off, float* med) {
    /* the screen as shown = gain * the art + off (a fade to black: off 0; to white: off up to 255),
     * from the edge pixels the 2D draws (the pictures hold the game's fades, master brightness
     * included; where 3D shows, they hold what is under it) */
    double sv = 0, sc = 0, svv = 0, svc = 0, n = 0; int cv[48][2][3], use[48][2];
    for (int i = 0; i < 48; i++) for (int sdx = 0; sdx < 2; sdx++) {
        int x = sdx ? 255 : 0, y = i * 4 + 2;
        use[i][sdx] = 1;
        uint32_t c = shown_px(scr[y * 256 + x], info3d && (info3d[(y * 256 + x) * 4] & 3), mb);
        for (int ch = 0; ch < 3; ch++) {
            cv[i][sdx][ch] = (int)((c >> (16 - 8 * ch)) & 255);
            if (!use[i][sdx]) continue;
            double v = g_bd_sig[b][sdx][h * 48 + i][ch], cc = cv[i][sdx][ch];
            sv += v; sc += cc; svv += v * v; svc += v * cc; n++;
        }
    }
    /* two fits: a plain scale (a fade to black), and scale + offset (a fade to white); the second
     * only when it fits clearly better (else the offset just soaks up a picture that doesn't fit) */
    double fg[2], fo[2]; float fm[2];
    double den = n * svv - sv * sv;
    fg[0] = svv > 0 ? svc / svv : 0; fo[0] = 0;
    fg[1] = n > 8 && den > 1e-6 ? (n * svc - sv * sc) / den : fg[0]; fo[1] = n > 8 ? (sc - fg[1] * sv) / n : 0;
    if (fo[1] < 0) { fg[1] = fg[0]; fo[1] = 0; }
    for (int f = 0; f < 2; f++) {
        float rel[96]; int nr = 0;
        for (int i = 0; i < 48; i++) for (int sdx = 0; sdx < 2; sdx++) {
            if (!use[i][sdx]) continue;
            double d = 0, bb = 6;
            for (int ch = 0; ch < 3; ch++) { double a = fg[f] * g_bd_sig[b][sdx][h * 48 + i][ch] + fo[f]; d += fabs(cv[i][sdx][ch] - a); bb += a; }
            float r = (float)(d / bb); int j = nr++ - 1;
            while (j >= 0 && rel[j] > r) { rel[j + 1] = rel[j]; j--; } rel[j + 1] = r;
        }
        fm[f] = nr ? rel[nr / 2] : 9;
    }
    int w = fo[1] > 10 && fm[1] < 0.6f * fm[0];
    *gain = fg[w]; *off = fo[w]; *med = fm[w];
}
/* both screens (nearly) black as shown, master brightness included */
static int screens_dark(int a_on_top) {
    for (int h = 0; h < 2; h++) {
        const uint32_t* scr = g_engine_out[(h == 0) == !!a_on_top ? 0 : 1];
        uint16_t mb; memcpy(&mb, &g_io[((h == 0) == !!a_on_top ? 0 : 0x1000) + 0x6C], 2);
        int f = (mb >> 14) == 2 ? (mb & 31) > 16 ? 16 : (mb & 31) : 0;
        for (int y = 4; y < 192; y += 12) for (int x = 4; x < 256; x += 12) {
            uint32_t c = scr[y * 256 + x];
            int m = (int)(c >> 16 & 255); if ((int)(c >> 8 & 255) > m) m = (int)(c >> 8 & 255); if ((int)(c & 255) > m) m = (int)(c & 255);
            if (m * (16 - f) / 16 > 24) return 0;
        }
    }
    return 1;
}
/* one screen as shown: nearly black (1), nearly white (2), or something to tell (0) */
static int screen_blank(const uint32_t* scr, int is_a, uint16_t mb) {
    extern uint8_t g_comp_info[256 * 192 * 4];
    int lo = 255, hi = 0;
    for (int y = 4; y < 192; y += 8) for (int x = 4; x < 256; x += 8) {
        uint32_t c = shown_px(scr[y * 256 + x], is_a && (g_comp_info[(y * 256 + x) * 4] & 3), mb);
        int m = (int)(c >> 16 & 255), n = m;
        for (int s = 8; s >= 0; s -= 8) { int v = (int)(c >> s & 255); if (v > m) m = v; if (v < n) n = v; }
        if (m > hi) hi = m; if (n < lo) lo = n;
    }
    return hi <= 20 ? 1 : lo >= 235 ? 2 : 0;
}
static void menu_backdrop_update(int a_on_top, int on, int lenient) {
    if (!on) { g_bd_cur = -1; g_bd_alpha = g_bd_alpha2[0] = g_bd_alpha2[1] = g_bd_white2[0] = g_bd_white2[1] = 0; return; }
    if (g_bd_n < 0) menu_backdrop_load();
    if (g_bd_n <= 0) return;
    extern uint8_t g_comp_info[256 * 192 * 4];
    const uint32_t* scr[2] = { g_engine_out[a_on_top ? 0 : 1], g_engine_out[a_on_top ? 1 : 0] };
    const uint8_t* info[2] = { a_on_top ? g_comp_info : NULL, a_on_top ? NULL : g_comp_info };   /* (engine A's: where its 3D shows) */
    uint16_t mbs[2]; memcpy(&mbs[0], &g_io[(a_on_top ? 0 : 0x1000) + 0x6C], 2); memcpy(&mbs[1], &g_io[(a_on_top ? 0x1000 : 0) + 0x6C], 2);
    double gain[2] = { 0, 0 }, off[2] = { 0, 0 }; float med[2] = { 9, 9 };
    if (g_bd_cur >= 0) {                                          /* the one shown: still the screens' picture? */
        int keep = 1;
        for (int h = 0; h < 2; h++) {
            menu_backdrop_fit(g_bd_cur, h, scr[h], info[h], mbs[h], &gain[h], &off[h], &med[h]);
            /* (nearly black or white as shown: nothing to tell. Not from the fit: another picture,
             *  dim, fits the art as faint too, and the art stayed over character creation fading in) */
            int faint = screen_blank(scr[h], info[h] != NULL, mbs[h]);
            if (!faint && (med[h] > 0.3f || gain[h] > 1.6)) keep = 0;
        }
        if (!keep) g_bd_cur = -1;
    }
    if (g_bd_cur < 0) {                                           /* which one fits (at least one screen a quarter shown) */
        float best = 9;
        for (int b = 0; b < g_bd_n; b++) {
            double gg[2], oo[2]; float mm[2]; int ok = 1, strong = 0;
            for (int h = 0; h < 2; h++) {                         /* (a screen still fading in: a rougher fit will do) */
                menu_backdrop_fit(b, h, scr[h], info[h], mbs[h], &gg[h], &oo[h], &mm[h]);
                if (gg[h] > 0.1 && gg[h] < 1.6 && mm[h] < 0.15f) strong++;
                else if (!(gg[h] <= 0.1 && mm[h] < 0.35f)) ok = 0;
            }
            /* with a save, the touch screen's Adventure Log and menu windows cover much of its edges: one
             * screen fitting almost exactly, the other roughly, is the main menu too */
            int exact = (gg[0] > 0.1 && gg[0] < 1.6 && mm[0] < 0.05f && mm[1] < 0.5f) || (gg[1] > 0.1 && gg[1] < 1.6 && mm[1] < 0.05f && mm[0] < 0.5f);
            if (exact) { ok = 1; if (!strong) strong = 1; }
            if (!strong || (!lenient && strong < 2 && !exact)) ok = 0;   /* (one screen alone: only from the title or the menu) */
            if (ok && mm[0] + mm[1] < best) { best = mm[0] + mm[1]; g_bd_cur = b; for (int h = 0; h < 2; h++) { gain[h] = gg[h]; off[h] = oo[h]; med[h] = mm[h]; } }
        }
    }
    {   static int lg = -1, was = -2; if (lg < 0) lg = getenv("DQIX_MAPLOG") != NULL;   /* tests */
        if (lg && g_bd_cur != was) { was = g_bd_cur; fprintf(stderr, "backdrop f%llu %d (off by %.2f/%.2f, brightness %.2f/%.2f)\n", (unsigned long long)g_frame, g_bd_cur, med[0], med[1], gain[0], gain[1]); } }
    /* one screen fits closely and the other only loosely (with a save, the Adventure Log and the menu cover the
     * touch screen's edges, which reads as darker): the close one's brightness for both, as the game fades them together */
    for (int h = 0; h < 2; h++)
        if (g_bd_cur >= 0 && med[h] < 0.05f && med[1 - h] > 0.12f && gain[h] > 0.1) { gain[1 - h] = gain[h]; off[1 - h] = off[h]; }
    /* the art beside each screen as that screen is shown this frame (the art matches it at full brightness) */
    for (int h = 0; h < 2; h++) {
        g_bd_alpha2[h] = g_bd_cur < 0 ? 0 : (float)fmax(0.0, fmin(1.0, gain[h]));
        g_bd_white2[h] = g_bd_cur < 0 ? 0 : (float)fmax(0.0, fmin(1.0, off[h] / 255.0));
    }
    g_bd_alpha = fmaxf(g_bd_alpha2[0], g_bd_alpha2[1]); g_bd_white = fmaxf(g_bd_white2[0], g_bd_white2[1]);
}

/* Character creation (and any screen the game shows 4:3 at the right, black beside it, in
 * dynamic widescreen): backdrops/chargen.png, its height the screen's, the screen at its right
 * end, fills the window to the left of it (the small screen stays over it). Shown while the
 * screen's left edge fits it, as bright as that edge, frame by frame (as the main menu's). */
#define N_PLAIN 2                                                 /* (BD_MENU + N_PLAIN <= BD_MAX) */
static const char* const PLAIN_ARTS[N_PLAIN] = { "chargen.png", "equip.png" };   /* character creation; Equip (its list and its items) */
static uint8_t g_cg_sig[N_PLAIN][96][3];                          /* their colours by the screen's left edge, every 2nd DS row */
static int g_cg_slot = -2;                                        /* -2: not loaded yet; then: loaded (each slot BD_MENU + i, if g_cg_have[i]) */
static int g_cg_have[N_PLAIN];
static void chargen_load(void) {
    g_cg_slot = -1;
    if (getenv("DQIX_NO_BACKDROP")) return;
    for (int a = 0; a < N_PLAIN; a++) {
        char path[64]; snprintf(path, sizeof path, "backdrops/%s", PLAIN_ARTS[a]);
        int w, h, n;
        uint8_t* px = stbi_load(path, &w, &h, &n, 4);
        if (!px) continue;
        float k = (float)h / 192.0f; int x = (int)((float)w - 256 * k) - 3;
        if (x < 4) { stbi_image_free(px); continue; }
        for (int i = 0; i < 96; i++) {
            int y = (int)((i * 2 + 1) * k);
            for (int c = 0; c < 3; c++) {
                int t = 0;
                for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
                    int yy = y + dy < 0 ? 0 : y + dy >= h ? h - 1 : y + dy;
                    t += px[((size_t)yy * w + x + dx) * 4 + c];
                }
                g_cg_sig[a][i][c] = (uint8_t)(t / 9);
            }
        }
        int slot = BD_MENU + a;
        gl_set_backdrop(slot, px, w, h);
        g_bd_w_of[slot] = w; g_bd_h_of[slot] = h;
        g_cg_have[a] = 1; g_cg_slot = 0;
        stbi_image_free(px);
    }
}
/* Equip: is the item's panel on the other screen (the parchment between its name and its
 * description, by its hue, so also while it fades in and out) */
static void equip_panel_update(int eng) {
    g_eq_panel = g_eq_screen = 0;
    g_eq_slot = BD_MENU + 1;
    if (g_cg_cur != g_eq_slot) return;
    {   /* only Equip: its name and level bar under the hero (dark blue, rows 164-172 of the big screen). Battle
         * Records and the story so far share its parchment, but not this (their top screens aren't its panel) */
        static int was;
        const uint32_t* bp = g_engine_out[eng ^ 1]; int navy = 0, lit = 0;
        for (int y = 164; y < 173; y++) for (int x = 10; x < 110; x++) {
            uint32_t c = bp[y * 256 + x]; int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
            navy += b >= 12 && b > r + 12 && g > r + 6 && b > g;
            lit += r + g + b > 60;
        }
        int keep = was && lit < 100;                                /* (fading out, too dark to tell: still Equip) */
        was = navy >= 600 || keep;
        if (!was) return;
        g_eq_screen = 1;
    }
    const uint32_t* px = g_engine_out[eng];
    int tan = 0;
    for (int y = 26; y < 28; y++) for (int x = 20; x < 170; x++) {
        uint32_t c = px[y * 256 + x]; int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
        tan += r >= 20 && r >= g && r * 2 > b * 3 + 12 && g * 5 > b * 6;   /* the parchment's hue, at any brightness (it fades in and out) */
    }
    g_eq_panel = tan >= 200;
}
static void chargen_update(int a_on_top) {
    int on = g_gl && g_wide && g_wide_dyn && !g_wide_pop && !g_classic && !g_side_by_side && !(g_two && !g_single) && g_big_plain && !g_menu_on && !g_title_on;
    if (!on) { g_cg_cur = -1; g_cg_chargen = 0; return; }
    if (g_cg_slot == -2) chargen_load();
    if (g_cg_slot < 0) return;
    int eng = g_big_top == !!a_on_top ? 0 : 1;                    /* the big screen's engine */
    extern uint8_t g_comp_info[256 * 192 * 4];
    const uint32_t* scr = g_engine_out[eng];
    /* the screen as shown = gain * the art + off, from its left edge's 2D pixels (as menu_backdrop_fit) */
    int cv[96][3], use[96];
    uint16_t mb; memcpy(&mb, &g_io[(eng ? 0x1000 : 0) + 0x6C], 2);
    for (int i = 0; i < 96; i++) {
        int y = i * 2 + 1;
        use[i] = 1;
        uint32_t c = shown_px(scr[y * 256], eng == 0 && (g_comp_info[(y * 256) * 4] & 3), mb);
        for (int ch = 0; ch < 3; ch++) {
            cv[i][ch] = (int)((c >> (16 - 8 * ch)) & 255);
        }
    }
    double gain = 0, off = 0; float med = 9, best_score = 9; int best = -1;
    for (int a = 0; a < N_PLAIN; a++) {                           /* each art: the fit; the one that fits best */
        if (!g_cg_have[a]) continue;
        double sv = 0, sc = 0, svv = 0, svc = 0, n = 0;
        for (int i = 0; i < 96; i++) for (int ch = 0; ch < 3; ch++) {
            if (!use[i]) continue;
            double v = g_cg_sig[a][i][ch], cc = cv[i][ch];
            sv += v; sc += cc; svv += v * v; svc += v * cc; n++;
        }
        double fg[2], fo[2]; float fm[2], den = (float)(n * svv - sv * sv);   /* (scale; scale + offset only when clearly better: as menu_backdrop_fit) */
        fg[0] = svv > 0 ? svc / svv : 0; fo[0] = 0;
        fg[1] = n > 8 && den > 1e-6f ? (n * svc - sv * sc) / den : fg[0]; fo[1] = n > 8 ? (sc - fg[1] * sv) / n : 0;
        if (fo[1] < 0) { fg[1] = fg[0]; fo[1] = 0; }
        for (int f = 0; f < 2; f++) {
            float rel[96]; int nr = 0;
            for (int i = 0; i < 96; i++) {
                if (!use[i]) continue;
                double d = 0, bb = 6;
                for (int ch = 0; ch < 3; ch++) { double q = fg[f] * g_cg_sig[a][i][ch] + fo[f]; d += fabs(cv[i][ch] - q); bb += q; }
                float r = (float)(d / bb); int j = nr++ - 1;
                while (j >= 0 && rel[j] > r) { rel[j + 1] = rel[j]; j--; } rel[j + 1] = r;
            }
            fm[f] = nr ? rel[nr / 2] : 9;
        }
        int wf = fo[1] > 10 && fm[1] < 0.6f * fm[0];
        int cur = g_cg_cur == BD_MENU + a;                        /* (the one shown keeps its place unless another fits clearly better) */
        float score = fm[wf] * (cur ? 0.8f : 1.0f);
        if (best < 0 || score < best_score) { best = a; best_score = score; gain = fg[wf]; off = fo[wf]; med = fm[wf]; }
    }
    if (best < 0) { g_cg_cur = -1; g_cg_chargen = 0; return; }
    int faint = screen_blank(scr, eng == 0, mb);                  /* (as the main menu's) */
    if (g_cg_cur >= 0) { if (!faint && (med > 0.3f || gain > 1.6)) g_cg_cur = -1; else if (!faint) g_cg_cur = BD_MENU + best; }   /* (faint: any art fits; the one shown stays) */
    else if (gain > 0.1 && gain < 1.6 && med < 0.15f) g_cg_cur = BD_MENU + best;   /* (from early in a fade in) */
    g_cg_chargen = g_cg_cur == BD_MENU;
    {   static int lg = -1, was = -2; if (lg < 0) lg = getenv("DQIX_MAPLOG") != NULL;   /* tests */
        if (lg && g_cg_cur != was) { was = g_cg_cur; fprintf(stderr, "screen art f%llu %d (off by %.2f, brightness %.2f)\n", (unsigned long long)g_frame, g_cg_cur, med, gain); } }
    equip_panel_update(eng ? 0 : 1);
    g_bd_alpha2[0] = g_bd_alpha2[1] = g_bd_alpha = g_cg_cur < 0 ? 0 : (float)fmax(0.0, fmin(1.0, gain));
    g_bd_white2[0] = g_bd_white2[1] = g_bd_white = g_cg_cur < 0 ? 0 : (float)fmax(0.0, fmin(1.0, off / 255.0));
}

/* Dynamic widescreen, the title screen: its movie plays on the top screen and the
 * bottom one is black but for "Begin your adventure" and START. The top screen is
 * shown as big as the window allows and of the bottom one only that band (before it
 * shows up, during the opening's credits: the top screen alone). The band is every
 * row seen with something in the last 150 frames (so it doesn't jump about); once the bottom screen
 * has more (the adventure log after START), the usual layout is back.
 * Starts after 20 frames like that, ends at once; the band grows over a few frames. */
/* Dynamic widescreen, the companies' logos at the start (and again when the title
 * screen starts over): the two screens side by side, the same size, like a modern
 * game's logos; the window around them in the colour of each screen's edge (white
 * with the logos, following the fades; gl_render.c, edgecol). While the game's logo
 * overlay (20) is in, before the title's (16). */
/* Dynamic widescreen, character creation: its touch screen taken apart into a
 * screen of its own around the hero (canvas_layout_for): the steps' numbers and
 * name in the top left, the step's own panel under them, the buttons' hints at
 * the bottom; the name's keyboard big in the middle, see-through; the question
 * at the end big in the middle; and nothing of it while the hero flies off.
 * Told from the touch screen itself: the steps' numbers (sprites) across its
 * top right, which one is gold; the question's box (BG1) across its bottom; the
 * flight: after the question, the top screen with nothing but its 3D. The step's
 * panel: what isn't the parchment's colour between the top row and the hints. */
static int cg_parch(uint32_t c) {                                 /* the parchment's colours (its browns and golds, its shadows) */
    int r = (int)(c >> 16 & 255), g = (int)(c >> 8 & 255), b = (int)(c & 255);
    return r - b > 40 && g - b > 25 && r > 60;
}
static void cgui_update(int a_on_top) {
    extern uint8_t g_eng_layer[2][256 * 192], g_comp_layer[256 * 192];
    static int asked;                                             /* frames since the question closed (0: not asked) */
    static int bare;
    int was = g_cgui;
    g_cgui = 0;
    int be = a_on_top ? 1 : 0;                                    /* the bottom screen's engine */
    const uint32_t* px = g_engine_out[be]; const uint8_t* L = g_eng_layer[be];
    int n2d = 0;                                                  /* the top screen (engine A, with the 3D): anything 2D on it */
    for (int i = 0; i < 256 * 192; i += 7) n2d += g_comp_layer[i] < 6;
    int ok = g_gl && g_wide && g_wide_dyn && !g_wide_pop && !g_classic && !g_side_by_side && !(g_two && !g_single)
             && g_big_top && !g_menu_on && !g_title_on && !g_logo_on && a_on_top;
    if (!ok) { asked = bare = 0; return; }
    int strip = 0, title = 0;                                     /* its top row: the steps' numbers, the step's name (not the parchment) */
    for (int y = 9; y < 24; y++) {
        for (int x = 120; x < 248; x++) strip += !cg_parch(px[y * 256 + x]);
        for (int x = 14; x < 96; x++) title += !cg_parch(px[y * 256 + x]);
    }
    int ui = strip > 900 && title > 900;                          /* (about 1100 and 1200) */
    uint16_t mb; memcpy(&mb, &g_io[(be ? 0x1000 : 0) + 0x6C], 2);
    if (was == 4 && (n2d == 0 || ui || ((mb >> 14) && (mb & 31)))) { g_cgui = 4; return; }   /* the flight: until the next scene's 2D (through the fade) */
    if (!g_cg_chargen || !g_big_plain) { asked = bare = 0; return; }
    int q = 0;                                                    /* the question's box (BG1) along the bottom */
    for (int y = 120; y < 188; y += 2) for (int x = 6; x < 250; x += 4) q += L[y * 256 + x] == 1;
    if (q > 34 * 61 * 7 / 10) { g_cgui = 3; asked = 1; bare = 0; }
    else if (!ui) { asked = bare = 0; return; }
    else {
        if (asked) {                                              /* answered: yes, if the top screen empties (no: it keeps its list) */
            if (n2d == 0) { if (++bare >= 3) { g_cgui = 4; asked = 0; return; } }
            else bare = 0;
            if (++asked > 120) asked = 0;
        }
        int kb = 0;                                               /* the name's keyboard: dark down to its bottom row (the steps' panels end higher) */
        for (int y = 130; y < 150; y += 2) for (int x = 20; x < 236; x += 4) kb += !cg_parch(px[y * 256 + x]);
        g_cgui = kb > 10 * 54 * 7 / 10 ? 2 : 1;
    }
    if (g_cgui == 1) {                                            /* the step's panel: between the top row and the hints (inside the parchment's torn edge) */
        int x0 = 256, y0 = 192, x1 = -1, y1 = -1;
        for (int y = 27; y < 164; y++) {
            int n = 0, a = 256, b = -1;
            for (int x = 12; x < 245; x++) if (!cg_parch(px[y * 256 + x]) || L[y * 256 + x] == 4) { n++; if (x < a) a = x; b = x; }
            if (n >= 3) { if (a < x0) x0 = a; if (b > x1) x1 = b; if (y < y0) y0 = y; y1 = y; }
        }
        if (x1 >= x0) { g_cgui_box[0] = x0; g_cgui_box[1] = y0; g_cgui_box[2] = x1 - x0 + 1; g_cgui_box[3] = y1 - y0 + 1; }
        else g_cgui_box[2] = 0;
    }
    {   static uint8_t m[256 * 192];                              /* the mask for the pieces' see-through parts (gl_render.c) */
        for (int i = 0; i < 256 * 192; i++) m[i] = (uint8_t)((L[i] == 4) | (cg_parch(px[i]) ? 2 : 0));
        if (g_cgui == 1 && g_cgui_box[2] > 0)                     /* the panel's rows that are parchment across it (between its buttons): 4 */
            for (int y = g_cgui_box[1]; y < g_cgui_box[1] + g_cgui_box[3]; y++) {
                int n = 0, x0 = g_cgui_box[0], x1 = x0 + g_cgui_box[2];
                for (int x = x0; x < x1; x++) n += (m[y * 256 + x] & 2) != 0;
                if (n * 10 >= (x1 - x0) * 7) for (int x = x0; x < x1; x++) if (m[y * 256 + x] & 2) m[y * 256 + x] |= 4;
            }
        gl_set_piece_mask(m);
    }
}
static void logo_update(int a_on_top) {
    (void)a_on_top;
    extern uint64_t overlays_loaded_mask(void);
    uint64_t m = overlays_loaded_mask();
    int on = g_gl && g_wide && g_wide_dyn && !g_wide_pop && !g_classic && !g_side_by_side && !(g_two && !g_single)
             && (m >> 20 & 1) && !(m >> 16 & 1) && !g_title_on && !g_menu_on;
    {   static int lg = -1; if (lg < 0) lg = getenv("DQIX_MAPLOG") != NULL;   /* tests */
        if (lg && on != g_logo_on) fprintf(stderr, "logos f%llu %d\n", (unsigned long long)g_frame, on); }
    if (g_logo_on && !on) g_logo_end = g_frame;
    g_logo_on = on;
}
static void movie_crop_update(int a_on_top) {
    static int lo = 192, hi = -1, frames; static uint64_t movie_at = (uint64_t)-1, seen[192]; static char map_at[32];
    if (g_scene_movie_frame != movie_at) { movie_at = g_scene_movie_frame; snprintf(map_at, sizeof map_at, "%s", g_scene_map); }
    int on = g_gl && g_wide && g_wide_dyn && !g_wide_pop && !g_classic && !g_side_by_side && !(g_two && !g_single)
                 && !strcmp(g_scene_movie, "TD_nouhin_DS_form.mods") && !strcmp(g_scene_map, map_at);   /* the title's movie, no place since */
    /* (not "no 3D": the menu draws some, and whether it counts depends on the layout; the band, and
     * the art fitting the menu's picture, tell the title and the menu from the rest) */
    /* the black between the logos and the title's movie: the title's layout already (else the usual one, then the
     * title's: its band small for a moment as it comes in) */
    int pre = g_gl && g_wide && g_wide_dyn && !g_wide_pop && !g_classic && !g_side_by_side && !(g_two && !g_single)
              && !g_logo_on && g_logo_end != (uint64_t)-1 && g_frame - g_logo_end < 120 && screens_dark(a_on_top);
    int elig = on;
    if (on) {
        const uint32_t* px = g_engine_out[a_on_top ? 1 : 0];      /* the bottom screen's engine */
        uint16_t mb; memcpy(&mb, &g_io[(a_on_top ? 0x1000 : 0) + 0x6C], 2);   /* ...darkened by its master brightness? */
        int f = (mb >> 14) == 2 ? (mb & 31) > 16 ? 16 : (mb & 31) : 0;
        int thr = f >= 15 ? 256 : 16 * 16 / (16 - f);             /* (what still shows: at least 16 of 255) */
        int a = 192, b = -1;
        for (int y = 0; y < 192 && thr < 256; y++)
            for (int x = 0; x < 256; x += 2) {
                uint32_t c = px[y * 256 + x];
                if ((int)(c >> 16 & 255) >= thr || (int)(c >> 8 & 255) >= thr || (int)(c & 255) >= thr) { if (y < a) a = y; b = y; seen[y] = g_frame + 1; break; }
            }
        if (b >= 0 && b - a >= 96) on = 0;                        /* the bottom screen in use */
        else {                                                    /* the band: the rows with something in the last few seconds */
            lo = 192; hi = -1;                                    /* (not since the start: what a fade left behind passes) */
            for (int y = 0; y < 192; y++) if (seen[y] && g_frame + 1 - seen[y] <= 150) { if (y < lo) lo = y; hi = y; }
        }
    }
    if (pre) { lo = 138; hi = 167; frames = 20; on = 1; memset(seen, 0, sizeof seen); }   /* (where the title's band will be) */
    else if (!on) { lo = 192; hi = -1; frames = 0; memset(seen, 0, sizeof seen); }
    else if (frames < 20) frames++;
    if (on && frames < 20 && g_logo_end != (uint64_t)-1 && g_frame - g_logo_end < 120) {   /* right after the logos: the title's */
        frames = 20;                                              /* first frames (before its band shows: where it will be) */
        if (hi < lo) { lo = 138; hi = 167; }
    }
    g_title_on = on && frames >= 20 && hi >= lo;                 /* (only with the band: a black bottom screen alone is a fade, not the title) */
    /* the main menu: stacked, with its art; recognised by its picture fitting the art (so not
     * character creation and the like, which keep the usual layout), kept through the black between */
    {   static int was, was_title, wait;
        int cand = elig && !g_title_on;
        menu_backdrop_update(a_on_top, cand, was || wait > 0);
        if (was_title && !g_title_on) wait = 20;
        if (g_menu_after > 0) g_menu_after--;                  /* (from the title to the menu: stacked meanwhile, while the art is recognised) */
        g_menu_on = cand && (g_bd_cur >= 0 || wait > 0 || (was && screens_dark(a_on_top)));
        if (wait > 0) wait--;
        {   static int lg = -1; if (lg < 0) lg = getenv("DQIX_MAPLOG") != NULL;   /* tests */
            if (lg && g_menu_on != was) fprintf(stderr, "menu f%llu %d\n", (unsigned long long)g_frame, g_menu_on); }
        if (was && !g_menu_on) g_menu_after = 12;                 /* (character creation next: its layout straight away, canvas_layout_for, present_gl) */
        was = g_menu_on; was_title = g_title_on;
    }
    if (!g_title_on) { g_crop[0] = 0; g_crop[1] = 192; }         /* (back at once: one move, not two) */
    else {
        float t0 = hi >= lo ? (lo - 6 < 0 ? 0 : lo - 6) : 192, t1 = hi >= lo ? (hi + 7 > 192 ? 192 : hi + 7) : 192;
        if (g_crop[0] == 0 && g_crop[1] == 192) { g_crop[0] = t0; g_crop[1] = t1; }   /* (from the usual layout: straight there) */
        for (int k = 0; k < 2; k++) {
            float t = k ? t1 : t0, d = t - g_crop[k];
            g_crop[k] = fabsf(d) < 0.5f ? t : g_crop[k] + d * 0.2f;
        }
    }
    {   static int lg = -1, was = -1, l0, l1; if (lg < 0) lg = getenv("DQIX_MAPLOG") != NULL;   /* tests */
        if (lg && (g_title_on != was || (int)g_crop[0] != l0 || (int)g_crop[1] != l1) && g_crop[0] == floorf(g_crop[0]) && g_crop[1] == floorf(g_crop[1])) {
            was = g_title_on; l0 = (int)g_crop[0]; l1 = (int)g_crop[1];
            fprintf(stderr, "crop f%llu %s %d-%d\n", (unsigned long long)g_frame, g_title_on ? "title" : "off", l0, l1); } }
}

/* Widescreen battles (3D on the top screen): find the party's panels on the
 * commands screen. They are stacked across it, each framed in white with a
 * grey line (0x515151) between them; the one whose turn it is is taller and
 * holds the commands. Anything else there (no such lines) keeps the usual
 * small screen. In the field, keep the map for the map window. */
static void hud_update(int a_on_top) {
    g_hud_n = 0; g_hud_win[2] = 0;
    if (!g_gl || !(g_hud || g_wide_dyn) || !g_wide || g_side_by_side || (g_two && !g_single)) return;   /* (dynamic widescreen: always) */
    int side = 0, which = gl_wide_shown(&side);
    if (which == 1 && g_wide_pop) {                               /* the field: the map the window keeps during battles */
        uint16_t mb; memcpy(&mb, &g_io[(a_on_top ? 0 : 0x1000) + 0x6C], 2);   /* the top screen's engine (the map) */
        static unsigned n;                                        /* a copy of the whole picture: a few times a second is enough */
        if (n++ % 10 == 0 && !g_small_blank && (!(mb >> 14) || !(mb & 0x1F))) gl_hold();   /* not while it fades out (into a battle) */
        return;
    }
    if (which != 0) return;
    const uint32_t* px = g_engine_out[a_on_top ? 1 : 0];          /* the bottom screen's engine */
    uint32_t c_sep = 0x515151, c_frame = 0xFBFBFB;                /* dynamic widescreen: also while they fade in from black */
    if (g_wide_dyn) {                                             /* (master brightness: those colours dimmed the same way) */
        uint16_t mb; memcpy(&mb, &g_io[(a_on_top ? 0x1000 : 0) + 0x6C], 2);
        uint32_t f = mb & 31; if (f > 16) f = 16;
        if ((mb >> 14) == 2 && f) {
            uint32_t v6[2] = { 0x51 >> 2, 0xFB >> 2 }, out[2];
            for (int k = 0; k < 2; k++) { uint32_t c = v6[k] - ((v6[k] * f + 15) >> 4); c = c << 2 | c >> 4; out[k] = c * 0x010101u; }
            c_sep = out[0]; c_frame = out[1];
        }
    }
    int sep[192], nsep = 0, crossed = 0;                          /* (on the left: the names, never covered; a submenu's */
    for (int y = 0; y < 192; y++) {                               /* windows on the right may cross the lines) */
        int n = 0, nl = 0;
        for (int x = 10; x < 246; x++) if ((px[y * 256 + x] & 0xFFFFFF) == c_sep) { n++; nl += x < 100; }
        sep[y] = nl > 80; nsep += sep[y];
        if (sep[y] && n <= 200) crossed = 1;
    }
    if (nsep < 1) {                                               /* no panels: one window alone (experience, level up)? */
        if (!g_last_battle || g_frame - g_last_battle > 60 * 30) return;   /* only just after a battle (not the field's own windows) */
        int x0 = 256, y0 = 192, x1 = -1, y1 = -1, n = 0;              /* its inside: dark grey 0x303030, in both styles */
        for (int y = 0; y < 192; y++)
            for (int x = 0; x < 256; x++)
                if ((px[y * 256 + x] & 0xFFFFFF) == 0x303030) { n++; if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
        if (x1 - x0 < 100 || y1 - y0 < 24 || n * 10 < (x1 - x0 + 1) * (y1 - y0 + 1) * 7) return;   /* (mostly that grey: one window; one member's experience: 34 rows, v34.2) */
        x0 = x0 < 3 ? 0 : x0 - 3; y0 = y0 < 3 ? 0 : y0 - 3; x1 = x1 > 252 ? 255 : x1 + 3; y1 = y1 > 188 ? 191 : y1 + 3;   /* its frame */
        g_hud_win[0] = x0; g_hud_win[1] = y0; g_hud_win[2] = x1 - x0 + 1; g_hud_win[3] = y1 - y0 + 1;
        return;
    }
    int n = 0, tall = 0;
    for (int y = 0; y < 192;) {
        if (sep[y]) { y++; continue; }
        int y0 = y;
        while (y < 192 && !sep[y]) y++;
        if (y - y0 < 8) continue;                                 /* a border, not a panel */
        /* a member's panel: 30-45 rows (the one whose turn it is: up to 80), framed in white */
        int solo_whole = 0;
        if (y - y0 > 80 && n == 0) {                              /* alone in the party: one panel, then the wood (no line below it) */
            int line = -1;                                        /* it ends at its white bottom line (on the left: a submenu can cover the rest) */
            for (int yy = y0 + 30; yy < y0 + 80 && line < 0; yy++) {
                int nw = 0; for (int x = 0; x < 100; x++) nw += (px[yy * 256 + x] & 0xFFFFFF) == c_frame;
                if (nw > 80) line = yy;
            }
            if (line >= 0) {
                int last = line;                                  /* a submenu's windows below it (over the wood): down to the last of them */
                for (int yy = line + 1; yy < 192; yy++) {
                    int nc = 0; for (int x = 0; x < 256; x++) { uint32_t c = px[yy * 256 + x] & 0xFFFFFF; nc += c == c_frame || c == 0x303030 || c == 0x414141; }
                    if (nc > 20) last = yy;
                }
                g_hud_solo_h = line - y0 + 1;
                y = last + 1;
                solo_whole = last > line;
            }
        }
        int h = y - y0, mid = (y0 + (solo_whole ? y0 + g_hud_solo_h : y)) / 2, framed = 0;
        /* (a member who can coup de grace has an icon over the frame's left end on the middle row: look on a few rows) */
        for (int k = 0; k < 3 && !framed; k++) {
            int ry = k == 0 ? mid : k == 1 ? (y0 + mid) / 2 : (mid + y) / 2;
            for (int x = 0; x < 16; x++) if ((px[ry * 256 + x] & 0xFFFFFF) == c_frame) framed = 1;
        }
        if (!framed) continue;                                    /* the wood around the panels (above them in the attacks, below a party of 3) */
        if (solo_whole) { crossed = 1; tall = 1; g_hud_band[n][0] = y0; g_hud_band[n][1] = y; n++; break; }   /* (one piece, as with a submenu) */
        if (n == 8 || h < 30 || h > 80 || (h >= 50 && tall++)) return;
        g_hud_band[n][0] = y0; g_hud_band[n][1] = y; n++;
    }
    if (n >= 1) { g_hud_n = n; g_last_battle = g_frame; g_hud_whole = crossed; }   /* (alone in the party: one) */
}

/* 3D resolution Auto: render at 1.5 times the size the 3D is shown at (at
 * least 2x, at most what the GPU holds; the extra 1.5 only up to 6x), so it is
 * never stretched and the extra detail smooths the edges. Changes after the size has stayed the same
 * for half a second (resizing a window doesn't rebuild it every frame). */
static void auto_scale(void) {
    if (!g_res_auto || g_classic || getenv("DQIX_SCALE3D")) return;
    { static long long from = -2; if (from == -2) { const char* e = getenv("DQIX_AUTO_FROM"); from = e ? atoll(e) : -1; }   /* tests: 2x until then */
      if (from >= 0 && g_frame < (uint64_t)from) return; }
    float need = 0;
    SDL_Window* ws[2] = { g_win, g_win2 };
    for (int k = 0; k < 2; k++) {
        if (!ws[k]) continue;
        int w, h; SDL_GL_GetDrawableSize(ws[k], &w, &h);
        GlPresent v; canvas_layout_for(&v, w, h, k);
        for (int i = 0; i < 2; i++) {
            const float* r = i ? v.bot : v.top, *x = i ? v.botx : v.topx;
            if (r[2] > 0 && x[1] > 0) { float p = v.sc * r[2] / x[1]; if (p > need) need = p; }
        }
    }
    int want = (int)ceilf(need * 1.5f - 0.05f), top = gl_render_max_scale();
    int sharp = (int)ceilf(need - 0.05f);                        /* (the size it's shown at: never less) */
    if (want > 6 && want > sharp) want = sharp > 6 ? sharp : 6;  /* the extra 1.5 only up to 6x: fullscreen at 1080p asked 9x, */
    if (want < 2) want = 2;                                       /* 2.25 times the pixels, too slow for a handheld's GPU (#84) */
    if (want > top) want = top;
    static int pending, frames;
    if (want == gl_render_scale()) { pending = 0; frames = 0; return; }
    if (want != pending) { pending = want; frames = 0; return; }
    if (++frames >= 30) { gl_render_set_scale(want); pending = frames = 0; }
}

/* What the game itself depends on, worked out each frame even when nothing is
 * shown (DQIX_PRESENT_FROM): the widescreen width, and so what counts as in view. */
static void present_gl_state(void) {
    {   static int lg = -1; static char last[32]; if (lg < 0) lg = getenv("DQIX_MAPLOG") != NULL;   /* tests: the map as it changes */
        if (lg && strcmp(last, g_scene_map)) { snprintf(last, sizeof last, "%s", g_scene_map); fprintf(stderr, "map f%llu %s\n", (unsigned long long)g_frame, last); }
        static int lw = -9; int sd; int w = g_gl ? gl_wide_shown(&sd) : -1;
        if (lg && w != lw) { lw = w; fprintf(stderr, "wide f%llu shown %d\n", (unsigned long long)g_frame, w); } }
    {   int r = g_wide && !g_classic ? scene_rule() : 0;
        g_gl_bars = r == 'b';
        g_scene_stack = r == 's' || g_title_on || g_menu_on || g_logo_on;      /* (the title screen: stacked, cropped; the main menu: stacked; movie_crop_update) */
    }
    g_wide_side = g_classic ? 0 : wide_side_target();            /* the next 3D frames (only the picture changes) */
    {   static long long off_from = -2;                           /* DQIX_WIDE_OFF_FROM=frame: the DS's width from then (tests) */
        if (off_from == -2) { const char* e = getenv("DQIX_WIDE_OFF_FROM"); off_from = e ? atoll(e) : -1; }
        if (off_from >= 0 && g_frame >= (uint64_t)off_from) g_wide_side = 0;
    }
    {   /* ...and what the game counts as in view (not in a session: every PC must decide alike) */
        static int off = -1; if (off < 0) off = getenv("DQIX_NO_WIDE_CULL") != NULL;
        g_wide_cull = off || session_requested() ? 0 : g_wide_side;
        extern unsigned g_box_tests, g_box_in, g_box_widened;
        static int lg = -1; if (lg < 0) lg = getenv("DQIX_BOXLOG") != NULL;
        if (lg && g_frame % 60 == 0) fprintf(stderr, "box: frame %llu tests %u in %u widened %u\n", (unsigned long long)g_frame, g_box_tests, g_box_in, g_box_widened);
        if (lg && g_frame % 60 == 0) g_box_tests = g_box_in = g_box_widened = 0;
    }
}

static void present_gl(void) {
    auto_scale();
    present_gl_state();
    uint16_t pow; memcpy(&pow, &g_io[0x304], 2);
    {   /* dynamic widescreen: the game's windows move right (the field doesn't); in battles only the messages (gpu3d.c) */
        int side = 0; gl_wide_shown(&side);
        extern int g_gl_bars;                                     /* (black sides in this scene: the picture is 4:3, so its windows stay where the DS has them, v34.2) */
        int on = g_gl && g_wide && g_wide_dyn && !g_wide_pop && !g_side_by_side && !(g_two && !g_single) && !g_gl_bars;
        extern int g_ui_shift3d, g_ui_battle3d, g_ui_hold, g_ui_area3d, g_ui_battle_left, g_ui_battle_top;
        g_ui_shift3d = on ? side : 0; g_ui_battle3d = g_hud_n > 0;                                            /* (gpu3d.c) */
        g_ui_battle_left = g_hud_right > 0 ? g_hud_right - side + 4 : 0;   /* the battle messages start right of the panels */
        g_ui_battle_top = g_hud_n > 0 ? g_hud_top : 0;
        gl_set_ui_shift(on ? side : 0, g_hud_n > 0);                                                          /* (2D ones) */
        /* a menu screen of its own (Stella's, Equipment: its own background over the whole picture):
         * the DS's picture as it is, 4:3 at the right, nothing moved; back once it's the field again.
         * Windows over the field (the menu, its lists) keep moving right instead. */
        static int over, under;
        extern int g_ui_scene, g_ui_windows3d;
        extern int g_ui_bg2d, g_ui_all3d, g_ui_npoly, g_ui_flat2d; /* (a white flash: one or two flat 3D shapes over it all, or a 2D picture of one colour: no menu screen, v34.2) */
        int menu_screen = on && !g_ui_battle3d && (g_ui_area3d >= 1000 || (!(g_ui_all3d && g_ui_npoly > 0 && g_ui_npoly <= 4) && !g_ui_flat2d &&                     /* a 3D picture over the whole screen (Stella's) */
                          (g_ui_scene < 24 * 32 * 4 / 10 && g_ui_bg2d >= 160)));             /* hardly any scene, and a 2D picture of its own
                                                                                               * around it (the quest list), not black */
        if (menu_screen) { over++; under = 0; } else { under++; over = 0; }
        if (!on) g_ui_plain = 0;
        else if (!g_ui_plain && (over >= 2 || g_menu_after > 0)) g_ui_plain = 1;   /* (just after the main menu: character creation's, not wide for a frame or two) */
        else if (g_ui_plain && (under >= 6 || (under >= 1 && g_ui_scene >= 24 * 32 * 3 / 4))) g_ui_plain = 0;   /* (the field back: at once) */
        g_ui_hold = g_ui_plain; gl_set_ui_hold(g_ui_plain);
        {   static int lg = -1; if (lg < 0) lg = getenv("DQIX_UILOG") != NULL;     /* tests: what the menu-screen test sees */
            if (lg && on) fprintf(stderr, "ui f%llu scene %d win3d %d area3d %d area2d %d battle %d plain %d n %d bg2d %d all3d %d flat %d\n", (unsigned long long)g_frame,
                                  g_ui_scene, g_ui_windows3d, g_ui_area3d, gl_ui_area(), g_ui_battle3d, g_ui_plain, g_ui_npoly, g_ui_bg2d, g_ui_all3d, g_ui_flat2d); }
    }
    {   static int lg = -1; static uint64_t last = ~0ull;                   /* tests: the overlays loaded, as they change */
        if (lg < 0) lg = getenv("DQIX_OVLLOG") != NULL;
        if (lg) { extern uint64_t overlays_loaded_mask(void); uint64_t m = overlays_loaded_mask();
            if (m != last) { last = m; fprintf(stderr, "ovl f%llu:", (unsigned long long)g_frame); for (int i = 0; i < 64; i++) if (m >> i & 1) fprintf(stderr, " %d", i); fprintf(stderr, "\n"); } } }
    alchemy_track();
    gl_compose((pow >> 15) & 1, pow & 1);
    wide_update((pow >> 15) & 1);
    hud_update((pow >> 15) & 1);
    movie_crop_update((pow >> 15) & 1);
    chargen_update((pow >> 15) & 1);
    logo_update((pow >> 15) & 1);
    cgui_update((pow >> 15) & 1);
    gl_dump_hook();
    test_hooks();
    {   /* widescreen: the small screen see-through (O), but solid while the mouse is on it */
        float target = (float)g_small_opacity / 100.0f;
        int ww, wh, mx, my; SDL_GetWindowSize(g_win, &ww, &wh);
        if (target < 1.0f && SDL_GetMouseFocus() == g_win) {
            GlPresent m; canvas_layout(&m, ww, wh);
            SDL_GetMouseState(&mx, &my);
            float lx = ((float)mx + 0.5f - m.ox) / m.sc, ly = ((float)my + 0.5f - m.oy) / m.sc;
            const float* r = m.front ? m.bot : m.top;
            if (lx >= r[0] && lx < r[0] + r[2] && ly >= r[1] && ly < r[1] + r[3]) target = 1.0f;
        }
        g_small_alpha += (target - g_small_alpha) * 0.2f;
        if (fabsf(target - g_small_alpha) < 0.01f) g_small_alpha = target;
    }
    int w, h; SDL_GL_GetDrawableSize(g_win, &w, &h);
    GlPresent v; canvas_layout(&v, w, h);
    {   /* fast forward on: three arrows in the picture's bottom left corner */
        static int tests = -1; if (tests < 0) tests = getenv("DQIX_FAST") != NULL;
        if (g_fast && !tests) {
            float pw = v.cw * v.sc, ph = v.ch * v.sc;
            float bh = fmaxf(16.0f, ph * 0.04f), m = fmaxf(8.0f, ph * 0.02f);
            v.badge[0] = v.ox + m; v.badge[1] = v.oy + ph - m - bh; v.badge[2] = bh * 1.8f; v.badge[3] = bh;
            (void)pw;
        }
    }
    if (ingame_menu_is_open()) {                                  /* the in-game menu over the picture */
        const uint8_t* m = ingame_menu_draw(w, h, 0);
        if (m) gl_set_overlay(m, w, h);
        v.overlay = 1;
        { void mod_hud_invalidate(void); mod_hud_invalidate(); }    /* (the layer is the menu's now: the overlay sends its own again afterwards) */
    }
    else {                                                        /* a short message (a snapshot taken), or else the battle overlay */
        int tvis; const uint8_t* t = ingame_toast_draw(w, h, &tvis);
        if (tvis) {
            if (t) gl_set_overlay(t, w, h);
            v.overlay = 1;
            { void mod_hud_invalidate(void); mod_hud_invalidate(); }  /* (the layer is the message's now) */
        } else {                                                  /* the battle overlay (mod_hud.c): life bars, status icons, the Effects button */
        const uint8_t* mod_hud_draw(int ww, int wh, const float* lay, int mx, int my, int down, int* shown);
        int hmx = -1, hmy = -1, hww = 0, hwh = 0, hdown = 0, hside = 0, hshown = 0;
        uint32_t hb = SDL_GetMouseState(&hmx, &hmy); SDL_GetWindowSize(g_win, &hww, &hwh);
        if (SDL_GetMouseFocus() == g_win && hww > 0 && hwh > 0) { hmx = hmx * w / hww; hmy = hmy * h / hwh; hdown = (hb & SDL_BUTTON_LMASK) != 0; } else hmx = hmy = -1;
        int hwhich = g_gl ? gl_wide_shown(&hside) : -1;
        if (hwhich < 0) { uint16_t hpw; memcpy(&hpw, &g_io[0x304], 2); hwhich = (hpw >> 15) ? 0 : 1; hside = 0; }   /* (not composed wide: the screen with the 3D) */
        float hlay[10] = { v.ox, v.oy, v.sc, v.top[0], v.top[1], v.top[2], v.top[3], v.topx[0], v.topx[1], hwhich == 0 ? (float)hside : -1.0f };
        const uint8_t* hm = mod_hud_draw(w, h, hlay, hmx, hmy, hdown, &hshown);
        if (hm) gl_set_overlay(hm, w, h);
        if (hshown) v.overlay = 1;
        }
    }
    {   /* Mods: the enemy info panel during battles */
        {   /* the panel stays right of a screen on the left of the window that isn't the whole width (the small
             * screen in widescreen's top left corner, the left one side by side) */
            int left = 0;
            for (int i = 0; i < 2; i++) {
                const float* q = i ? v.bot : v.top;
                float x = v.ox + q[0] * v.sc, y = v.oy + q[1] * v.sc, qw = q[2] * v.sc;
                if (qw > 1 && x < w * 0.25f && y < h * 0.5f && x + qw < w * 0.75f && (int)(x + qw) > left) left = (int)(x + qw);
            }
            enemy_info_left(left);
        }
        enemy_info_opacity((float)g_small_opacity / 100.0f);      /* (its background, if enemy_info.ini says so) */
        battle_log_opacity((float)g_small_opacity / 100.0f);      /* (the same, if battle_log.ini says so) */
        int r[4]; const uint8_t* e = enemy_info_draw(w, h, r);
        if (e) { int lw, lh; enemy_info_layer_size(&lw, &lh); gl_set_info(e, lw, lh); }
        for (int i = 0; i < 4; i++) v.info[i] = (float)r[i];
        int lr[4] = { 0, 0, 0, 0 };                             /* the battle log in the same corner, unless the enemy info is up */
        const uint8_t* lg = r[2] > 0 ? NULL : battle_log_draw(w, h, lr);
        if (lg) { int lw, lh; battle_log_layer_size(&lw, &lh); gl_set_log(lg, lw, lh); }
        for (int i = 0; i < 4; i++) v.log[i] = (float)lr[i];
    }
    {   /* playing together: the chat box (not in screenshots or reports: those draw again without it) */
        int r[4], ed = rced_shown(); const uint8_t* c = ed ? rced_draw(w, h, r) : chat_draw(w, h, r);   /* (the re-creator's screen in its place: never in a session) */
        static int was_ed; if (was_ed != ed) { was_ed = ed; if (!ed) { chat_draw(w, h, r); } }
        if (c) { int lw, lh; if (ed) rced_layer_size(&lw, &lh); else chat_layer_size(&lw, &lh); gl_set_chat(c, lw, lh); }
        for (int i = 0; i < 4; i++) v.chat[i] = (float)r[i];
        if (g_report_shot_dir[0] && !strcmp(g_report_shot_file, "window.png")) v.chat[2] = 0;   /* a bug report's window.png: never the chat */
    }
    gl_present(&v);
    window_shot_hook(w, h, 0);
    if (g_report_shot_dir[0]) report_window_shot(w, h);          /* tests: DQIX_WINSHOTS */
    SDL_GL_SwapWindow(g_win);
    if (g_win2 && SDL_GL_MakeCurrent(g_win2, g_glctx) == 0) {   /* two windows: the other screen */
        int w2, h2; SDL_GL_GetDrawableSize(g_win2, &w2, &h2);
        GlPresent v2; canvas_layout_for(&v2, w2, h2, 1); v2.again = 1;
        gl_present(&v2);
        window_shot_hook(w2, h2, 1);
        SDL_GL_SwapWindow(g_win2);
        SDL_GL_MakeCurrent(g_win, g_glctx);
    }
}

static void present(void) {
    static long long skip = -2;                               /* DQIX_PRESENT_FROM=frame: don't draw before it (tests) */
    if (skip == -2) { const char* e = getenv("DQIX_PRESENT_FROM"); skip = e ? atoll(e) : -1; }
    if (skip >= 0 && g_frame < (uint64_t)skip) { if (g_gl) present_gl_state(); return; }
    if (g_gl) { present_gl(); return; }
    void* pix; int pitch;
    if (SDL_LockTexture(g_tex, NULL, &pix, &pitch) == 0) {
        for (int s = 0; s < 2; s++)
            for (int y = 0; y < 192; y++)
                memcpy((uint8_t*)pix + (size_t)(s * 192 + y) * pitch, &g_screen[s][y * 256], 256 * 4);
        SDL_UnlockTexture(g_tex);
    }
    SDL_SetRenderDrawColor(g_ren, 0, 0, 0, 255);
    SDL_RenderClear(g_ren);
    {   /* each screen where the layout puts it (stacked or side by side, maybe swapped) */
        GlPresent v; canvas_layout(&v, 1, 1);
        SDL_Rect top = { 0, 0, 256, 192 }, bot = { 0, 192, 256, 192 };
        SDL_Rect dt = { (int)v.top[0], (int)v.top[1], (int)v.top[2], (int)v.top[3] }, db = { (int)v.bot[0], (int)v.bot[1], (int)v.bot[2], (int)v.bot[3] };
        if (dt.w > 0) SDL_RenderCopy(g_ren, g_tex, &top, &dt);
        if (db.w > 0) SDL_RenderCopy(g_ren, g_tex, &bot, &db);
    }
    test_hooks();
    SDL_RenderPresent(g_ren);
}

/* ---------------------------------------------------------------- settings changes (keys and menu) */
static void update_offer(const UpdateInfo* u);
static double g_last_fps;
static void update_title(double fps);
/* a short message in the title bar for two seconds ("Volume 70%") */
static void notice(const char* fmt, ...) {
    va_list ap; va_start(ap, fmt); vsnprintf(g_notice, sizeof g_notice, fmt, ap); va_end(ap);
    g_notice_until = SDL_GetPerformanceCounter() + g_perf_freq * 2;
    if (g_win) update_title(g_last_fps);
}
static int g_lobby_dlg;                                         /* the lobby's in-game window is the one open (lobby_ingame) */
static void update_title(double fps) {
    if (fps > 0) g_last_fps = fps;
    { UpdateInfo u; if (update_poll(&u)) update_offer(&u); }
    session_window_close();                                     /* the lobby is over */
    if (g_lobby_dlg && session_running()) { g_lobby_dlg = 0; if (ingame_dialog_is_on()) ingame_dialog_cancel(); (void)ingame_dialog_result(NULL); }   /* (its in-game window too) */
    char title[400], ses[300] = "";
    if (session_running()) {
        SessionInfo si; session_info(&si);
        int here = 0; for (int k = 0; k < si.n; k++) here += !si.gone[k];
        if (si.desync) snprintf(ses, sizeof ses, " - OUT OF SYNC: leave the session (Wireless menu)");
        else if (si.state == 4) snprintf(ses, sizeof ses, " - session over: %s", si.message);
        else snprintf(ses, sizeof ses, " - together: %d of %d players, delay %d", here, si.n, si.delay);
        static char last[256]; static uint64_t shown;
        if (strcmp(last, si.message)) { snprintf(last, sizeof last, "%s", si.message); shown = SDL_GetPerformanceCounter(); }
        if (!si.desync && si.state == 3 && SDL_GetPerformanceCounter() - shown < g_perf_freq * 8) snprintf(ses + strlen(ses), sizeof ses - strlen(ses), " - %s", si.message);
    }
    if (g_notice[0] && SDL_GetPerformanceCounter() < g_notice_until) snprintf(title, sizeof title, "Dragon Quest IX " DQIX_VERSION " - %s", g_notice);
    else if (g_paused) snprintf(title, sizeof title, "Dragon Quest IX " DQIX_VERSION " - paused (P to continue)%s", ses);
    else snprintf(title, sizeof title, "Dragon Quest IX " DQIX_VERSION " - %s%s - %.1f fps%s%s%s", g_classic ? "Classic" : "Enhanced",
                  g_gl && g_opt.lcd ? " - DS Lite screen" : "", fps, g_fast ? " (fast)" : "", ses, research_on() ? " - Research mode" : "");
    SDL_SetWindowTitle(g_win, title);
    if (!g_headless && !getenv("DQIX_INPUT_FILE")) {               /* Discord (not in replays) */
        static int was = -1; if (was != g_discord) { was = g_discord; discord_enable(g_discord); }
        discord_activity(session_running() ? "Playing with friends" : "", "DQIX Enhanced " DQIX_VERSION);
    }
}

static void menu_sync(void) {
    {
        SessionInfo si; session_info(&si);
        int in = session_requested();
        menu_enable(MI_SES_START, in && si.host && si.state == 2 && si.n >= 2);
        menu_enable(MI_SES_LEAVE, in);
        menu_enable(MI_SES_HOST, !in); menu_enable(MI_SES_JOIN, !in);
        menu_enable(MI_NET, !in);                            /* a session uses the built-in Wi-Fi only (the PCs must agree) */
    }
    int stacked = !g_side_by_side && !g_single && !((g_corner || g_wide || g_two) && g_gl);
    int wide = g_wide && g_gl && !g_side_by_side;
    menu_check(MI_PAUSE, g_paused);
    menu_check(MI_UPDATE_AUTO, g_update_auto);
    menu_check(MI_AR_OVERLAY, g_battle_overlay);
    menu_check(MI_AR_GROTTO_OVL, g_grotto_overlay);
    menu_check(MI_AR_ALCH_OVL, g_alchemy_overlay);
    menu_check(MI_COUNT_ME, g_count_me);
    menu_check(MI_RESEARCH, g_research);
    menu_check(MI_TURBO, g_turbo);
    menu_check(MI_DLC, g_opt.dlc);
    menu_check(MI_NET, g_net_want);
    menu_check(MI_SRV_BUILTIN, !strcmp(g_wfc_server, "builtin"));
    menu_check(MI_SRV_ALTWFC, !strcmp(g_wfc_server, "altwfc"));
    menu_check(MI_SRV_WIIMMFI, !strcmp(g_wfc_server, "wiimmfi"));
    menu_check(MI_SRV_CUSTOM, wfc_custom()); menu_enable(MI_SRV_CUSTOM, wfc_custom());
    menu_check(MI_CLASSIC, g_classic); menu_check(MI_ENHANCED, !g_classic);
    menu_enable(MI_ENHANCED, g_gl);
    {
        static const int ids[7] = { MI_RES1, MI_RES2, MI_RES3, MI_RES4, MI_RES6, MI_RES8, MI_RES_AUTO }, sc[7] = { 1, 2, 3, 4, 6, 8, 0 };
        for (int i = 0; i < 7; i++) { menu_check(ids[i], sc[i] ? !g_res_auto && g_scale3d == sc[i] : g_res_auto); menu_enable(ids[i], g_gl && !g_classic); }
    }
    menu_check(MI_POPOUT, g_wide_pop && wide); menu_enable(MI_POPOUT, g_gl);
    menu_enable(MI_SCENE_BARS, wide);
    menu_check(MI_HUD, g_hud && wide); menu_enable(MI_HUD, g_gl);
    menu_check(MI_SMOOTH, g_smooth); menu_enable(MI_SMOOTH, g_gl && !g_classic);
    menu_check(MI_HD_TEXT, g_hd_text != 0); menu_enable(MI_HD_TEXT, g_gl != 0);
    menu_check(MI_DISCORD, g_discord && discord_available()); menu_enable(MI_DISCORD, discord_available());
    menu_check(MI_TEXPACK, g_tex_pack); menu_check(MI_TEXUP, g_tex_up); menu_check(MI_TEXDUMP, g_tex_dump);
    for (int i = MI_TEXPACK; i <= MI_TEXFOLDER; i++) menu_enable(i, g_gl != 0);
    menu_check(MI_MUSPACK, g_mus_pack); menu_check(MI_MUSNAMES, g_mus_names);
    menu_check(MI_TRANSMOG, g_transmog);
    menu_check(MI_ENEMYINFO, g_enemy_info);
    menu_check(MI_BATTLELOG, g_battle_log);
    menu_check(MI_EIREVEAL, enemy_info_reveal_all());
    for (int i = MI_CH_FIRST; i <= MI_CH_LAST; i++) { menu_check(i, cheats_checked(i)); menu_enable(i, cheats_available() || i == MI_CH_HELP); }
    menu_check(MI_SOFT_SHADOWS, g_gl_soft_alpha != 0); menu_enable(MI_SOFT_SHADOWS, g_gl && !g_classic);
    menu_check(MI_SMOOTH_SHADE, g_gl_soft_shade != 0); menu_enable(MI_SMOOTH_SHADE, g_gl && !g_classic);
    for (int i = 0; i < 3; i++) { menu_check(MI_OUTLINE0 + i, g_gl_outline == (i == 0 ? 1 : i == 1 ? 2 : 0)); menu_enable(MI_OUTLINE0 + i, g_gl && !g_classic); }
    menu_check(MI_LCD, g_opt.lcd); menu_enable(MI_LCD, g_gl);
    int lcd = g_gl && g_opt.lcd;
    menu_check(MI_LCDCOL, g_opt.lcd_color); menu_enable(MI_LCDCOL, lcd);
    menu_check(MI_GRID, g_opt.grid); menu_enable(MI_GRID, lcd);
    menu_check(MI_LCDTEST, g_lcd_test != 0); menu_enable(MI_LCDTEST, lcd);
    menu_check(MI_GHOST, g_opt.ghost); menu_enable(MI_GHOST, lcd);
    for (int i = 0; i < 4; i++) { menu_check(MI_BL1 + i, g_opt.backlight == i + 1); menu_enable(MI_BL1 + i, lcd); }
    menu_check(MI_SHELL, g_opt.shell); menu_enable(MI_SHELL, g_gl && stacked);
    for (int i = 0; i < N_SHELLS; i++) { menu_check(MI_SHELLC0 + i, g_opt.shell_color == i); menu_enable(MI_SHELLC0 + i, g_gl && stacked && g_opt.shell); }
    menu_check(MI_GAP, g_opt.gap || g_opt.shell); menu_enable(MI_GAP, g_gl && stacked && !g_opt.shell);
    menu_check(MI_STACKED, stacked); menu_check(MI_SIDE, g_side_by_side);
    menu_check(MI_CORNER, g_corner && !g_wide && !g_side_by_side); menu_enable(MI_CORNER, g_gl);
    menu_check(MI_WIDE, g_wide && !g_wide_dyn && !g_side_by_side); menu_enable(MI_WIDE, g_gl);
    menu_check(MI_WIDE_DYN, g_wide && g_wide_dyn && !g_side_by_side); menu_enable(MI_WIDE_DYN, g_gl);
    menu_check(MI_SINGLE, wide ? g_small_hide : g_single);
    for (int i = 0; i < 4; i++) { menu_check(MI_CORNER0 + i, g_small_corner == i); menu_enable(MI_CORNER0 + i, g_gl && !g_wide_dyn); }
    for (int i = 0; i < 3; i++) { menu_check(MI_SSIZE0 + i, g_small_size == i); menu_enable(MI_SSIZE0 + i, g_gl && !g_wide_dyn); }
    menu_check(MI_MUTE, g_mute);
    menu_enable(MI_RESET, !session_requested());
    {   int ok = !sn_blocked();                                   /* Snapshots: not while playing with others (loading one would put the players out of step) */
        menu_enable(MI_SNAP_SAVE, ok); menu_enable(MI_SNAP_LOAD, ok); menu_enable(MI_SNAPS, ok && g_gl); menu_enable(MI_SNAP_UNDO, ok);
        menu_enable(MI_SNAP_AUTO, ok); menu_check(MI_SNAP_AUTO, g_snap_auto && ok); }
    menu_check(MI_TWO, g_two && !g_side_by_side && g_gl); menu_enable(MI_TWO, g_gl);
    menu_check(MI_SWAP, g_swap && !wide); menu_enable(MI_SWAP, !wide);
    for (int i = 0; i < 4; i++) { menu_check(MI_OPACITY1 + i, g_small_opacity == 100 - 25 * i); menu_enable(MI_OPACITY1 + i, g_gl); }
    menu_check(MI_ANALOG, g_analog_walk);
    {   int p = preset_current();                                 /* Presets: the one these settings match (none: changed by hand) */
        for (int i = MI_P_BASIC; i <= MI_P_CL_TWO; i++) menu_check(i, p == i);
        for (int i = MI_P_BASIC; i <= MI_P_DYN; i++) menu_enable(i, g_gl);
        menu_enable(MI_P_CL_SHOWDS, g_gl); menu_enable(MI_P_CL_CORNER, g_gl); menu_enable(MI_P_CL_TWO, g_gl); }
    for (int i = 0; i < 5; i++) { menu_check(MI_LANG1 + i, g_fw_language == i + 1); menu_enable(MI_LANG1 + i, rom_is_eur()); }
    for (int i = 0; i < 4; i++) { menu_check(MI_SIZE1 + i, g_scale == i + 1); menu_enable(MI_SIZE1 + i, !g_opt.actual); }
    menu_check(MI_INTEGER, g_opt.integer); menu_enable(MI_INTEGER, !g_opt.actual);
    menu_check(MI_ACTUAL, g_opt.actual); menu_enable(MI_ACTUAL, g_gl);
    menu_check(MI_FULL, g_fullscreen);
}

static const char* CONTROLS_TEXT =
    "These are the usual keys; Game > Controls changes any of them.\n\n"
    "DS button      Keyboard              Controller\n"
    "D-pad          arrow keys            D-pad / left stick\n"
    "A / B          X / Z                 right / bottom button\n"
    "X / Y          S / A                 top / left button\n"
    "L / R          Q / W                 shoulder buttons\n"
    "               (turn the camera)     or the right stick, while walking\n"
    "START          Enter                 Start\n"
    "SELECT         Right Shift           Back\n"
    "Touch screen   left mouse button on the bottom screen\n\n"
    "Screens: F2 layout   U single screen (left trigger)   F9 swap (right trigger; widescreen: hold to see the other)\n"
    "Widescreen's small screen: K corner (right stick click)   I size   O opacity (left stick click)\n"
    "Tab fast forward (on/off)   P pause   Ctrl+R reset (controller: hold Start+Select+L+R)   - / = volume\n"
    "F5 Classic / Enhanced   F4 3D resolution   F6 DS Lite screen   F7 DS Lite console   F8 actual size   F3 window size\n"
    "Ctrl+F5 take a snapshot   Ctrl+F7 load it   Ctrl+Shift+F5 all snapshots (Game > Snapshots)\n"
    "F11 or Alt+Enter fullscreen (mouse at the top: menu bar)   F12 screenshot   F10 bug report   ` in-game menu   Esc leave fullscreen (in a window: the in-game menu)\n"
    "In fullscreen, double-click outside the touch screen to go back to the window.";

/* the in-game menu's values (left / right): the volume */
static void settings_save(void);
static void menu_sync(void);
static int menu_value_get(int id, char* out, size_t n) {
    if (id == MI_VOLUME) { if (g_mute) snprintf(out, n, "Off"); else snprintf(out, n, "%d%%", g_volume); return 1; }
    snprintf(out, n, "-"); return 0;
}
static void menu_value_adjust(int id, int dir) {
    if (id != MI_VOLUME) return;
    if (g_mute && dir > 0) g_mute = 0;
    else { g_volume += dir * 10; g_volume = g_volume < 0 ? 0 : g_volume > 100 ? 100 : g_volume; g_mute = 0; }
    volume_window_refresh(); settings_save(); menu_sync();
}

/* A message or question inside the in-game menu, not a window of its own (the
 * same on every system, with a controller too). -2: not possible here (no
 * OpenGL window yet, or one is already showing): the caller uses a window. */
static void handle_events(void);
static void present(void);
static int g_menu_release;                                   /* the in-game menu just closed: the buttons wait to be let go */
static int ingame_dialog_run(const char* title, const char* text, const char* const* b, int n, int def, int cancel, const char* check, int* checked) {
    static int busy;
    if (!g_gl || !g_win || g_hidden || busy) return -2;
    busy = 1;
    ingame_dialog_begin(title, text, b, n, def, cancel, check, checked ? *checked : 0);
    int r;
    static int tests = -1; if (tests < 0) tests = getenv("DQIX_MENU_TEST") != NULL;
    if (tests) {                                              /* tests: the message saved as a picture, its default chosen */
        static int k; int w, h; SDL_GL_GetDrawableSize(g_win, &w, &h);
        present();
        uint8_t* rgb = gl_read_window(w, h); char path[32]; snprintf(path, sizeof path, "dialog%02d.ppm", k++);
        FILE* f = fopen(path, "wb"); if (f) { fprintf(f, "P6\n%d %d\n255\n", w, h); fwrite(rgb, 1, (size_t)w * h * 3, f); fclose(f); } free(rgb);
        int key = SDL_SCANCODE_RETURN, a = 0; ingame_menu_key((SDL_Scancode)key, &a);
    }
    while ((r = ingame_dialog_result(checked)) < 0) {
        int act = 0;
        handle_events();
        ingame_menu_pad(g_pad, &act, SDL_GetTicks());
        present(); SDL_Delay(15);
    }
    g_next_frame = SDL_GetPerformanceCounter();                 /* the game waited: don't race to catch up */
    g_menu_release = 1;
    busy = 0;
    return r;
}
/* The mouse wheel over the battle log panel scrolls it (3 lines a notch, up: older); 1 if it was over it. */
static int battle_log_wheel(int notches) {
    int r[4];
    if (!notches || !g_win || !battle_log_shown(r) || r[2] <= 0) return 0;
    int mx, my, ww, wh, dw, dh;
    SDL_GetMouseState(&mx, &my); SDL_GetWindowSize(g_win, &ww, &wh); SDL_GL_GetDrawableSize(g_win, &dw, &dh);
    if (ww <= 0 || wh <= 0) return 0;
    mx = mx * dw / ww; my = my * dh / wh;                       /* (the panel's place is in the drawable's pixels) */
    if (mx < r[0] || mx >= r[0] + r[2] || my < r[1] || my >= r[1] + r[3]) return 0;
    battle_log_scroll(notches * 3);
    return 1;
}
static int choice_any(const char* title, const char* text, const char* const* b, int n, int def, int cancel, const char* check, int* checked) {
    int r = ingame_dialog_run(title, text, b, n, def, cancel, check, checked);
    return r != -2 ? r : choice_box(g_win, title, text, b, n, def, cancel, check, checked);
}

/* A list to pick from inside the game (-3: not possible here, -1: back, else the row) */
static void shot_for_tests(const char* stem) {
    static int k; int w, h; SDL_GL_GetDrawableSize(g_win, &w, &h);
    present();
    uint8_t* rgb = gl_read_window(w, h); char path[40]; snprintf(path, sizeof path, "%s%02d.ppm", stem, k++);
    FILE* f = fopen(path, "wb"); if (f) { fprintf(f, "P6\n%d %d\n255\n", w, h); fwrite(rgb, 1, (size_t)w * h * 3, f); fclose(f); } free(rgb);
}
static const uint32_t* (*g_list_picture)(int row, int* w, int* h);   /* set by the caller: a picture beside the list */
static const char* (*g_list_details)(int row);                          /* or text about the selected row, in the panel */
static int list_run(const char* title, const char* const* items, const char* const* rights, int n, int sel, const char* foot) {
    if (!g_gl || !g_win || g_hidden) return -3;
    ingame_list_begin(title, items, rights, n, sel, foot);
    if (g_list_picture) ingame_list_picture(g_list_picture);
    if (g_list_details) ingame_list_details(g_list_details);
    if (getenv("DQIX_MENU_TEST")) {                                    /* tests: each row seen (up to 4), then back */
        int a = 0; for (int i = 0; i < n && i < 4; i++) { if (i) ingame_menu_key(SDL_SCANCODE_DOWN, &a); present(); shot_for_tests("list"); }
        ingame_menu_key(SDL_SCANCODE_ESCAPE, &a); return -1; }
    int r;
    while ((r = ingame_list_result()) == -2) {
        int act = 0; handle_events(); ingame_menu_pad(g_pad, &act, SDL_GetTicks()); present(); SDL_Delay(15);
    }
    g_next_frame = SDL_GetPerformanceCounter(); g_menu_release = 1;
    return r;
}
/* Typing inside the game (a keyboard, or the one on the screen with a controller). NULL: cancelled. */
static char* ask_text_any(const char* title, const char* prompt, const char* initial, int max) {
    if (!g_gl || !g_win || g_hidden) return g_win ? ask_text(g_win, title, prompt) : NULL;
    ingame_text_begin(title, prompt, initial, max);
    if (getenv("DQIX_MENU_TEST")) { int a = 0; shot_for_tests("text"); ingame_menu_key(SDL_SCANCODE_ESCAPE, &a); return NULL; }
    SDL_StartTextInput();
    char buf[1300]; int r;
    while ((r = ingame_text_result(buf, sizeof buf)) == -2) {
        int act = 0; handle_events(); ingame_menu_pad(g_pad, &act, SDL_GetTicks()); present(); SDL_Delay(15);
    }
    SDL_StopTextInput();
    g_next_frame = SDL_GetPerformanceCounter(); g_menu_release = 1;
    return r == 1 ? strdup(buf) : NULL;
}

/* Choosing a file or a folder inside the game: the folders and the saves in
 * them, and the usual places (Downloads, Documents, Desktop, the game's own).
 * folder: choose a folder (to save in). 1 with the path in out. */
typedef struct { char name[260]; int dir; long long size; } DirEnt;
static int dirent_cmp(const void* a, const void* b) {
    const DirEnt* x = a; const DirEnt* y = b;
    if (x->dir != y->dir) return y->dir - x->dir;
#ifdef _WIN32
    return _stricmp(x->name, y->name);
#else
    return strcasecmp(x->name, y->name);
#endif
}
static int is_save_name(const char* n) {
    size_t l = strlen(n); if (l < 4) return 0;
    const char* e = n + l - 4;
#ifdef _WIN32
    return !_stricmp(e, ".sav") || !_stricmp(e, ".dsv") || !_stricmp(e, ".bin");
#else
    return !strcasecmp(e, ".sav") || !strcasecmp(e, ".dsv") || !strcasecmp(e, ".bin");
#endif
}
/* The files browse() lists: saves, or (g_browse_ext set) files with that ending (".txt": outfits). */
static const char* g_browse_ext;
static int browse_wants(const char* name) {
    if (!g_browse_ext) return is_save_name(name);
    size_t l = strlen(name), e = strlen(g_browse_ext);
    if (l <= e) return 0;
    for (size_t i = 0; i < e; i++) if (tolower((unsigned char)name[l - e + i]) != tolower((unsigned char)g_browse_ext[i])) return 0;
    return 1;
}
static int list_folder(const char* dir, DirEnt* out, int max, int folders_only) {
    int n = 0;
#ifdef _WIN32
    char pat[1100]; snprintf(pat, sizeof pat, "%s\\*", dir);
    struct _finddata_t fd; intptr_t h = _findfirst(pat, &fd);
    if (h == -1) return 0;
    do {
        if (fd.name[0] == '.' || (fd.attrib & (_A_HIDDEN | _A_SYSTEM))) continue;
        int d = (fd.attrib & _A_SUBDIR) != 0;
        if (!d && (folders_only || !browse_wants(fd.name))) continue;
        if (n < max) { snprintf(out[n].name, sizeof out[n].name, "%s", fd.name); out[n].dir = d; out[n].size = (long long)fd.size; n++; }
    } while (_findnext(h, &fd) == 0);
    _findclose(h);
#else
    DIR* d = opendir(dir);
    if (!d) return 0;
    struct dirent* e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[1300]; snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        struct stat st; if (stat(p, &st) != 0) continue;
        int isd = S_ISDIR(st.st_mode);
        if (!isd && (folders_only || !browse_wants(e->d_name))) continue;
        if (n < max) { snprintf(out[n].name, sizeof out[n].name, "%s", e->d_name); out[n].dir = isd; out[n].size = (long long)st.st_size; n++; }
    }
    closedir(d);
#endif
    qsort(out, (size_t)n, sizeof *out, dirent_cmp);
    return n;
}
static void place_path(int which, char* out, size_t n) {       /* 0 Downloads, 1 Documents, 2 Desktop, 3 the game's folder */
    const char* sub[3] = { "Downloads", "Documents", "Desktop" };
#ifdef _WIN32
    const char* home = getenv("USERPROFILE");
#else
    const char* home = getenv("HOME");
#endif
    if (which == 3 || !home) { char cwd[1000]; if (getcwd(cwd, sizeof cwd)) snprintf(out, n, "%s", cwd); else snprintf(out, n, "."); return; }
    snprintf(out, n, "%s%c%s", home, PATH_SEP, sub[which]);
}
static int browse(const char* title, int folder, char* out, size_t outn) {
    if (!g_gl || !g_win || g_hidden) return -3;
    static char dir[1000];
    if (!dir[0]) { place_path(0, dir, sizeof dir); struct stat st; if (stat(dir, &st) != 0) place_path(3, dir, sizeof dir); }
    static DirEnt ents[400];
    for (;;) {
        int ne = list_folder(dir, ents, 400, folder);
        enum { MAXR = 420 };
        static char itxt[MAXR][160], rtxt[MAXR][80]; static const char* items[MAXR]; static const char* rights[MAXR];
        int kind[MAXR], ref[MAXR], n = 0;
#define ROW(k, r, t, rt) do { snprintf(itxt[n], 160, "%s", t); snprintf(rtxt[n], 80, "%s", rt); kind[n] = k; ref[n] = r; n++; } while (0)
        if (folder) ROW(4, 0, "Save it here", "");
        ROW(1, 0, ".. (up one folder)", "");
        static const char* const PL[4] = { "Downloads", "Documents", "Desktop", "The game's folder" };
        for (int i = 0; i < 4; i++) ROW(2, i, PL[i], "place");
        for (int i = 0; i < ne && n < MAXR; i++) {
            char sz[80] = "folder";
            if (!ents[i].dir) snprintf(sz, sizeof sz, ents[i].size == 65536 ? "save, 64 KB" : "%lld KB", (ents[i].size + 1023) / 1024);
            ROW(ents[i].dir ? 3 : 5, i, ents[i].name, sz);
        }
#undef ROW
        for (int i = 0; i < n; i++) { items[i] = itxt[i]; rights[i] = rtxt[i]; }
        char t[1200]; snprintf(t, sizeof t, "%s: %s", title, dir);
        int r = list_run(t, items, rights, n, folder ? 0 : (n > 5 ? 5 : 0), folder ? "A / Enter: open a folder, or Save it here     B / Esc: cancel"
                                                                            : g_browse_ext ? "A / Enter: open a folder or choose a file     B / Esc: cancel"
                                                                                   : "A / Enter: open a folder or choose a save     B / Esc: cancel");
        if (r < 0) return 0;
        if (kind[r] == 4) { snprintf(out, outn, "%s", dir); return 1; }
        if (kind[r] == 1) { char* e = strrchr(dir, PATH_SEP); if (e && e > dir && !(e == dir + 2 && dir[1] == ':')) *e = 0; else if (e) e[1] = 0; continue; }
        if (kind[r] == 2) { place_path(ref[r], dir, sizeof dir); continue; }
        if (kind[r] == 3) { size_t l = strlen(dir); snprintf(dir + l, sizeof dir - l, "%s%s", l && dir[l - 1] == PATH_SEP ? "" : (char[]){ PATH_SEP, 0 }, ents[ref[r]].name); continue; }
        if (kind[r] == 5) { snprintf(out, outn, "%s%c%s", dir, PATH_SEP, ents[ref[r]].name); return 1; }
    }
}

/* A message box whose long lines are wrapped (the system boxes size themselves
 * to the longest line, which made the help as wide as the screen). */
static int info_box(Uint32 flags, const char* title, const char* text, SDL_Window* win) {
    {   static const char* ok[1] = { "OK" };                   /* in the game's own window when it can */
        if (ingame_dialog_run(title, text, ok, 1, 0, 0, NULL, NULL) != -2) return 0; }
    size_t n = strlen(text);
    char* out = malloc(n * 2 + 1);
    if (!out) return SDL_ShowSimpleMessageBox(flags, title, text, win);
    const int W = 76;
    size_t o = 0; int col = 0, wrapped = 0;
    for (size_t i = 0; i < n;) {
        if (text[i] == '\n') { out[o++] = '\n'; col = 0; i++; continue; }
        size_t j = i; while (j < n && text[j] != ' ' && text[j] != '\n') j++;    /* a word */
        int len = (int)(j - i);
        if (col > 0 && col + len > W) { while (o > 0 && out[o - 1] == ' ') o--; out[o++] = '\n'; col = 0; wrapped = 1; }
        memcpy(out + o, text + i, (size_t)len); o += (size_t)len; col += len; i = j;
        if (len) wrapped = 0;
        while (i < n && text[i] == ' ') { if (!(wrapped && col == 0)) { out[o++] = ' '; col++; } i++; }
    }
    out[o] = 0;
    int r = SDL_ShowSimpleMessageBox(flags, title, out, win);
    free(out);
    return r;
}

static int g_menu_peek;          /* fullscreen: the menu bar is showing because the mouse is at the top */
static void settings_save(void);

/* ---------------------------------------------------------------- playing with friends far away */
static const char SESSION_HELP[] =
    "Tag mode, visiting other worlds and inviting friends (Pavo) need DS systems close to each other. "
    "This lets friends anywhere play those parts together, up to 4 players.\n\n"
    "How: one of you hosts (Wireless > Play with friends far away > Host), the others join with the code "
    "the host's game shows. When everyone is in, the host presses Start the game. All the games restart together, "
    "each from its own save, and from then on every PC runs every player's DS: yours in the window, your "
    "friends' unseen. Only the buttons travel between the PCs, so the DSes really are side by side - "
    "on every PC at once.\n\n"
    "What to expect:\n"
    "- Save your adventure before hosting or joining: the game restarts.\n"
    "- Everyone needs the same version of this game.\n"
    "- Buttons react a little later than usual (the input delay, a few frames, depending on the distance).\n"
    "- If someone's PC is slow, everyone waits for it while your DSes are talking wirelessly.\n"
    "- The built-in Wi-Fi works as usual (DQVC, the downloads), with the host's files for everyone. Other online servers are off during a session.\n"
    "- Your game saves to your own save as always. Leaving (or closing the game) switches your DS off for the others.\n"
    "- Chat with the box at the bottom left (open its tab; click its line to type, Enter or its arrow sends).\n"
    "- To play with anyone: host with Open to anyone, or Browse open rooms. Your save is backed up first.\n\n"
    "Getting in: the code works on any internet - it connects through a small relay on the internet when the "
    "host's router doesn't let friends in directly (apartment and mobile internet, for example). Where the router "
    "does, the host's game also shows an address that connects directly, with a little less delay. "
    "Windows may ask whether to allow the game on networks: allow it.";

/* start this program again, in a session or not (the save is written first) */
static void restart_with(const char* session) {
    backup_flush();
    if (!session) {                                              /* playing alone again: no open room */
#ifdef _WIN32
        SetEnvironmentVariableA("DQIX_ROOM_OPEN", NULL); SetEnvironmentVariableA("DQIX_ROOM_NOTE", NULL); SetEnvironmentVariableA("DQIX_ROOM_PUBLIC", NULL);
#else
        unsetenv("DQIX_ROOM_OPEN"); unsetenv("DQIX_ROOM_NOTE"); unsetenv("DQIX_ROOM_PUBLIC");
#endif
    }
    settings_save();
    char pos[48] = "";                                           /* the new window where this one is */
    if (g_win && !g_fullscreen) { int x, y; SDL_GetWindowPosition(g_win, &x, &y); snprintf(pos, sizeof pos, "%d,%d", x, y); }
#ifdef _WIN32
    SetEnvironmentVariableA("DQIX_WINPOS", pos[0] ? pos : NULL);
    SetEnvironmentVariableA("DQIX_SESSION", session);
    SetEnvironmentVariableA("DQIX_PLAYER_NAME", g_player_name[0] ? g_player_name : NULL);
    STARTUPINFOW si; memset(&si, 0, sizeof si); si.cb = sizeof si;
    PROCESS_INFORMATION pi;
    wchar_t* cmd = _wcsdup(GetCommandLineW());
    DWORD flags = GetConsoleWindow() ? 0 : CREATE_NO_WINDOW;   /* started without a console (dqix.exe double-clicked): stay without */
    if (CreateProcessW(NULL, cmd, NULL, NULL, FALSE, flags, NULL, NULL, &si, &pi)) {
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        exit(0);
    }
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Dragon Quest IX", "The game couldn't start again by itself. Close it and start it again.", g_win);
#else
    if (pos[0]) setenv("DQIX_WINPOS", pos, 1); else unsetenv("DQIX_WINPOS");
    if (session) setenv("DQIX_SESSION", session, 1); else unsetenv("DQIX_SESSION");
    if (g_player_name[0]) setenv("DQIX_PLAYER_NAME", g_player_name, 1);
    extern char** g_argv;
    char self[1024];
    if (rt_self_exe(self, sizeof self) > 0) execv(self, g_argv);
#endif
}

static int choose(const char* title, const char* text, const char* const* buttons, int n, int def, int cancel);
static void open_discord(void);
static int chat_event(const SDL_Event* e);
#define FIND_PLAYERS "No one to play with yet? The players' Discord is the place to find people."
static int ask_yes(const char* title, const char* text, const char* yes) {
    const char* b[2] = { yes, "Cancel" };
    return choose(title, text, b, 2, 0, 1) == 0;
}

static int ask_name(void) {
    char* t = g_win ? ask_text_any("Your name", "The name your friends see in the session (your hero's name, say):", g_player_name, 24) : NULL;
    if (!t) return g_player_name[0] != 0;
    t[strcspn(t, "\r\n")] = 0;
    if (t[0]) snprintf(g_player_name, sizeof g_player_name, "%s", t);
    free(t);
    settings_save();
    return g_player_name[0] != 0;
}

static void env_set(const char* k, const char* v) {           /* (for the session the game restarts into) */
#ifdef _WIN32
    SetEnvironmentVariableA(k, v); _putenv_s(k, v ? v : "");
#else
    if (v) setenv(k, v, 1); else unsetenv(k);
#endif
}
/* before playing with strangers: the save as it is now, kept in backups/ */
static void room_backup(void) {
#ifdef _WIN32
    _mkdir("backups");
#else
    mkdir("backups", 0755);
#endif
    time_t now = time(NULL); struct tm* t = localtime(&now);
    char path[96]; snprintf(path, sizeof path, "backups/before-open-room-%04d-%02d-%02d-%02d%02d.sav", t->tm_year + 1900, t->tm_mon + 1, t->tm_mday, t->tm_hour, t->tm_min);
    backup_flush();
    uint32_t sz; const uint8_t* img = backup_image(&sz);
    FILE* f = fopen(path, "wb"); if (f) { fwrite(img, 1, sz, f); fclose(f); }
}
/* the open rooms (the relay's list): 1 = joining one (the game restarts) */
static void browse_rooms(void) {
    if (!g_player_name[0] && !ask_name()) return;
    notice("Looking for open rooms..."); present();
    char why[200] = ""; char* t = relay_rooms(why, sizeof why);
    if (!t) { char m[300]; snprintf(m, sizeof m, "The list of open rooms couldn't be loaded: %s.", why); info_box(SDL_MESSAGEBOX_INFORMATION, "Open rooms", m, g_win); return; }
    enum { MAXR = 50 };
    static char code[MAXR][12], item[MAXR][100], right[MAXR][48];
    const char* items[MAXR]; const char* rights[MAXR];
    int n = 0, other = 0, total = 0, players = 0;
    for (char* line = t, *next; line && *line; line = next) {
        next = strchr(line, '\n'); if (next) *next++ = 0;
        if (!strncmp(line, "rooms ", 6)) { sscanf(line, "rooms %d players %d", &total, &players); continue; }
        char* f[6] = { 0 }; int k = 0; char* p = line;
        while (k < 6) { f[k++] = p; char* tab = strchr(p, '\t'); if (!tab) break; *tab = 0; p = tab + 1; }
        if (k < 6) continue;
        if (strcmp(f[4], DQIX_VERSION)) { other++; continue; }          /* (everyone in a session needs the same version) */
        if (atoi(f[3]) >= SESSION_MAX || n >= MAXR) continue;            /* (full) */
        snprintf(code[n], sizeof code[n], "%s", f[0]);
        snprintf(item[n], sizeof item[n], "%s%s%s", f[1], f[2][0] ? ": " : "", f[2]);
        int min = atoi(f[5]);
        snprintf(right[n], sizeof right[n], "%d/%d players, %s", atoi(f[3]), SESSION_MAX, min < 1 ? "just opened" : min == 1 ? "1 minute" : "");
        if (min > 1) snprintf(right[n] + strlen(right[n]), sizeof right[n] - strlen(right[n]), "%d minutes", min);
        items[n] = item[n]; rights[n] = right[n]; n++;
    }
    free(t);
    if (!n) {
        char m[500]; snprintf(m, sizeof m, "No open rooms to join right now%s.\n\nHost one yourself (Host, then Open to anyone) and others can find you here.\n\n" FIND_PLAYERS,
                              other ? " (some are on another version: everyone needs the same one)" : "");
        const char* b[2] = { "Join the Discord", "Back" };
        if (choose("Open rooms", m, b, 2, 1, 1) == 0) open_discord();
        return;
    }
    char title[80]; snprintf(title, sizeof title, "Open rooms: %d, with %d player%s", n, players, players == 1 ? "" : "s");
    int r = list_run(title, items, rights, n, 0, "A / Enter: join     B / Esc: back");
    if (r == -3) {                                                 /* (no in-game list here: the first few as buttons) */
        const char* b[7]; int m = n < 6 ? n : 6;
        for (int i = 0; i < m; i++) b[i] = items[i];
        b[m] = "Back"; r = choose(title, "Choose a room to join:", b, m + 1, 0, m); if (r == m) r = -1;
    }
    if (r < 0 || r >= n) return;
    char q[400]; snprintf(q, sizeof q, "Join %s?\n\nAn open room is played with people you may not know: the chat hides rude words, and you can mute anyone "
                         "in the chat (click their name). Your save is backed up first (in the backups folder), and the game restarts for the session.", items[r]);
    if (!ask_yes("Join an open room", q, "Join")) return;
    room_backup();
    env_set("DQIX_ROOM_OPEN", NULL); env_set("DQIX_ROOM_NOTE", NULL); env_set("DQIX_ROOM_PUBLIC", "1");
    char shown[24]; relay_show_code(code[r], shown, sizeof shown);
    char ses[64]; snprintf(ses, sizeof ses, "join:%s", shown);
    restart_with(ses);
}
static void kick_player(void) {
    SessionInfo si; session_info(&si);
    if (!si.host || si.n < 2) { notice("Only the host can remove a player, while someone else is in the session"); return; }
    const char* b[SESSION_MAX + 1]; int who[SESSION_MAX], m = 0;
    for (int k = 1; k < si.n && k < SESSION_MAX; k++) if (!si.gone[k]) { b[m] = si.names[k]; who[m++] = k; }
    if (!m) return;
    b[m] = "Cancel";
    int r = choose("Remove a player", "Who should leave the session? They're told the host removed them, and their DS is switched off for everyone.", b, m + 1, m, m);
    if (r >= 0 && r < m) session_kick(who[r]);
}

static void session_action(int id) {
    static const char RESTART[] = "\n\nThe game restarts for this: save your adventure first (in the game) if you haven't.";
    switch (id) {
    case MI_SES_HOST: {
        if (!g_player_name[0] && !ask_name()) return;
        char text[900]; snprintf(text, sizeof text, "Host a session: up to 3 others join you.\n\n"
            "For friends: they join with the code your game shows.\n"
            "Open to anyone: your room is also listed for every DQIX Enhanced player (Browse open rooms), with a short note. "
            "In an open room the chat hides rude words, and you can remove a player.%s\n\n" FIND_PLAYERS, RESTART);
        const char* b[4] = { "Host for friends", "Open to anyone", "Join the Discord", "Cancel" }; int r;
        while ((r = choose("Host a session", text, b, 4, 0, 3)) == 2) open_discord();
        if (r != 0 && r != 1) return;
        if (r == 1) {
            char* note = ask_text_any("Open room", "A short note for the room list, so others know what you'd like to do (\"story, chapter 5\", "
                                      "\"grotto farming\", \"new players welcome\"). Or leave it empty:", "", 60);
            if (!note) return;
            note[strcspn(note, "\r\n")] = 0;
            room_backup();
            env_set("DQIX_ROOM_OPEN", "1"); env_set("DQIX_ROOM_NOTE", note); env_set("DQIX_ROOM_PUBLIC", NULL);
            free(note);
        } else { env_set("DQIX_ROOM_OPEN", NULL); env_set("DQIX_ROOM_NOTE", NULL); env_set("DQIX_ROOM_PUBLIC", NULL); }
        char ses[64]; snprintf(ses, sizeof ses, "host:%d", g_session_port);
        restart_with(ses);
        break;
    }
    case MI_SES_JOIN: {
        if (!g_player_name[0] && !ask_name()) return;
        char* t = g_win ? ask_text_any("Join a friend",
            "The code your friend's game shows (like DQ-7KF2-QM4P), or their address (like 203.0.113.7:27900). "
            "The game restarts and connects: save your adventure first if you haven't.\n\n"
            "No code yet? Find people to play with in the players' Discord (Wireless > Play with friends far away).", "", 120) : NULL;
        if (!t) return;
        char* a = t; while (*a == ' ') a++;
        a[strcspn(a, " \r\n")] = 0;
        if (!a[0]) { free(t); return; }
        char ses[200]; snprintf(ses, sizeof ses, "join:%s", a);
        free(t);
        env_set("DQIX_ROOM_OPEN", NULL); env_set("DQIX_ROOM_NOTE", NULL); env_set("DQIX_ROOM_PUBLIC", NULL);
        restart_with(ses);
        break;
    }
    case MI_SES_LEAVE:
        if (!ask_yes("Leave the session", "Leave and play alone? Your DS is switched off for the others; your game restarts "
                     "(it was saved whenever you saved in the game).", "Leave")) return;
        restart_with(NULL);
        break;
    case MI_SES_START: session_start_now(); break;
    case MI_SES_NAME: ask_name(); break;
    case MI_SES_HELP: info_box(SDL_MESSAGEBOX_INFORMATION, "Playing with friends far away", SESSION_HELP, g_win); break;
    case MI_SES_FIND: open_discord(); break;
    case MI_SES_BROWSE: browse_rooms(); break;
    case MI_SES_KICK: kick_player(); break;
    case MI_SES_CHAT_TYPE: if (chat_shown()) chat_type(1); else notice("The chat is there while playing together"); break;
    case MI_SES_CHAT_FOLD: if (chat_shown()) chat_toggle(); else notice("The chat is there while playing together"); break;
    }
}

/* ---------------------------------------------------------------- updates (update.c) */
/* ---------------------------------------------------------------- sending a bug report (GitHub)
 * Nothing is uploaded by the game: it packs the report into one .zip, opens a
 * new GitHub issue in the browser with the details filled in, and opens the
 * folder with the zip so the player can drag it in. Only after a clear
 * warning (GitHub is public), with the save files optional. */
static void url_add(char* out, size_t n, const char* s) {
    size_t k = strlen(out);
    for (; *s && k + 4 < n; s++) {
        unsigned char c = (unsigned char)*s;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') out[k++] = (char)c;
        else { snprintf(out + k, n - k, "%%%02X", c); k += 3; }
    }
    out[k] = 0;
}

/* Mods > Export the game's songs: on a thread of its own (it reads only the ROM), the progress in the title */
static volatile int g_exp_done, g_exp_total, g_exp_running, g_exp_finished;
static void exp_progress(int d, int t) { g_exp_done = d; g_exp_total = t; }
static int exp_thread(void* u) {
    (void)u;
    int n = music_export("music/export", exp_progress);
    g_exp_done = n; g_exp_finished = 1; g_exp_running = 0;
    return 0;
}
static void open_folder(const char* path);
static void music_export_start(void) {
    if (g_exp_running) { notice("Already exporting the songs (%d of %d)", g_exp_done, g_exp_total); return; }
#ifdef _WIN32
    _mkdir("music"); _mkdir("music/export");
#else
    mkdir("music", 0777); mkdir("music/export", 0777);
#endif
    g_exp_running = 1; g_exp_finished = 0; g_exp_done = 0; g_exp_total = 0;
    SDL_Thread* t = SDL_CreateThread(exp_thread, "music export", NULL);
    if (t) { SDL_DetachThread(t); notice("Exporting the game's songs to music\\export..."); }
    else g_exp_running = 0;
}
static void music_export_poll(void) {
    static uint64_t last;
    if (g_exp_running && g_exp_total && SDL_GetPerformanceCounter() - last > g_perf_freq / 2) {
        last = SDL_GetPerformanceCounter(); notice("Exporting the game's songs: %d of %d", g_exp_done, g_exp_total);
    }
    if (g_exp_finished) {
        g_exp_finished = 0;
        notice(g_exp_done ? "Exported %d songs to music\\export (loops.txt has their loop points)" : "Couldn't export the songs (%d)", g_exp_done);
        if (g_exp_done) open_folder("music/export");
    }
}

#ifndef _WIN32
/* A file:// link for SDL_OpenURL (xdg-open, open): the full path, since the
 * paths here are relative to the game's folder ("file://transmog.ini" names a
 * host, so nothing opened), with anything but letters, digits and -._~/
 * written as %XX (a space in "Recomp Library", RecompLauncher's folder). */
static void file_url(char* out, size_t n, const char* path) {
    char full[PATH_MAX + 1];
    if (!realpath(path, full)) {                                 /* not there (yet): the folder + the name */
        char cwd[PATH_MAX];
        if (path[0] == '/' || !getcwd(cwd, sizeof cwd)) snprintf(full, sizeof full, "%s", path);
        else snprintf(full, sizeof full, "%s/%s", cwd, path);
    }
    size_t o = (size_t)snprintf(out, n, "file://");
    for (const unsigned char* p = (const unsigned char*)full; *p && o + 4 < n; p++) {
        if (isalnum(*p) || strchr("-._~/", *p)) out[o++] = (char)*p;
        else o += (size_t)snprintf(out + o, n - o, "%%%02X", *p);
    }
    out[o < n ? o : n - 1] = 0;
}
#endif

static void open_folder(const char* path) {
#ifdef _WIN32
    char full[MAX_PATH]; if (!GetFullPathNameA(path, sizeof full, full, NULL)) return;
    ShellExecuteA(NULL, "open", full, NULL, NULL, SW_SHOWNORMAL);   /* (not explorer.exe started by hand: see update.c) */
#else
    char url[2200]; file_url(url, sizeof url, path); SDL_OpenURL(url);
#endif
}
static void show_in_folder(const char* path) {
#ifdef _WIN32
    char full[MAX_PATH]; if (!GetFullPathNameA(path, sizeof full, full, NULL)) return;
    for (char* p = full; *p; p++) if (*p == '/') *p = '\\';
    extern void menu_win32_show_file(const char* full);
    menu_win32_show_file(full);                                    /* the folder, with the file selected */
#else
    char dir[600]; snprintf(dir, sizeof dir, "%s", path);
    char* s = strrchr(dir, '/'); if (s) *s = 0; else snprintf(dir, sizeof dir, ".");
    char url[2200]; file_url(url, sizeof url, dir);
    SDL_OpenURL(url);
#endif
}

static int choose(const char* title, const char* text, const char* const* buttons, int n, int def, int cancel);
static void report_send(const char* dir, const char* description) {
    static const char* WARN =
        "Send this report to the people working on the game?\n\n"
        "Your browser opens a new bug report on the project's GitHub page, already filled in, and the report's file is copied "
        "for you: in the page you only press Ctrl+V, then Create. You need a free GitHub account (no account: paste it "
        "on the Discord instead).\n\n"
        "Everything on GitHub is public: anyone can see the report and download its file. The file contains:\n"
        "  - a screenshot of the game, and of the window with your display settings\n"
        "  - every button you pressed since the game started\n"
        "  - your save file (your characters' names and progress), at the start and now, if ticked below\n"
        "  - your description\n"
        "  - the game's version, log and settings: your graphics card, the Wi-Fi settings and the console's made-up ID; "
        "after playing with friends also their names and the host's internet address\n"
        "  - timing measurements\n\n"
        "Nothing is sent until you press Submit on GitHub.";
    int with_saves = 1;
    const char* b[2] = { "Open GitHub", "Don't send" };
    int r = choice_any("Send the bug report", WARN, b, 2, 0, 1, "Include my save file (it makes the problem much easier to find)", &with_saves);
    if (r < 0) {                                                  /* no Windows dialog: three buttons instead of the tick */
        const char* b3[3] = { "Send with my save", "Send without my save", "Don't send" };
        int r3 = choose("Send the bug report", WARN, b3, 3, 0, 2);
        if (r3 == 2) return;
        with_saves = r3 == 0; r = 0;
    }
    if (r != 0) return;
    char zip[400];
    if (!report_zip(dir, with_saves, zip, sizeof zip)) { info_box(SDL_MESSAGEBOX_ERROR, "Send the bug report", "The report couldn't be packed. It is still in the reports folder.", g_win); return; }
    const char* zname = strrchr(zip, '/'); zname = zname ? zname + 1 : zip;
    char title[160] = "Bug report (" DQIX_VERSION ")";
    if (description && description[0]) {
        char first[90]; snprintf(first, sizeof first, "%s", description);
        first[strcspn(first, "\r\n")] = 0;
        if (strlen(first) > 70) strcpy(first + 67, "...");
        snprintf(title, sizeof title, "%s (" DQIX_VERSION ")", first);
    }
    int copied = clipboard_set_file(zip);                       /* Ctrl+V in the page attaches it */
    static char body[6000];
    snprintf(body, sizeof body,
             "%s"
             "**Version:** %s (%s)\n**Mode:** %s\n**Graphics:** %s\n\n**What happened:**\n%s\n\n"
             "**Report file:** `%s`%s%s\n",
             copied ? "## \U0001F449 Click here and press Ctrl+V to attach your report, then press Create\n"
                      "_(Delete this line if you like. The report is attached once you see a link like `[v32-....zip](...)` below.)_\n\n"
                    : "## \U0001F449 Drag the report file from the folder that just opened into this box, then press Create\n\n",
             DQIX_VERSION,
#ifdef _WIN32
             "Windows",
#elif defined(__APPLE__)
             "macOS",
#else
             "Linux",
#endif
             g_classic ? "Classic" : "Enhanced", g_gl ? gl_renderer_name() : "software",
             description && description[0] ? description : "(please describe what you did and what went wrong)",
             zname, with_saves ? "" : " (without the save file)", copied ? "" : " (in the folder that opened)");
    static char url[16000];
    snprintf(url, sizeof url, "https://github.com/" UPDATE_REPO "/issues/new?labels=bug&title=");
    url_add(url, sizeof url, title);
    strncat(url, "&body=", sizeof url - strlen(url) - 1);
    url_add(url, sizeof url, body);
    if (!copied) show_in_folder(zip);
    if (SDL_OpenURL(url) != 0) {
        char m[600]; snprintf(m, sizeof m, "The browser didn't open. Go to https://github.com/%s/issues/new and attach %s.", UPDATE_REPO, zip);
        info_box(SDL_MESSAGEBOX_INFORMATION, "Send the bug report", m, g_win);
    }
    /* the two steps left, until the player says it's done */
    static const char STEPS[] =
        "Almost done - 2 steps in the page that just opened:\n\n"
        "  1.  Click in the big text box and press  Ctrl+V\n"
        "        (this attaches your report: a link to the file appears)\n\n"
        "  2.  Press  Create  (the green button)\n\n"
        "No GitHub account? Press Ctrl+V in a message on the Discord (" DISCORD_INVITE ") instead.\n\n"
        "Ctrl+V did nothing? Press Copy again, or Show the file and drag it into the box.";
    static const char STEPS_DRAG[] =
        "Almost done - 2 steps:\n\n"
        "  1.  Drag the report file from the folder that opened into the big text box on the page\n\n"
        "  2.  Press  Create  (the green button)\n\n"
        "No GitHub account? Drop the file in a message on the Discord (" DISCORD_INVITE ") instead.";
    const char* sb[3] = { "Done", copied ? "Copy again" : "Show the file", "Show the file" };
    for (;;) {
        int r = choose("Send the bug report", copied ? STEPS : STEPS_DRAG, sb, copied ? 3 : 2, 0, 0);
        if (r == 1 && copied) { clipboard_set_file(zip); notice("The report is copied: press Ctrl+V in the page"); }
        else if (r == 1 || r == 2) show_in_folder(zip);
        else break;
    }
    g_next_frame = SDL_GetPerformanceCounter();
}

/* A message with buttons: Windows' own dialog (buttons sized to their words),
 * SDL's elsewhere. Returns the chosen button's index, or `cancel`. */
static int choose(const char* title, const char* text, const char* const* buttons, int n, int def, int cancel) {
    int r = choice_any(title, text, buttons, n, def, cancel, NULL, NULL);
    if (r >= 0) return r;
    SDL_MessageBoxButtonData b[8];
    if (n > 8) n = 8;
    for (int i = 0; i < n; i++) {
        b[i].flags = (i == def ? SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT : 0) | (i == cancel ? SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT : 0);
        b[i].buttonid = i; b[i].text = buttons[i];
    }
    const SDL_MessageBoxData d = { SDL_MESSAGEBOX_INFORMATION, g_win, title, text, n, b, NULL };
    int out = cancel;
    if (SDL_ShowMessageBox(&d, &out) != 0 || out < 0) return cancel;
    return out;
}

/* Esc, the window's X or Alt+F4: ask first (an accidental Esc lost hours of
 * play). "Keep playing" is the default, so Enter doesn't quit either. */
static void quit_ask(void) {
    if (!g_confirm_quit || getenv("DQIX_NO_CONFIRM")) exit(0);
    static int asking;
    if (asking) return;
    asking = 1;
    static const char* b[2] = { "Quit", "Keep playing" };
    static const char TEXT[] = "Quit Dragon Quest IX?\n\nAnything since you last saved in the game will be lost.";
    int dont = 0;
    int r = choice_any("Quit", TEXT, b, 2, 1, 1, "Don't ask again", &dont);
    if (r < 0) r = choose("Quit", TEXT, b, 2, 1, 1);
    asking = 0;
    g_next_frame = SDL_GetPerformanceCounter();                 /* the game waited: don't race to catch up */
    if (r != 0) return;
    if (dont) { g_confirm_quit = 0; settings_save(); }
    exit(0);
}

/* ---------------------------------------------------------------- research mode (research.c)
 * Asked once: a new player the second time the game starts, a player from before the first time
 * after the update. Then every play session is sent when the game closes (no question: they said
 * yes knowing), and "Research mode" is in the window's title. Help > Research mode is a tick that turns it on
 * and off; Help > About research mode shows this text again. */
static const char RESEARCH_TEXT[] =
    "DQIX Enhanced already plays the whole game beautifully: every quest, every battle, multiplayer with friends.\n\n"
    "But under the hood, most of Dragon Quest IX is still a mystery. We run its code without fully understanding it. "
    "That's what a decompilation changes: it turns the game's code into readable instructions we can study and rewrite.\n\n"
    "With a decompilation, nothing about DQIX is off-limits:\n"
    "- Rework the core gameplay: battles, vocations, skills, alchemy, the economy\n"
    "- New places, characters, quests and events inside the game world\n"
    "- Multiplayer rebuilt in ways the DS never allowed\n"
    "- Fixes and improvements that reach deep inside the game\n"
    "It turns DQIX from a game we preserve into a game we can keep building on, together.\n\n"
    "You can help just by playing. With research mode on, each time you close the game it sends us a recording of your "
    "session, so we can replay it and see how the game's code behaves. Every place you visit and everything you do helps us "
    "map more of the game, especially rare events, the post-game and anything off the beaten path.\n\n"
    "What's sent: your button presses, the save you started from and ended with (with your characters' names removed), the game's "
    "settings, which parts of the game's code ran, and which map you were on and when you were in a battle (the same as "
    "replaying your session would show). Nothing else from your PC. It's anonymous, so sessions can't be traced back to you.\n\n"
    "You can turn research mode on or off at any time in Help > Research mode.";

static int research_can_run(void) {                  /* a normal play: not a replay, a test or another player's console */
    if (getenv("DQIX_RESEARCH_TEST")) return !session_requested();   /* tests: headless, scripted input */
    return !g_headless && !session_requested() && !getenv("DQIX_INPUT_FILE") && !getenv("DQIX_INPUT") && !getenv("DQIX_NO_RESEARCH");
}
static void research_ask(void) {
    static const char* b[2] = { "Count me in", "No thanks" };
    int r = choose("Help unlock the future of DQIX Enhanced", RESEARCH_TEXT, b, 2, -1, 1);
    g_research_asked = 1;
    g_research = r == 0;
    research_set_on(g_research && research_can_run());
    settings_save();
    if (g_research) notice("Research mode is on: thank you! Each session is sent when you close the game");
    menu_sync();                                                /* the tick in Help */
    g_next_frame = SDL_GetPerformanceCounter();                 /* the game waited: don't race to catch up */
}
static void research_toggle(void) {                             /* Help > Research mode: just the tick */
    g_research = !g_research;
    g_research_asked = 1;                                       /* (chosen: the popup won't ask) */
    research_set_on(g_research && research_can_run());
    settings_save();
    if (g_research) notice("Research mode is on: thank you! Each session is sent when you close the game");
    else notice("Research mode is off: nothing more is sent");
}
static void research_about(void) {                              /* Help > About research mode */
    if (g_research) { info_box(SDL_MESSAGEBOX_INFORMATION, "About research mode (it's on: thank you!)", RESEARCH_TEXT, g_win); return; }
    static const char* b[2] = { "Count me in", "Close" };
    if (choose("About research mode", RESEARCH_TEXT, b, 2, -1, 1) == 0) { g_research = 0; research_toggle(); }
    g_next_frame = SDL_GetPerformanceCounter();
}
static void research_frame(void) {
    if (g_research_asked > 0 || !research_can_run() || g_frame < 900 || !g_win || getenv("DQIX_MENU_TEST")) return;
    int now = g_research_asked < 0 ? g_settings_existed : g_play_sessions >= 2;   /* a player from before / the second start */
    if (!now) { if (g_research_asked < 0) { g_research_asked = 0; settings_save(); } return; }
    if (ingame_menu_is_open() || ingame_dialog_is_on() || g_paused) return;
    research_ask();
}

/* the settings a replay needs (nothing personal: no name, no number) */
static void research_settings(char* out, size_t n) {
    static const char* keep[] = { "settings_version", "mode", "language", "downloadable_content", "walk_any_direction", "transmog",
                                  "layout", "widescreen_popout", "widescreen_battle_hud", "single_screen", "swap_screens" };
    out[0] = 0;
    FILE* f = fopen(SETTINGS, "r");
    if (!f) return;
    char line[256]; size_t used = 0;
    while (fgets(line, sizeof line, f)) {
        char key[64];
        if (sscanf(line, " %63[^= ] =", key) != 1) continue;
        for (size_t i = 0; i < sizeof keep / sizeof keep[0]; i++)
            if (!strcmp(key, keep[i]) && used + strlen(line) < n) { strcpy(out + used, line); used += strlen(line); break; }
    }
    fclose(f);
}
static int quick_cheats_on(void) {                    /* the Cheats menu's own cheats (cheats.c) */
    for (int id = MI_CH_INF_HP; id <= MI_CH_ITEMS99; id++) if (cheats_checked(id)) return 1;
    for (int id = MI_CH_COUP; id <= MI_CH_NO_FLEE; id++) if (cheats_checked(id)) return 1;
    return cheats_checked(MI_CH_FS0 + 1) || cheats_checked(MI_CH_FS0 + 2) || !cheats_checked(MI_CH_XP0);
}

typedef struct { char path[400]; uint8_t* data; size_t n; SDL_atomic_t done; int ok; char why[200]; } ResearchSend;
static int research_send_thread(void* p) {
    ResearchSend* s = (ResearchSend*)p;
    s->ok = relay_research_send(s->data, s->n, s->why, sizeof s->why);
    if (s->ok) remove(s->path);                                 /* kept by the relay: not needed here */
    SDL_AtomicSet(&s->done, 1);
    return 0;
}
static ResearchSend* research_send_start(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    if (len <= 0 || len > 4 * 1024 * 1024) { fclose(f); remove(path); return NULL; }   /* (more than the relay takes) */
    ResearchSend* s = calloc(1, sizeof *s);
    s->data = malloc((size_t)len);
    s->n = fread(s->data, 1, (size_t)len, f);
    fclose(f);
    snprintf(s->path, sizeof s->path, "%s", path);
    SDL_Thread* t = SDL_CreateThread(research_send_thread, "research", s);
    if (!t) { free(s->data); free(s); return NULL; }
    SDL_DetachThread(t);
    return s;
}

/* at exit: this session, if it can be replayed and is long enough; what can't be sent now goes next time */
static void research_at_exit(void) {
    if (!research_on() || !research_can_run()) return;
    const char* why = research_tainted();
    if (!why && quick_cheats_on()) why = "cheats are on";
    if (!why && (getenv("DQIX_CARD_INSTANT") || getenv("DQIX_MOD_METAL"))) why = "a startup option is on";   /* (fast forward: only the pace) */
    {   const char* m = getenv("DQIX_RESEARCH_MIN");               /* tests: frames instead of 3 minutes */
        if (!why && g_frame < (m ? strtoull(m, NULL, 10) : 60ull * 60 * 3)) why = "short"; }
    if (why) { fprintf(stderr, "research: this session isn't sent (%s)\n", why); return; }
    char settings[2048], zip[400];
    research_settings(settings, sizeof settings);
    if (!research_package(settings, zip, sizeof zip)) return;
    if (g_win) SDL_SetWindowTitle(g_win, "Dragon Quest IX - sending your research session (thank you!)...");
    ResearchSend* s = research_send_start(zip);
    for (int ms = 0; s && ms < 15000 && !SDL_AtomicGet(&s->done); ms += 50) SDL_Delay(50);   /* at most 15 s, then next time */
    fprintf(stderr, "research: session %s\n", s && SDL_AtomicGet(&s->done) && s->ok ? "sent" : "kept, to send next time");
}

/* at start: research mode on (if chosen), the sessions not sent last time (this version's only:
 * an older version's can't be replayed any more), and the exit hook */
static int research_pending_thread(void* unused) {
    (void)unused;
    char prefix[64]; snprintf(prefix, sizeof prefix, "%s-", DQIX_VERSION);
    char names[32][300]; int n = 0;
#ifdef _WIN32
    WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA("research\\*.zip", &fd);
    if (h != INVALID_HANDLE_VALUE) { do { if (n < 32) snprintf(names[n++], sizeof names[0], "research/%s", fd.cFileName); } while (FindNextFileA(h, &fd)); FindClose(h); }
#else
    DIR* d = opendir("research");
    if (d) { struct dirent* e; while ((e = readdir(d))) if (strstr(e->d_name, ".zip") && n < 32) snprintf(names[n++], sizeof names[0], "research/%s", e->d_name); closedir(d); }
#endif
    for (int i = 0; i < n; i++) {
        if (strncmp(names[i] + 9, prefix, strlen(prefix))) { remove(names[i]); continue; }
        ResearchSend* s = research_send_start(names[i]);
        while (s && !SDL_AtomicGet(&s->done)) SDL_Delay(200);
    }
    return 0;
}
static void research_start(void) {
    if (g_play_sessions < 1000000) g_play_sessions++;
    settings_save();
    if (!research_can_run()) return;
    research_set_on(g_research);
    atexit(research_at_exit);                                   /* (runs before settings_save and SDL_Quit: registered after them) */
    if (g_research) { SDL_Thread* t = SDL_CreateThread(research_pending_thread, "research-pending", NULL); if (t) SDL_DetachThread(t);
                      notice("Research mode is on (Help menu)"); }
}

/* Game > Save file: a copy of your save anywhere, or a save from another copy
 * of the game or an emulator (raw .sav like melonDS's, DeSmuME's .dsv with its
 * footer). The save in use is kept in save-backups/ first; the game then
 * starts again with the new one. */
static void save_export(void) {
    char path[1024];
    {   char dir[1000]; int r = browse("Export your save to", 1, dir, sizeof dir);   /* inside the game: a folder, then a dated name */
        if (r == 0) return;
        if (r == 1) {
            time_t now = time(NULL); struct tm* t = localtime(&now);
            snprintf(path, sizeof path, "%s%cdqix-%04d%02d%02d-%02d%02d.sav", dir, PATH_SEP, t->tm_year + 1900, t->tm_mon + 1, t->tm_mday, t->tm_hour, t->tm_min);
            goto have_path;
        }
    }
    if (!file_dialog(g_win, 1, "Export your save", "DS save (*.sav)|*.sav|All files (*.*)|*.*", "dqix.sav", path, sizeof path)) {
#ifndef _WIN32
        notice("Your save is %s, next to the game: copy that file", backup_path());
#endif
        return;
    }
have_path:
    backup_flush();
    uint32_t n; const uint8_t* img = backup_image(&n);
    FILE* f = fopen(path, "wb");
    if (!f || fwrite(img, 1, n, f) != n) { if (f) fclose(f); info_box(SDL_MESSAGEBOX_ERROR, "Export your save", "The file couldn't be written there.", g_win); return; }
    fclose(f);
    {   char m[1300]; snprintf(m, sizeof m, "Your save was copied to:\n\n%s", path);
        info_box(SDL_MESSAGEBOX_INFORMATION, "Export your save", m, g_win); }
    notice("Save exported");
}
static void save_backup_copy(char* out, size_t n) {           /* the save in use -> save-backups/dqix-<date>.sav */
    out[0] = 0;
#ifdef _WIN32
    _mkdir("save-backups");
#else
    mkdir("save-backups", 0755);
#endif
    time_t now = time(NULL); struct tm* t = localtime(&now);
    snprintf(out, n, "save-backups/dqix-%04d%02d%02d-%02d%02d%02d.sav", t->tm_year + 1900, t->tm_mon + 1, t->tm_mday, t->tm_hour, t->tm_min, t->tm_sec);
    uint32_t sz; const uint8_t* img = backup_image(&sz);
    FILE* f = fopen(out, "wb");
    if (!f) { out[0] = 0; return; }
    fwrite(img, 1, sz, f); fclose(f);
}
static void restart_with(const char* session);
static void save_import(void) {
    if (session_requested()) { info_box(SDL_MESSAGEBOX_INFORMATION, "Import a save", "Leave the session first (Wireless menu).", g_win); return; }
    char path[1024];
    int got = browse("Import a save from", 0, path, sizeof path);          /* inside the game */
    if (got == 0) return;
    if (got != 1 && !file_dialog(g_win, 0, "Import a save", "DS saves (*.sav;*.dsv;*.bin)|*.sav;*.dsv;*.bin|All files (*.*)|*.*", NULL, path, sizeof path)) {
#ifndef _WIN32
        notice("Put the save next to the game as %s (the game not running)", backup_path());
#endif
        return;
    }
    static uint8_t buf[1 << 20];
    FILE* f = fopen(path, "rb");
    size_t n = f ? fread(buf, 1, sizeof buf, f) : 0;
    if (f) fclose(f);
    /* DQIX's save is 64 KB; emulators add a footer (DeSmuME) or keep a bigger chip's size */
    uint32_t size = n >= 0x10000 ? 0x10000 : (uint32_t)n;
    if (!size || backup_check_image(buf, size) == 0) {
        info_box(SDL_MESSAGEBOX_ERROR, "Import a save", "That file isn't a Dragon Quest IX save (or it is damaged). Nothing was changed.", g_win);
        return;
    }
    char text[1400], kept[300];
    snprintf(text, sizeof text, "Use this save?\n\n%s\n\nThe game starts again with it. Your current save is kept as a copy in the save-backups folder, next to the game. (To keep both adventures, use Save slots instead.)", path);
    if (!ask_yes("Import a save", text, "Import and restart")) return;
    save_backup_copy(kept, sizeof kept);
    if (!kept[0]) { info_box(SDL_MESSAGEBOX_ERROR, "Import a save", "Your current save couldn't be copied to save-backups, so nothing was changed.", g_win); return; }
    backup_replace(buf, size);
    restart_with(NULL);
}

/* Game > Save file > Save slots: up to ten adventures, each its own save file
 * (saveslots.c). Switching writes the save, then the game starts again with the
 * other file; the game itself never knows. */
static int read_save_file(const char* path, uint8_t* buf, uint32_t* size) {   /* 1: a DQIX save, in buf */
    FILE* f = fopen(path, "rb");
    size_t n = f ? fread(buf, 1, 1 << 20, f) : 0;
    if (f) fclose(f);
    *size = n >= 0x10000 ? 0x10000 : (uint32_t)n;
    return *size && backup_check_image(buf, *size) != 0;
}
static int write_save_file(const char* path, const uint8_t* buf, uint32_t size) {
    FILE* f = fopen(path, "wb");
    if (!f) return 0;
    int ok = fwrite(buf, 1, size, f) == size;
    return fclose(f) == 0 && ok;
}
/* ---------------------------------------------------------------- Snapshots (snapshot.h)
 * <game folder>/snapshots/<save name>/slot1..8, auto1..3 and undo.dqxs: each save slot has its own, so a snapshot always goes with
 * the adventure it was made in. Taken and loaded by the emulation at the next moment both CPUs wait (a few frames); this side asks,
 * and says what came of it. The game's save file is never touched. */
enum { SN_SLOTS = 8, SN_AUTOS = 3, SN_UNDO = SN_SLOTS + SN_AUTOS, SN_N };
static SnapInfo* g_sn_info;                                   /* each one's header and preview (sn_scan) */
static unsigned char g_sn_have[SN_N];
static int g_sn_scanned;
static int g_sn_quiet;                                        /* the take that was asked for is an automatic one: no message */
static uint64_t g_sn_auto_at;                                 /* the frame the next automatic snapshot is due at */

static int sn_blocked(void) { return session_requested() || session_running() || g_hidden; }
static void sn_say(const char* title, const char* fmt, ...) {
    char t[300]; va_list ap; va_start(ap, fmt); vsnprintf(t, sizeof t, fmt, ap); va_end(ap);
    notice("%s: %s", title, t);
    if (g_win && g_gl) ingame_toast(title, t, 3000);
}
static void sn_stem(char* out, size_t n) {                    /* "dqix" for dqix.sav, "dqix-slot2" for the second adventure */
    const char* p = slots_boot_path(); const char* a = strrchr(p, '/'); const char* b = strrchr(p, '\\');
    if (b > a) a = b;
    snprintf(out, n, "%s", a ? a + 1 : p);
    char* d = strrchr(out, '.'); if (d) *d = 0;
    if (!out[0]) snprintf(out, n, "dqix");
}
static void sn_path(int e, char* out, size_t n) {
    char stem[200]; sn_stem(stem, sizeof stem);
    if (e == SN_UNDO) snprintf(out, n, "snapshots/%s/undo.dqxs", stem);
    else if (e >= SN_SLOTS) snprintf(out, n, "snapshots/%s/auto%d.dqxs", stem, e - SN_SLOTS + 1);
    else snprintf(out, n, "snapshots/%s/slot%d.dqxs", stem, e + 1);
}
static void sn_mkdirs(void) {
    char stem[200], d[400]; sn_stem(stem, sizeof stem); snprintf(d, sizeof d, "snapshots/%s", stem);
#ifdef _WIN32
    _mkdir("snapshots"); _mkdir(d);
#else
    mkdir("snapshots", 0755); mkdir(d, 0755);
#endif
}
static const char* sn_name(int e) {
    static char b[SN_N][40];
    if (e == SN_UNDO) snprintf(b[e], sizeof b[e], "the undo snapshot");
    else if (e >= SN_SLOTS) snprintf(b[e], sizeof b[e], "automatic snapshot %d", e - SN_SLOTS + 1);
    else snprintf(b[e], sizeof b[e], "slot %d", e + 1);
    return b[e];
}
static int sn_entry_of(const char* path) {                    /* the entry a file name is, or -1 */
    const char* b = strrchr(path, '/'); const char* c = strrchr(path, '\\'); if (c > b) b = c; b = b ? b + 1 : path;
    int n; if (sscanf(b, "slot%d.dqxs", &n) == 1 && n >= 1 && n <= SN_SLOTS) return n - 1;
    if (sscanf(b, "auto%d.dqxs", &n) == 1 && n >= 1 && n <= SN_AUTOS) return SN_SLOTS + n - 1;
    if (!strcmp(b, "undo.dqxs")) return SN_UNDO;
    return -1;
}
static void sn_scan(void) {
    if (g_sn_scanned) return;
    if (!g_sn_info) g_sn_info = calloc(SN_N, sizeof *g_sn_info);
    if (!g_sn_info) return;
    for (int e = 0; e < SN_N; e++) { char p[1100]; sn_path(e, p, sizeof p); g_sn_have[e] = rt_snap_info(p, &g_sn_info[e]) == NULL; }
    g_sn_scanned = 1;
}
static void sn_when(int e, char* out, size_t n) {
    time_t t = (time_t)g_sn_info[e].when; struct tm* lt = localtime(&t);
    if (lt) strftime(out, n, "%b %d, %H:%M", lt); else snprintf(out, n, "?");
}
static void sn_take(int e, int quiet) {
    if (sn_blocked()) { sn_say("Snapshots", "not possible while playing with others"); return; }
    char p[1100]; sn_mkdirs(); sn_path(e, p, sizeof p);
    g_sn_quiet = quiet; snapshot_take(p);
}
static void sn_load(int e) {
    if (sn_blocked()) { sn_say("Snapshots", "not possible while playing with others"); return; }
    g_sn_scanned = 0; sn_scan();
    if (!g_sn_info || !g_sn_have[e]) { sn_say("Snapshots", e == SN_UNDO ? "nothing to undo yet" : "%s is empty (Ctrl+F5 takes a snapshot)", sn_name(e)); return; }
    char p[1100], u[1100]; sn_mkdirs(); sn_path(e, p, sizeof p); sn_path(SN_UNDO, u, sizeof u);
    snapshot_load(p, e == SN_UNDO ? NULL : u);               /* (every load first keeps the game as it is: Undo goes back) */
}
/* once a frame: the answer to what was asked, the block while playing with others, and the automatic snapshots */
static void sn_frame(void) {
    snapshot_block(sn_blocked());
    { static int was = -1; int b = sn_blocked(); if (b != was) { was = b; menu_sync(); } }   /* (the menu is made before a session is known: grey the items once it is) */
    static unsigned seen; SnapResult r; unsigned seq = snapshot_result(&r);
    if (seq != seen) {
        seen = seq; g_sn_scanned = 0;
        int e = sn_entry_of(r.path);
        if (r.kind == 1 && r.ok) { if (!g_sn_quiet) sn_say("Snapshot taken", "the game as it is now is in %s", e >= 0 ? sn_name(e) : "a file"); g_sn_quiet = 0; }
        else if (r.kind == 1) { g_sn_quiet = 0; sn_say("Snapshot not taken", "%s", r.msg); }
        else if (r.kind == 2 && r.ok) {
            sn_say("Snapshot loaded", "%s. %s", e >= 0 ? sn_name(e) : "a file", e == SN_UNDO ? "Back to before the last load." : "Game > Snapshots > Undo goes back.");
            if (rom_is_eur()) settings_save();                /* (the snapshot's language is the game's now) */
            g_sn_auto_at = g_frame + 5 * 60 * 60; menu_sync();
        } else if (r.kind == 2 || r.kind == 0) {
            if (g_win) { const char* ok[1] = { "OK" }; choose("Snapshot", r.msg, ok, 1, 0, 0); }
            else LOG_WARN("snapshot: %s\n", r.msg);
        }
    }
    if (g_snap_auto && g_win && !sn_blocked() && !snapshot_busy()) {
        if (!g_sn_auto_at || g_sn_auto_at > g_frame + 5 * 60 * 60) g_sn_auto_at = g_frame + 5 * 60 * 60;
        if (g_frame >= g_sn_auto_at) {
            g_sn_auto_at = g_frame + 5 * 60 * 60;
            g_sn_scanned = 0; sn_scan();
            int pick = SN_SLOTS;                              /* an empty one, else the oldest of the three */
            for (int i = SN_SLOTS; i < SN_SLOTS + SN_AUTOS; i++) {
                if (!g_sn_have[i]) { pick = i; break; }
                if (g_sn_have[pick] && g_sn_info[i].when < g_sn_info[pick].when) pick = i;
            }
            sn_take(pick, 1);
        }
    }
}
static const uint32_t* sn_picture(int row, int* w, int* h) {
    if (!g_sn_info || row < 0 || row >= SN_N || !g_sn_have[row]) return NULL;
    *w = SNAP_PREV_W; *h = SNAP_PREV_H; return g_sn_info[row].preview;
}
static void snapshots_window(void) {
    if (sn_blocked()) { info_box(SDL_MESSAGEBOX_INFORMATION, "Snapshots", "Snapshots are not possible while playing with others (loading one would put the players out of step).", g_win); return; }
    if (!g_gl || !g_win || g_hidden) { info_box(SDL_MESSAGEBOX_INFORMATION, "Snapshots", "The list of snapshots is inside the game window (Enhanced mode). Ctrl+F5 and Ctrl+F7 take and load the quick snapshot anywhere.", g_win); return; }
    int sel = g_snap_slot - 1;
    for (;;) {
        g_sn_scanned = 0; sn_scan();
        static char itxt[SN_N][120], rtxt[SN_N][40]; const char* items[SN_N]; const char* rights[SN_N];
        for (int e = 0; e < SN_N; e++) {
            char when[40] = ""; if (g_sn_have[e]) sn_when(e, when, sizeof when);
            if (e == SN_UNDO) snprintf(itxt[e], sizeof itxt[e], "Undo:  %s", g_sn_have[e] ? when : "nothing yet (the game as it was before the last load)");
            else if (e >= SN_SLOTS) snprintf(itxt[e], sizeof itxt[e], "Automatic %d:  %s", e - SN_SLOTS + 1, g_sn_have[e] ? when : "empty");
            else snprintf(itxt[e], sizeof itxt[e], "Slot %d:  %s", e + 1, g_sn_have[e] ? when : "empty");
            snprintf(rtxt[e], sizeof rtxt[e], "%s", e == g_snap_slot - 1 ? "quick slot" : "");
            items[e] = itxt[e]; rights[e] = rtxt[e];
        }
        g_list_picture = sn_picture;
        int r = list_run("Snapshots: the game as it was at a moment", items, rights, SN_N, sel, "A / Enter: choose     B / Esc: back");
        g_list_picture = NULL;
        if (r < 0) return;
        sel = r;
        enum { A_LOAD, A_TAKE, A_QUICK, A_DELETE, A_BACK };
        const char* opt[5]; int act[5], k = 0;
#define OPT(a, t) do { opt[k] = t; act[k] = a; k++; } while (0)
        if (g_sn_have[r]) OPT(A_LOAD, "Load it (the game as it is now is kept: Undo)");
        if (r < SN_SLOTS) { OPT(A_TAKE, g_sn_have[r] ? "Replace it with the game as it is now" : "Take a snapshot here"); if (r != g_snap_slot - 1) OPT(A_QUICK, "Make this the quick slot (Ctrl+F5 / Ctrl+F7)"); }
        if (g_sn_have[r]) OPT(A_DELETE, "Delete it");
        OPT(A_BACK, "Back");
#undef OPT
        char title[100]; snprintf(title, sizeof title, "%s", itxt[r]);
        g_list_picture = sn_picture;
        int c = list_run(title, opt, NULL, k, 0, "A / Enter: choose     B / Esc: back");
        g_list_picture = NULL;
        if (c < 0 || act[c] == A_BACK) continue;
        char text[300], p[1100]; sn_path(r, p, sizeof p);
        switch (act[c]) {
        case A_LOAD: sn_load(r); return;
        case A_TAKE:
            if (g_sn_have[r]) { snprintf(text, sizeof text, "Replace the snapshot in %s (made %s) with the game as it is now?", sn_name(r), itxt[r] + strcspn(itxt[r], ":") + 3);
                                if (!ask_yes("Snapshots", text, "Replace")) break; }
            sn_take(r, 0); return;
        case A_QUICK: g_snap_slot = r + 1; settings_save(); sn_say("Snapshots", "the quick slot is %s", sn_name(r)); break;
        case A_DELETE:
            snprintf(text, sizeof text, "Delete the snapshot in %s? (Your save file is not touched.)", sn_name(r));
            if (ask_yes("Snapshots", text, "Delete")) { remove(p); g_sn_scanned = 0; }
            break;
        }
    }
}
static const char* SNAP_HELP =
    "A snapshot is the whole game as it is at one moment, kept in a file (like an emulator's save state). Take one at any time, then come back to exactly that moment later: "
    "the picture, the music, the battle, everything.\n\n"
    "Ctrl+F5 takes a snapshot into the quick slot, Ctrl+F7 loads it again. Game > Snapshots > All snapshots (Ctrl+Shift+F5) shows 8 slots with a picture of each, "
    "3 automatic ones (one every 5 minutes of play, when the automatic snapshot is on) and Undo: every load first keeps the game as it was.\n\n"
    "Your save file is never part of a snapshot: loading one never changes it, and saving at a save point works as usual afterwards. A snapshot goes with the adventure "
    "(save slot) it was made in, and only loads in the same version of the game and the same game (USA / Europe): then it also loads on another computer (copy the "
    "folder snapshots\\<save name> from the game's folder).\n\n"
    "A snapshot is taken at the next moment the game is idle (a fraction of a second), and not while the game uses the wireless connection. "
    "Not possible while playing with others (Wireless > Play with friends far away): there everyone's game must be the same.";

static void slot_label(int n, char* out, size_t sz) {
    SlotInfo si; slot_info(n, &si);
    const char* nm = slot_name(n);
    if (nm[0]) snprintf(out, sz, "Slot %d:  %s%s%s%s", n, nm, si.adventure && si.hero[0] ? "  (" : "", si.adventure ? si.hero : "", si.adventure && si.hero[0] ? ")" : "");
    else if (si.adventure) snprintf(out, sz, "Slot %d:  %s", n, si.hero[0] ? si.hero : "an adventure");
    else if (si.exists) snprintf(out, sz, "Slot %d:  no adventure yet", n);
    else snprintf(out, sz, "Slot %d:  empty", n);
}
static void save_slots(void) {
    if (session_requested()) { info_box(SDL_MESSAGEBOX_INFORMATION, "Save slots", "Leave the session first (Wireless menu).", g_win); return; }
    if (!g_gl || !g_win || g_hidden) { info_box(SDL_MESSAGEBOX_INFORMATION, "Save slots", "Save slots are chosen inside the game window (Enhanced mode).", g_win); return; }
    backup_flush();                                              /* (the slot in use, as it is now) */
    static uint8_t buf[1 << 20];
    int sel = slots_active() - 1;
    for (;;) {
        static char itxt[SLOTS_MAX][160], rtxt[SLOTS_MAX][80]; const char* items[SLOTS_MAX]; const char* rights[SLOTS_MAX];
        for (int i = 0; i < SLOTS_MAX; i++) {
            int n = i + 1; SlotInfo si; slot_info(n, &si);
            slot_label(n, itxt[i], sizeof itxt[i]);
            if (n == slots_active()) snprintf(rtxt[i], sizeof rtxt[i], "playing now");
            else if (si.exists) { struct tm* t = localtime(&si.saved); if (t) strftime(rtxt[i], sizeof rtxt[i], "saved %b %d, %H:%M", t); else rtxt[i][0] = 0; }
            else rtxt[i][0] = 0;
            items[i] = itxt[i]; rights[i] = rtxt[i];
        }
        int r = list_run("Save slots: each one is an adventure of its own", items, rights, SLOTS_MAX, sel,
                         "A / Enter: choose a slot     B / Esc: back");
        if (r < 0) return;
        sel = r;
        int n = r + 1; SlotInfo si; slot_info(n, &si);
        char path[1100]; slot_path(n, path, sizeof path);
        char title[200]; slot_label(n, title, sizeof title);
        enum { A_PLAY, A_NEW, A_COPY_HERE, A_IMPORT, A_RENAME, A_COPY_TO, A_REMOVE, A_BACK };
        const char* opt[8]; int act[8], k = 0;
#define OPT(a, t) do { opt[k] = t; act[k] = a; k++; } while (0)
        if (n == slots_active()) {
            OPT(A_RENAME, "Name this slot");
            OPT(A_COPY_TO, "Copy this adventure to an empty slot");
        } else if (si.exists) {
            OPT(A_PLAY, "Play this slot (the game starts again)");
            OPT(A_RENAME, "Name this slot");
            OPT(A_REMOVE, "Empty this slot (its save goes to save-backups)");
        } else {
            OPT(A_NEW, "Start a new adventure here (the game starts again)");
            OPT(A_COPY_HERE, "Copy the adventure you're playing here");
            OPT(A_IMPORT, "Import a save into this slot...");
            OPT(A_RENAME, "Name this slot");
        }
        OPT(A_BACK, "Back");
#undef OPT
        int c = list_run(title, opt, NULL, k, 0, "A / Enter: choose     B / Esc: back");
        if (c < 0 || act[c] == A_BACK) continue;
        char text[700];
        switch (act[c]) {
        case A_PLAY:
        case A_NEW:
            snprintf(text, sizeof text, act[c] == A_NEW ?
                     "Start a new adventure in slot %d?\n\nYour current adventure is saved in its own slot as it is now (what the game last saved). "
                     "The game starts again, and you create a new hero." :
                     "Play slot %d?\n\nYour current adventure stays in its own slot as the game last saved it: save in the game first if you want to keep "
                     "your latest progress. The game starts again with the other slot.", n);
            if (!ask_yes("Save slots", text, act[c] == A_NEW ? "New adventure" : "Play it")) break;
            backup_flush();
            slots_set_active(n);
            restart_with(NULL);
            break;
        case A_COPY_HERE:
        case A_COPY_TO: {
            uint32_t sz; const uint8_t* img = backup_image(&sz);
            int to = n;
            if (act[c] == A_COPY_TO) { to = 0; for (int i = 1; i <= SLOTS_MAX; i++) { SlotInfo o; slot_info(i, &o); if (i != slots_active() && !o.exists) { to = i; break; } } }
            if (!to) { info_box(SDL_MESSAGEBOX_INFORMATION, "Save slots", "Every slot is in use. Empty one first.", g_win); break; }
            char dst[1100]; slot_path(to, dst, sizeof dst);
            backup_flush();
            if (!write_save_file(dst, img, sz)) { info_box(SDL_MESSAGEBOX_ERROR, "Save slots", "That slot's file couldn't be written.", g_win); break; }
            notice("Copied to slot %d (as the game last saved it)", to);
            sel = to - 1;
            break;
        }
        case A_IMPORT: {
            char from[1024]; uint32_t sz;
            int got = browse("Import a save into this slot from", 0, from, sizeof from);
            if (got != 1) break;
            if (!read_save_file(from, buf, &sz)) { info_box(SDL_MESSAGEBOX_ERROR, "Save slots", "That file isn't a Dragon Quest IX save (or it is damaged). Nothing was changed.", g_win); break; }
            if (!write_save_file(path, buf, sz)) { info_box(SDL_MESSAGEBOX_ERROR, "Save slots", "That slot's file couldn't be written.", g_win); break; }
            snprintf(text, sizeof text, "The save is in slot %d now. Play it?\n\nThe game starts again with it; your current adventure stays in its own slot.", n);
            if (ask_yes("Save slots", text, "Play it")) { backup_flush(); slots_set_active(n); restart_with(NULL); }
            break;
        }
        case A_RENAME: {
            char pr[120]; snprintf(pr, sizeof pr, "A name for slot %d (leave it empty for the hero's name):", n);
            char* t = ask_text_any("Name this slot", pr, slot_name(n), 40);
            if (t) { slot_set_name(n, t); free(t); }
            break;
        }
        case A_REMOVE: {
            snprintf(text, sizeof text, "Empty slot %d?\n\nIts save isn't deleted: it's moved to the save-backups folder, next to the game, "
                     "so you can bring it back with Import.", n);
            if (!ask_yes("Save slots", text, "Empty it")) break;
#ifdef _WIN32
            _mkdir("save-backups");
#else
            mkdir("save-backups", 0755);
#endif
            time_t now = time(NULL); struct tm* t = localtime(&now);
            char dst[300]; snprintf(dst, sizeof dst, "save-backups/slot%d-%04d%02d%02d-%02d%02d%02d.sav", n, t->tm_year + 1900, t->tm_mon + 1, t->tm_mday, t->tm_hour, t->tm_min, t->tm_sec);
            FILE* f = fopen(path, "rb"); uint32_t sz = f ? (uint32_t)fread(buf, 1, 1 << 20, f) : 0; if (f) fclose(f);
            if (!write_save_file(dst, buf, sz) || remove(path) != 0) { info_box(SDL_MESSAGEBOX_ERROR, "Save slots", "That slot couldn't be emptied. Nothing was lost.", g_win); break; }
            slot_set_name(n, "");
            notice("Slot %d is empty (its save is in save-backups)", n);
            break;
        }
        }
    }
}

static void update_go(const char* branch, const char* version) {
    if (session_requested()) { info_box(SDL_MESSAGEBOX_INFORMATION, "Update", "Leave the session first (Wireless menu), then update.", g_win); return; }
    if (!update_project_dir()) {
        info_box(SDL_MESSAGEBOX_INFORMATION, "Update", "This copy of the game wasn't made with BUILD.bat, so it can't update itself. "
                 "Download the new version from https://github.com/" UPDATE_REPO " instead.", g_win);
        return;
    }
    char text[700];
    snprintf(text, sizeof text, "Update to %s?\n\nThe game closes, downloads %s, builds it from your ROM again (a few minutes; "
             "a window shows how far it is) and starts again. Your saves, settings and extras are kept, and the current "
             "version is kept in the update folder in case you want to go back (update\\rollback.bat).", version, version);
    { const char* b[2] = { "Update", "Cancel" }; if (choose("Update", text, b, 2, 0, 1) != 0) return; }
    backup_flush();
    settings_save();
    if (g_win) SDL_SetWindowTitle(g_win, "Dragon Quest IX - downloading the update...");
    char err[200] = "";
    if (update_install(branch, version, err, sizeof err)) exit(0);
    char m[400]; snprintf(m, sizeof m, "The update couldn't be downloaded: %s.", err);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Update", m, g_win);
}

/* the players' Discord: news of every version, help (Help > Join the Discord, the update dialogs) */
#define UPDATE_DISCORD_LINE "\n\nJoin the players' Discord to see what's new, get help or ask questions."
static void open_discord(void) {
    if (SDL_OpenURL(DISCORD_INVITE) != 0)
        info_box(SDL_MESSAGEBOX_INFORMATION, "Join the Discord", "The browser didn't open. The invite: " DISCORD_INVITE, g_win);
}

/* at start: a newer stable version */
static void update_offer(const UpdateInfo* u) {
    if (!u->ok || !update_newer(u->stable, DQIX_VERSION) || !strcmp(u->stable, g_update_skip) || session_requested()) return;
    /* the nightly too, when it's newer still: an optional second choice */
    int nightly = u->nightly[0] && strcmp(u->nightly, u->stable) && update_newer(u->nightly, u->stable);
    char text[700];
    snprintf(text, sizeof text, "Dragon Quest IX %s is available (you have %s).\n\nUpdate now?%s%s", u->stable, DQIX_VERSION,
             nightly ? "\n\nOr try the nightly version, with the newest work but less testing." : "", UPDATE_DISCORD_LINE);
    char upd[64], ngt[64];
    snprintf(upd, sizeof upd, "Update to %s", u->stable);
    snprintf(ngt, sizeof ngt, "Install nightly %s", u->nightly);
    const char* b[5]; int id[5], nb = 0;
    id[nb] = 1; b[nb++] = upd;
    if (nightly) { id[nb] = 2; b[nb++] = ngt; }
    id[nb] = 4; b[nb++] = "Join the Discord";
    id[nb] = 3; b[nb++] = "Skip this version";
    id[nb] = 0; b[nb++] = "Later";
    int r;
    while ((r = choose("Update available", text, b, nb, 0, nb - 1)) >= 0 && r < nb && id[r] == 4) open_discord();   /* (and back here) */
    if (r < 0 || r >= nb) return;
    if (id[r] == 1) update_go("stable", u->stable);
    else if (id[r] == 2) update_go("main", u->nightly);
    else if (id[r] == 3) { snprintf(g_update_skip, sizeof g_update_skip, "%s", u->stable); settings_save(); }
}

/* Help > Check for updates */
static void update_menu(void) {
    if (g_win) SDL_SetWindowTitle(g_win, "Dragon Quest IX - checking for updates...");
    UpdateInfo u; update_check_now(&u);
    if (!u.ok) {
        char m[300]; snprintf(m, sizeof m, "Couldn't check for updates: %s.", u.error[0] ? u.error : "no answer");
        info_box(SDL_MESSAGEBOX_INFORMATION, "Updates", m, g_win);
        return;
    }
    const char* tag_s = update_newer(u.stable, DQIX_VERSION) ? " (newer)" : !strcmp(u.stable, DQIX_VERSION) ? " (this one)" : " (older)";
    const char* tag_n = update_newer(u.nightly, DQIX_VERSION) ? " (newer)" : !strcmp(u.nightly, DQIX_VERSION) ? " (this one)" : " (older)";
    char back[200] = "";
    if (update_newer(DQIX_VERSION, u.stable))
        snprintf(back, sizeof back, "\n\nInstalling stable goes back to %s, an older version than this one. Your saves and settings are kept.", u.stable);
    char text[1100];
    snprintf(text, sizeof text,
             "This copy: %s\n\nStable: %s%s\nTested; recommended for everyone.\n\nNightly: %s%s\nThe newest work: new features "
             "and fixes first, but less tested.%s\n\nFriends playing together need the same version.%s",
             DQIX_VERSION, u.stable, tag_s, u.nightly, tag_n, back, UPDATE_DISCORD_LINE);
    char bs[64], bn[64];
    snprintf(bs, sizeof bs, "Install stable %s", u.stable);
    snprintf(bn, sizeof bn, "Install nightly %s", u.nightly);
    const char* b[4]; int id[4], nb = 0;
    if (strcmp(u.stable, DQIX_VERSION)) { id[nb] = 1; b[nb++] = bs; }
    if (strcmp(u.nightly, DQIX_VERSION) && strcmp(u.nightly, u.stable)) { id[nb] = 2; b[nb++] = bn; }
    id[nb] = 4; b[nb++] = "Join the Discord";
    id[nb] = 0; b[nb++] = "Close";
    int r;
    while ((r = choose("Updates", text, b, nb, nb - 1, nb - 1)) >= 0 && r < nb && id[r] == 4) open_discord();   /* (and back here) */
    if (r < 0 || r >= nb) return;
    if (id[r] == 1) update_go("stable", u.stable);
    else if (id[r] == 2) update_go("main", u.nightly);
}

/* the lobby: until everyone is in */
static void present(void);
static void do_action(int id);
static void lobby_draw(void) {
    SessionInfo si; session_info(&si);
    static int copied;
    if (si.host && si.ready && !copied) { if (si.reach != 3) SDL_SetClipboardText(si.address); copied = 1; }
    for (int s = 0; s < 2; s++) for (int i = 0; i < 256 * 192; i++) g_screen[s][i] = s ? 0x10203Au : 0x0B1830u;
    uint32_t* top = g_screen[0]; uint32_t* bot = g_screen[1];
    const uint32_t W = 0xFFFFFFu, Y = 0xFFD860u, G = 0xA8B8D8u, R = 0xFF8080u;
    if (!text_ready()) {                                     /* no font: the title bar says it */
        char t[300]; snprintf(t, sizeof t, "Session: %s (Enter = start, Esc = cancel)", si.state == 2 ? (si.host ? si.address : "waiting for the host") : si.message);
        if (g_win) SDL_SetWindowTitle(g_win, t);
        present(); return;
    }
    int y = 6;
    text_draw(top, 256, 192, 8, y, 15, Y, "Playing with friends far away"); y += 22;
    if (si.state == 5) { text_wrap(top, 256, 192, 8, y, 240, 12, R, si.message); text_wrap(bot, 256, 192, 8, 8, 240, 12, G, "Esc: back (the game restarts on its own)."); present(); return; }
    if (si.host) {
        if (!si.ready) { text_draw(top, 256, 192, 8, y, 12, W, "Getting ready for friends..."); y += 18; }
        else {
            text_draw(top, 256, 192, 8, y, 12, G, si.reach == 2 ? "Give your friends this code:" :
                                                  si.reach == 3 ? "Same house only:" : "Give your friends this address:"); y += 15;
            text_draw(top, 256, 192, 12, y, 15, W, si.address); y += 19;
            text_draw(top, 256, 192, 12, y, 10, G, "(copied - paste it into a message)"); y += 15;
            y = text_wrap(top, 256, 192, 8, y, 240, 10, G, si.hint);
        }
    } else {
        text_draw(top, 256, 192, 8, y, 12, G, si.state == 1 ? "Connecting to" : "Connected to"); y += 15;
        text_draw(top, 256, 192, 12, y, 14, W, si.address); y += 20;
        if (si.state == 2) text_wrap(top, 256, 192, 8, y, 240, 12, G, "You're in. Waiting for the host to start the session.");
    }
    int by = 6;
    text_draw(bot, 256, 192, 8, by, 13, Y, "Players"); by += 18;
    for (int k = 0; k < si.n && si.state >= 2; k++) {
        char line[96];
        if (k == si.me) snprintf(line, sizeof line, "%d.  %s  (you)", k + 1, si.names[k]);
        else if (si.host && k > 0) snprintf(line, sizeof line, "%d.  %s  (%d ms)", k + 1, si.names[k], si.ping_ms[k]);
        else snprintf(line, sizeof line, "%d.  %s", k + 1, si.names[k]);
        text_draw(bot, 256, 192, 14, by, 13, W, line); by += 17;
    }
    by = 128;
    if (si.message[0]) by = text_wrap(bot, 256, 192, 8, by, 240, 10, G, si.message);
    text_wrap(bot, 256, 192, 8, 164, 240, 11, Y, si.host ? (si.n >= 2 ? "Enter: start (everyone is here)    Esc: cancel" : "Waiting for friends...    Esc: cancel")
                                                         : "Esc: cancel");
    { static int calls; const char* shot = getenv("DQIX_LOBBY_SHOT");     /* tests: the lobby after a few seconds */
      if (shot && ++calls == 120) save_bmp_screens((const uint32_t(*)[256 * 192])g_screen, shot); }
    present();
}

/* The lobby inside the game (every system): the address or code, who is
 * here, and Start / Copy / Cancel as the menu's buttons. */
static void lobby_ingame(void) {
    SessionInfo si; session_info(&si);
    g_lobby_dlg = 1;
    static int kind = -1;                                       /* the buttons shown: 0 host, 1 host can start, 2 joining, 3 failed */
    int want = si.state == 5 ? 3 : !si.host ? 2 : (si.state == 2 && si.n >= 2) ? 1 : 0;
    char text[2400]; size_t o = 0;
#define ADD(...) do { if (o < sizeof text) o += (size_t)snprintf(text + o, sizeof text - o, __VA_ARGS__); } while (0)
    if (si.host) {
        ADD("%s\n", !si.ready ? "Getting ready for friends..." : si.reach == 2 ? "Give your friends this code (they choose Join a friend and type it):" :
                     si.reach == 3 ? "Only friends in the same house can join (this PC's home address):" : "Give your friends this address (they choose Join a friend):");
        if (si.ready) ADD("\n%s\n", si.address);
    } else ADD("%s %s\n", si.state == 1 ? "Connecting to" : "Connected to", si.address);
    for (int k = 0; k < si.n && si.state >= 2 && k < 4; k++)
        ADD("\n%d. %s%s", k + 1, si.names[k], k == si.me ? "  (you)" : k == 0 ? "  (host)" : "");
    if (si.state >= 2 && si.n) ADD("\n");
    if (si.message[0]) ADD("\n%s", si.message);
    else if (si.host) ADD("\n%s", si.n >= 2 ? "When everyone is here, choose Start the game." : "Waiting for friends to join (up to 3)...");
    if (si.host && si.n < 2 && si.state != 5) ADD("\n\n%s", FIND_PLAYERS);
    else if (si.state == 2) ADD("\nYou're in. The game starts when the host chooses Start.");
#undef ADD
    if (!ingame_dialog_is_on() || want != kind) {
        static const char* B0[3] = { "Copy the code", "Join the Discord", "Cancel" }, *B1[3] = { "Start the game", "Copy the code", "Cancel" }, *B2[1] = { "Cancel" }, *B3[1] = { "Back" };
        int r = ingame_dialog_is_on() ? -1 : ingame_dialog_result(NULL);
        if (kind >= 0 && r >= 0) {                              /* a button was chosen */
            const char* b = kind == 0 ? B0[r] : kind == 1 ? B1[r] : kind == 2 ? B2[r] : B3[r];
            if (!strcmp(b, "Start the game")) { if (want == 1) session_start_now(); }
            else if (!strcmp(b, "Copy the code")) { if (si.ready) { SDL_SetClipboardText(si.address); notice("Copied: %s", si.address); } }
            else if (!strcmp(b, "Join the Discord")) open_discord();
            else if (si.state == 5) restart_with(NULL);
            else if (ask_yes("Cancel", "Stop and play alone? The game restarts.", "Stop")) restart_with(NULL);
        }
        if (ingame_dialog_is_on()) ingame_dialog_cancel();
        kind = want;
        if (kind == 0) ingame_dialog_begin("Playing with friends far away", text, B0, 3, 0, 2, NULL, 0);
        else if (kind == 1) ingame_dialog_begin("Playing with friends far away", text, B1, 3, 0, 2, NULL, 0);
        else if (kind == 2) ingame_dialog_begin("Playing with friends far away", text, B2, 1, 0, 0, NULL, 0);
        else ingame_dialog_begin("Playing with friends far away", text, B3, 1, 0, 0, NULL, 0);
    }
    ingame_dialog_update("Playing with friends far away", text);
}

/* Windows: the same in a window of its own, with buttons (only without OpenGL now) */
static void lobby_window(void) {
    if (g_gl && g_win) { session_window_close(); lobby_ingame(); return; }
    SessionInfo si; session_info(&si);
    if (!g_win || si.state == 3 || si.state == 4 || !session_window_open(g_win)) { session_window_close(); return; }
    SessionWindow w; memset(&w, 0, sizeof w);
    w.host = si.host; w.failed = si.state == 5; w.can_start = si.host && si.state == 2 && si.n >= 2;
    if (si.host) {
        snprintf(w.heading, sizeof w.heading, "%s", !si.ready ? "Getting ready for friends..." :
                 si.reach == 2 ? "Give your friends this code (they choose Join a friend and type it):" :
                 si.reach == 3 ? "Only friends in the same house can join (this PC's home address):" :
                                 "Give your friends this address (they choose Join a friend and paste it):");
        if (si.ready) snprintf(w.address, sizeof w.address, "%s", si.address);
        snprintf(w.hint, sizeof w.hint, "%s", si.ready ? si.hint : "");
    } else {
        snprintf(w.heading, sizeof w.heading, "%s", si.state == 1 ? "Connecting to:" : "Connected to:");
        snprintf(w.address, sizeof w.address, "%s", si.address);
        snprintf(w.hint, sizeof w.hint, "%s", si.state == 2 ? "You're in. The game starts when the host presses Start." : "");
    }
    for (int k = 0; k < si.n && si.state >= 2 && k < 4; k++) {
        if (k == si.me) snprintf(w.players[k], sizeof w.players[k], "%d.   %s   (you)", k + 1, si.names[k]);
        else if (si.host && k > 0) snprintf(w.players[k], sizeof w.players[k], "%d.   %s   (ping %d ms)", k + 1, si.names[k], si.ping_ms[k]);
        else snprintf(w.players[k], sizeof w.players[k], "%d.   %s%s", k + 1, si.names[k], k == 0 ? "   (host)" : "");
        w.n_players = k + 1;
    }
    if (si.state == 5) snprintf(w.status, sizeof w.status, "%s", si.message);
    else if (si.host) snprintf(w.status, sizeof w.status, "%s%s%s", si.message, si.message[0] ? "\n" : "",
                               si.n >= 2 ? "When everyone is here, press Start the game." : "Waiting for friends to join (up to 3)...");
    else snprintf(w.status, sizeof w.status, "%s", si.message);
    session_window_update(&w);
    switch (session_window_action()) {
    case 1: if (w.can_start) session_start_now(); break;
    case 2: if (si.state == 5) restart_with(NULL); else if (ask_yes("Cancel", "Stop and play alone? The game restarts.", "Stop")) restart_with(NULL); break;
    }
}

static void lobby_hook(void) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        int mi = menu_command(&e);
        if (mi) { do_action(mi); continue; }
        if (e.type == SDL_QUIT) exit(0);
        if (chat_event(&e)) continue;                           /* (players can talk in the lobby) */
        if (g_gl && g_win && ingame_menu_is_open()) {            /* the lobby inside the game: its buttons */
            int act = 0;
            if (e.type == SDL_KEYDOWN) ingame_menu_key(e.key.keysym.scancode, &act);
            else if (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEWHEEL) {
                int dw, dh, ww, wh; SDL_GL_GetDrawableSize(g_win, &dw, &dh); SDL_GetWindowSize(g_win, &ww, &wh);
                SDL_Event c = e;
                if (ww > 0 && wh > 0) {
                    if (c.type == SDL_MOUSEMOTION) { c.motion.x = c.motion.x * dw / ww; c.motion.y = c.motion.y * dh / wh; }
                    else if (c.type != SDL_MOUSEWHEEL) { c.button.x = c.button.x * dw / ww; c.button.y = c.button.y * dh / wh; }
                }
                ingame_menu_mouse(&c, &act);
            }
            continue;
        }
        if (e.type == SDL_KEYDOWN && !e.key.repeat) {
            SDL_Scancode k = e.key.keysym.scancode;
            SessionInfo si; session_info(&si);
            if (k == SDL_SCANCODE_ESCAPE) { if (si.state == 5) restart_with(NULL); else if (ask_yes("Cancel", "Stop and play alone? The game restarts.", "Stop")) restart_with(NULL); }
            if ((k == SDL_SCANCODE_RETURN || k == SDL_SCANCODE_KP_ENTER) && si.host && si.n >= 2) session_start_now();
        }
    }
    menu_sync();
    {   /* DQIX_SESSION_AUTOSTART=n (tests): the host starts once n players are in */
        static int want = -1; if (want < 0) { const char* e = getenv("DQIX_SESSION_AUTOSTART"); want = e ? atoi(e) : 0; }
        SessionInfo si; session_info(&si);
        if (want > 0 && si.host && si.state == 2 && si.n >= want) { session_start_now(); want = 0; }
    }
    { int act = 0; ingame_menu_pad(g_pad, &act, SDL_GetTicks()); }
    chat_frame();
    lobby_window();
    lobby_draw();
    SDL_Delay(30);
}

/* waiting for a friend's DS: keep the window alive */
/* while this console waits for another (sessions): keep the window alive and say why it stands still */
static void idle_pump(void) {
    if (!g_win) return;
    SDL_PumpEvents();
    static uint64_t last;
    uint64_t now = SDL_GetPerformanceCounter();
    if (now - last < g_perf_freq / 2) return;
    last = now;
    double w = air_waiting_ms();
    if (w < 1500) return;
    char d[300], t[400]; int k;
    if (!air_wait_describe(d, sizeof d, &k)) return;
    char* paren = strstr(d, " ("); if (paren) *paren = 0;                /* the numbers are for the log */
    snprintf(t, sizeof t, "Dragon Quest IX - %s (%.0f s) - details in session\\front.log", d, w / 1000.0);
    SDL_SetWindowTitle(g_win, t);
}

/* Presets (v34.2): one choice sets the graphics and the layout together, so the
 * separate options (still under Graphics and View) can't be left in a mix that
 * clashes. Nothing is a switch: choosing another preset is how one is left. */
static int preset_current(void) {
    int plain = !g_side_by_side && !g_corner && !g_wide && !g_two && !g_single;
    if (!g_classic) {
        if (g_res_auto || g_scale3d != 4 || !g_wide || g_side_by_side || g_two || g_opt.lcd) return 0;
        if (g_wide_dyn) return g_wide_pop ? 0 : MI_P_DYN;
        return g_wide_pop ? MI_P_BASIC_DUAL : MI_P_BASIC;
    }
    if ((g_gl && !g_opt.lcd) || g_swap) return 0;                 /* (Classic Mode comes with the DS Lite screen, the screens not swapped) */
    if (plain) return g_opt.shell && g_gl ? MI_P_CL_SHOWDS : MI_P_CL_STACKED;
    if (g_side_by_side && !g_single) return MI_P_CL_SIDE;
    if (g_corner && !g_wide && !g_single) return MI_P_CL_CORNER;
    if (g_two && !g_single) return MI_P_CL_TWO;
    return 0;
}
static void preset_apply(int id) {
    int enhanced = id <= MI_P_DYN;
    if (!g_gl && (enhanced || id == MI_P_CL_SHOWDS || id == MI_P_CL_CORNER || id == MI_P_CL_TWO)) return;   /* (they need OpenGL) */
    if (g_classic != !enhanced) { g_classic = !enhanced; apply_mode(); g_fps_t0 = 0; }
    if (enhanced) { g_res_auto = 0; if (g_scale3d != 4) { g_scale3d = 4; gl_render_set_scale(4); } g_opt.lcd = 0; }   /* (widescreen: no DS Lite screen filter) */
    g_side_by_side = g_corner = g_wide = g_two = g_single = 0; g_small_hide = 0; g_wide_pop = 0;
    g_swap = 0;                                                   /* (the screens the DS's way round: a swap left on from before is undone) */
    if (!enhanced && g_gl) g_opt.lcd = 1;                         /* Classic Mode: the DS Lite screen filter too */
    switch (id) {
    case MI_P_BASIC: case MI_P_BASIC_DUAL: g_wide = 1; g_wide_dyn = 0; g_wide_pop = id == MI_P_BASIC_DUAL; break;
    case MI_P_DYN: g_wide = 1; g_wide_dyn = 1; break;
    case MI_P_CL_STACKED: g_opt.shell = 0; break;
    case MI_P_CL_SHOWDS: g_opt.shell = 1; default_console_color(); break;   /* (the photo of a real DS Lite) */
    case MI_P_CL_SIDE: g_side_by_side = 1; break;
    case MI_P_CL_CORNER: g_corner = 1; break;
    case MI_P_CL_TWO: g_two = 1; break;
    }
    static const char* const NAME[] = { "Basic Widescreen", "Basic Widescreen, two monitors", "Dynamic Widescreen", "Classic, stacked",
                                        "Classic, the DS shown", "Classic, side by side", "Classic, small screen in the corner", "Classic, two monitors" };
    notice("%s", NAME[id - MI_P_BASIC]);
}
/* Once, after an old transmog.ini became outfits (transmog.c). */
static void transmog_converted_message(void) {
    char where[600], msg[1000], range[16];
    int n = transmog_converted(where, sizeof where);
    if (!n) return;
    if (n > 1) snprintf(range, sizeof range, "s 1-%d", n); else snprintf(range, sizeof range, " 1");
    snprintf(msg, sizeof msg, "Transmog has outfits now. The looks from your transmog.ini became outfit%s, worn by the same "
             "characters (Mods > Outfits).\n\nThe old file was renamed %s%s and isn't used anymore: delete it whenever you like.\n\n"
             "Mods > How transmog works explains the rest.", range, where, strpbrk(where, "/\\") ? "" : " (next to the game)");
    info_box(SDL_MESSAGEBOX_INFORMATION, "Transmog outfits", msg, g_win);
}
/* Mods > Outfits: up to TM_OUTFITS looks, each in a file of its own (transmog.h), built like the save
 * slots: choose one, then make it, put it on a party member, change a piece from a list of the game's
 * items, save a party member's looks in it, edit, name, import, export or empty it. wearing.ini keeps
 * who wears which. */
static void outfit_label(int n, const TmOutfit* o, int exists, char* out, size_t sz) {
    if (!exists) { snprintf(out, sz, "%d   (empty)", n); return; }
    snprintf(out, sz, "%d   %s", n, o->name[0] ? o->name : "(no name)");
}
static const int TM_ORDER[TM_SLOTS] = { 4, 0, 2, 1, 3, 5, 6, 7 };   /* head, torso, arms, legs, feet, weapon, shield, accessory */
static void outfit_summary(int n, const TmOutfit* o, char* out, size_t sz) {
    char who[120]; transmog_worn_by(n, who, sizeof who);
    out[0] = 0; size_t w = 0; int k = 0;
    if (who[0]) w = (size_t)snprintf(out, sz, "on %s   ", who);
    for (int s = 0; s < TM_SLOTS; s++) k += o->look[s] != -1;
    if (!k) snprintf(out + w, w < sz ? sz - w : 0, "all as worn");
    else if (k == TM_SLOTS) snprintf(out + w, w < sz ? sz - w : 0, "every slot");
    else for (int i = 0, j = 0; i < TM_SLOTS && w < sz; i++) {
        int s = TM_ORDER[i];
        if (o->look[s] != -1) w += (size_t)snprintf(out + w, sz - w, "%s%s", j++ ? ", " : "", g_tm_slot_names[s]);
    }
}
/* which party member (0..3), or -1; names: the party's, for the list; each with the outfit they wear */
static int pick_member(const char* title, uint8_t names[TM_PARTY][17]) {
    static char lab[TM_PARTY][40], rgt[TM_PARTY][40]; const char* items[TM_PARTY]; const char* rights[TM_PARTY]; int idx[TM_PARTY], n = 0;
    for (int k = 0; k < TM_PARTY; k++) {
        if (!transmog_party_name(k, names[k])) continue;
        snprintf(lab[n], sizeof lab[n], "%d   %s", k + 1, (const char*)names[k]);
        int w = transmog_wearing(names[k]);
        if (w) snprintf(rgt[n], sizeof rgt[n], "wears outfit %d", w); else rgt[n][0] = 0;
        items[n] = lab[n]; rights[n] = rgt[n]; idx[n] = k; n++;
    }
    if (!n) { info_box(SDL_MESSAGEBOX_INFORMATION, "Outfits", "There is no party yet: load your adventure first.", g_win); return -1; }
    int r = list_run(title, items, rights, n, 0, "A / Enter: choose     B / Esc: back");
    return r < 0 ? -1 : idx[r];
}
static void outfit_changed(void) { transmog_load(NULL); transmog_refresh(); }   /* an outfit's file changed: whoever wears it too */

/* The game's equipment by slot, with names (transmog_items.txt, written from the ROM in the game's language). */
typedef struct { int id; char name[60]; } TmItem;
static TmItem* g_tm_items; static int g_tm_nitems, g_tm_items_lang = -1;
static int tm_items_load(void) {
    if (g_tm_items_lang == g_fw_language && g_tm_nitems) return g_tm_nitems;
    if (transmog_write_items(TM_DIR "/transmog_items.txt", g_fw_language) < 0) return 0;
    FILE* f = fopen(TM_DIR "/transmog_items.txt", "r");
    if (!f) return 0;
    free(g_tm_items); g_tm_items = NULL; g_tm_nitems = 0; int cap = 0;
    char line[300];
    while (fgets(line, sizeof line, f)) {
        int id, k = 0;
        if (sscanf(line, " %d %n", &id, &k) != 1 || id < 12000) continue;
        if (g_tm_nitems == cap) { cap = cap ? cap * 2 : 1024; TmItem* t = realloc(g_tm_items, sizeof *t * (size_t)cap); if (!t) break; g_tm_items = t; }
        TmItem* it = &g_tm_items[g_tm_nitems++];
        it->id = id; snprintf(it->name, sizeof it->name, "%s", line + k); it->name[strcspn(it->name, "\r\n")] = 0;
    }
    fclose(f);
    g_tm_items_lang = g_fw_language;
    return g_tm_nitems;
}
static const char* tm_item_name(int id) {
    for (int i = 0; i < g_tm_nitems; i++) if (g_tm_items[i].id == id) return g_tm_items[i].name;
    return "";
}
static const char* tm_name_for(int id) { return tm_items_load() ? tm_item_name(id) : NULL; }   /* for the outfit files */
/* What was ignored in an outfit file: "head = 13621: Debora's dress is a torso piece, not a head piece". */
static int outfit_bad_text(const TmOutfit* o, char* out, size_t sz) {
    size_t w = 0; int k = 0; out[0] = 0;
    for (int i = 0; i < TM_SLOTS && w < sz; i++) {
        int s = TM_ORDER[i], v = o->bad[s];
        if (!v) continue;
        int is = transmog_item_slot(v); const char* nm = is >= 0 ? tm_item_name(v) : "";
        if (is >= 0 && is != s && nm[0]) w += (size_t)snprintf(out + w, sz - w, "\n%s = %d: %s is a %s piece, not a %s piece",
                                                        g_tm_slot_names[s], v, nm, g_tm_slot_names[is], g_tm_slot_names[s]);
        else if (is >= 0 && is != s) w += (size_t)snprintf(out + w, sz - w, "\n%s = %d: a %s number, not a %s one",
                                                        g_tm_slot_names[s], v, g_tm_slot_names[is], g_tm_slot_names[s]);
        else w += (size_t)snprintf(out + w, sz - w, "\n%s = %d: there is no such %s piece in this game",
                                   g_tm_slot_names[s], v, g_tm_slot_names[s]);
        k++;
    }
    return k;
}
/* The outfit files edited outside the game: what in them was ignored is said once, then each is written
 * again the game's way (the ignored lines: worn). */
static void outfits_check(void) {
    char msg[3000]; size_t w = 0; msg[0] = 0;
    for (int n = 1; n <= TM_OUTFITS; n++) {
        char p[600], bad[800]; TmOutfit o; transmog_outfit_path(n, p, sizeof p);
        if (!transmog_outfit_read(p, &o)) continue;
        if (outfit_bad_text(&o, bad, sizeof bad) && w < sizeof msg)
            w += (size_t)snprintf(msg + w, sizeof msg - w, "%sOutfit %d (%s):%s", w ? "\n\n" : "", n, o.name, bad);
        transmog_outfit_tidy(p);
    }
    if (w && g_gl && g_win && !g_hidden) {
        char full[3300];
        snprintf(full, sizeof full, "Some lines in your outfit files can't be used, so those slots show what is really worn:\n\n%s\n\n"
                 "Mods > Outfits > Change a piece lists only what fits each slot.", msg);
        info_box(SDL_MESSAGEBOX_WARNING, "Outfits", full, g_win);
    }
}
static void look_text(int look, char* out, size_t sz) {
    if (look == -1) snprintf(out, sz, "as worn");
    else if (look == TM_EMPTY) snprintf(out, sz, "nothing");
    else { const char* nm = tm_item_name(look); snprintf(out, sz, "%s%s(%d)", nm, nm[0] ? "  " : "", look); }
}
/* Change a piece: a slot, then the look from the list of the game's items of that slot. */
static void outfit_pieces(int n, const char* path, TmOutfit* o) {
    tm_items_load();
    static const int LO[TM_SLOTS] = { 13000, 16000, 14000, 17000, 12000, 19000, 21000, 18000 };   /* (transmog.c's slots) */
    static const int HI[TM_SLOTS] = { 13999, 16999, 15999, 17999, 12999, 20999, 21999, 18999 };
    int sel = 0;
    for (;;) {
        static char lab[TM_SLOTS][24], rgt[TM_SLOTS][90]; const char* items[TM_SLOTS]; const char* rights[TM_SLOTS];
        for (int i = 0; i < TM_SLOTS; i++) {
            int s = TM_ORDER[i];
            snprintf(lab[i], sizeof lab[i], "%s", g_tm_slot_names[s]);
            look_text(o->look[s], rgt[i], sizeof rgt[i]);
            items[i] = lab[i]; rights[i] = rgt[i];
        }
        char title[120], dflt[24]; snprintf(dflt, sizeof dflt, "Outfit %d", n);
        if (!strcmp(o->name, dflt) || !o->name[0]) snprintf(title, sizeof title, "Outfit %d: change a piece", n);
        else snprintf(title, sizeof title, "Outfit %d, %s: change a piece", n, o->name);
        int r = list_run(title, items, rights, TM_SLOTS, sel, "A / Enter: choose its look     B / Esc: back");
        if (r < 0) return;
        sel = r;
        int s = TM_ORDER[r];
        int cnt = 2; for (int i = 0; i < g_tm_nitems; i++) cnt += g_tm_items[i].id >= LO[s] && g_tm_items[i].id <= HI[s];
        const char** li = malloc(sizeof *li * (size_t)cnt); const char** lr = malloc(sizeof *lr * (size_t)cnt);
        int* val = malloc(sizeof *val * (size_t)cnt); char (*num)[8] = malloc(sizeof *num * (size_t)cnt);
        if (!li || !lr || !val || !num) { free(li); free(lr); free(val); free(num); return; }
        int k = 0, cur = 0;
        li[k] = "As worn (what is really worn shows)"; lr[k] = ""; val[k++] = -1;
        li[k] = "Nothing (as if nothing were worn there)"; lr[k] = ""; val[k++] = TM_EMPTY;
        for (int i = 0; i < g_tm_nitems; i++) {
            if (g_tm_items[i].id < LO[s] || g_tm_items[i].id > HI[s]) continue;
            snprintf(num[k], sizeof num[k], "%d", g_tm_items[i].id);
            li[k] = g_tm_items[i].name; lr[k] = num[k]; val[k] = g_tm_items[i].id; k++;
        }
        for (int i = 0; i < k; i++) if (val[i] == o->look[s]) cur = i;
        char t2[120]; snprintf(t2, sizeof t2, "Outfit %d: the look for %s", n, g_tm_slot_names[s]);
        int c = list_run(t2, li, lr, k, cur, s == 5 ? "A / Enter: wear it     B / Esc: back     (a weapon look only shows on the same kind of weapon)"
                                                     : "A / Enter: wear it     B / Esc: back");
        if (c >= 0) {
            o->look[s] = (int16_t)val[c];
            if (transmog_outfit_write(path, o)) outfit_changed();
            else info_box(SDL_MESSAGEBOX_ERROR, "Outfits", "The outfit's file couldn't be written.", g_win);
        }
        free(li); free(lr); free(val); free(num);
    }
}
/* a name no other outfit has: "Garen", else "Garen 2", "Garen 3"... */
static void unique_name(int n, const char* base, char* out, size_t sz) {
    for (int k = 1; k < 100; k++) {
        if (k == 1) snprintf(out, sz, "%s", base); else snprintf(out, sz, "%s %d", base, k);
        int clash = 0;
        for (int m = 1; m <= TM_OUTFITS && !clash; m++) {
            char p[600]; TmOutfit o; if (m == n) continue;
            transmog_outfit_path(m, p, sizeof p);
            clash = transmog_outfit_read(p, &o) && !strcmp(o.name, out);
        }
        if (!clash) return;
    }
}
static void transmog_turn_on(void) { g_transmog = 1; transmog_enable(1); transmog_refresh(); settings_save(); }
static void transmog_outfits(void) {
    if (session_requested()) { info_box(SDL_MESSAGEBOX_INFORMATION, "Outfits", "Transmog is off while playing together.", g_win); return; }
    if (!g_gl || !g_win || g_hidden) { info_box(SDL_MESSAGEBOX_INFORMATION, "Outfits", "Outfits are chosen inside the game window (Enhanced mode).", g_win); return; }
    outfits_check();                                             /* the game's layout, names; what can't be used, said */
    outfit_changed();                                            /* (outfit files edited since) */
    int sel = 0;
    for (;;) {
        enum { ROWS = TM_OUTFITS + 1 };                          /* the outfits, then: take one off */
        static char itxt[TM_OUTFITS][80], rtxt[TM_OUTFITS][200]; const char* items[ROWS]; const char* rights[ROWS];
        TmOutfit all[TM_OUTFITS]; int have[TM_OUTFITS];
        for (int i = 0; i < TM_OUTFITS; i++) {
            char p[600]; transmog_outfit_path(i + 1, p, sizeof p);
            have[i] = transmog_outfit_read(p, &all[i]);
            outfit_label(i + 1, &all[i], have[i], itxt[i], sizeof itxt[i]);
            if (have[i]) outfit_summary(i + 1, &all[i], rtxt[i], sizeof rtxt[i]); else rtxt[i][0] = 0;
            items[i] = itxt[i]; rights[i] = rtxt[i];
        }
        items[TM_OUTFITS] = "Take a party member's outfit off"; rights[TM_OUTFITS] = "";
        int r = list_run(g_transmog ? "Outfits: looks to put on any party member" : "Outfits (Transmog is off: Mods > Transmog shows them)",
                         items, rights, ROWS, sel, "A / Enter: choose an outfit     B / Esc: back");
        if (r < 0) return;
        sel = r;
        uint8_t names[TM_PARTY][17]; char text[600];
        if (r == TM_OUTFITS) {
            int m = pick_member("Take the outfit off", names);
            if (m < 0) continue;
            if (!transmog_wearing(names[m])) { notice("%s wears no outfit", (const char*)names[m]); continue; }
            transmog_wear(names[m], 0);
            notice("%s looks as they are again", (const char*)names[m]);
            continue;
        }
        int n = r + 1, osel = 0;
        char path[600]; transmog_outfit_path(n, path, sizeof path);
        for (int stay = 1; stay;) {                                  /* this outfit's options, until Back */
            TmOutfit o; int exists = transmog_outfit_read(path, &o);
            char title[120]; outfit_label(n, &o, exists, title, sizeof title);
            char who[120]; transmog_worn_by(n, who, sizeof who);
            enum { A_NEW, A_PUT, A_OFF, A_PIECE, A_TAKE, A_EDIT, A_NAME, A_IMPORT, A_EXPORT, A_EMPTY, A_BACK };
            const char* opt[12]; int act[12], k = 0; char offtxt[160];
#define OPT(a, t) do { opt[k] = t; act[k] = a; k++; } while (0)
            if (!exists) OPT(A_NEW, "Make a new outfit (everything as worn, then change pieces)");
            if (exists) OPT(A_PUT, "Put it on a party member");
            if (who[0]) { snprintf(offtxt, sizeof offtxt, "Take it off (%s)", who); OPT(A_OFF, offtxt); }
            if (exists) OPT(A_PIECE, "Change a piece (choose from the game's items)");
            OPT(A_TAKE, exists ? "Copy a party member's looks into it (replaces it)" : "Copy a party member's looks into it");
            if (exists) { OPT(A_NAME, "Name it"); OPT(A_EDIT, "Edit its file (item numbers, in a text editor)"); }
            OPT(A_IMPORT, "Import an outfit file here...");
            if (exists) { OPT(A_EXPORT, "Export it to a folder..."); OPT(A_EMPTY, "Empty this outfit"); }
            OPT(A_BACK, "Back");
#undef OPT
            if (osel >= k) osel = 0;
            int c = list_run(title, opt, NULL, k, osel, "A / Enter: choose     B / Esc: back");
            if (c < 0 || act[c] == A_BACK) break;
            osel = c;
            switch (act[c]) {
            case A_NEW: {
                TmOutfit t; memset(&t, 0, sizeof t); for (int s = 0; s < TM_SLOTS; s++) t.look[s] = -1;
                char base[24]; snprintf(base, sizeof base, "Outfit %d", n); unique_name(n, base, t.name, sizeof t.name);
                if (!transmog_outfit_write(path, &t)) { info_box(SDL_MESSAGEBOX_ERROR, "Outfits", "The outfit's file couldn't be written.", g_win); break; }
                osel = 0;                                        /* next: Put it on */
                break;
            }
            case A_PUT: {
                int m = pick_member("Put it on", names);
                if (m < 0) break;
                transmog_wear(names[m], n);
                if (!g_transmog) {
                    snprintf(text, sizeof text, "Transmog is off, so %s's outfit won't show. Turn transmog on?", (const char*)names[m]);
                    if (ask_yes("Outfits", text, "Turn it on")) transmog_turn_on();
                }
                notice("%s wears outfit %d now", (const char*)names[m], n);
                break;
            }
            case A_OFF:
                transmog_outfit_emptied(n);                       /* (taken off everyone wearing it; the file stays) */
                notice("Outfit %d taken off %s", n, who);
                break;
            case A_PIECE: outfit_pieces(n, path, &o); break;
            case A_TAKE: {
                int m = pick_member("Copy the looks of", names);
                if (m < 0) break;
                if (exists) { snprintf(text, sizeof text, "Replace outfit %d (%s) with %s's looks?", n, o.name, (const char*)names[m]);
                              if (!ask_yes("Outfits", text, "Replace it")) break; }
                TmOutfit t; transmog_outfit_take(names[m], &t);
                unique_name(n, (const char*)names[m], t.name, sizeof t.name);
                if (!transmog_outfit_write(path, &t)) { info_box(SDL_MESSAGEBOX_ERROR, "Outfits", "The outfit's file couldn't be written.", g_win); break; }
                outfit_changed();
                notice("Outfit %d: %s's looks", n, (const char*)names[m]);
                break;
            }
            case A_EDIT:
                open_folder(path);
                snprintf(text, sizeof text, "outfit_%02d.txt (in mods/transmog) opens in your text editor. Change the numbers "
                         "(Item numbers for transmog lists them), save it, and come back: the game shows the change by itself.\n\n"
                         "No text editor (Steam Deck in Game Mode)? Use Change a piece instead.", n);
                info_box(SDL_MESSAGEBOX_INFORMATION, "Edit its file", text, g_win);
                break;
            case A_NAME: {
                char* t = ask_text_any("Name this outfit", "A name for this outfit:", o.name, 40);
                if (!t) break;
                snprintf(o.name, sizeof o.name, "%s", t); free(t);
                if (transmog_outfit_write(path, &o)) notice("Outfit %d is now called %s", n, o.name);
                else info_box(SDL_MESSAGEBOX_ERROR, "Outfits", "The outfit's file couldn't be written.", g_win);
                break;
            }
            case A_IMPORT: {
                char from[1024]; TmOutfit t;
                g_browse_ext = ".txt";
                int got = browse("Import an outfit from", 0, from, sizeof from);
                g_browse_ext = NULL;
                if (got != 1) break;
                if (!transmog_outfit_read(from, &t)) { info_box(SDL_MESSAGEBOX_ERROR, "Outfits", "That file isn't an outfit (no name or slots in it). Nothing was changed.", g_win); break; }
                if (exists) { snprintf(text, sizeof text, "Replace outfit %d (%s) with the imported one?", n, o.name);
                              if (!ask_yes("Outfits", text, "Replace it")) break; }
                if (!t.name[0]) { const char* b = strrchr(from, PATH_SEP); snprintf(t.name, sizeof t.name, "%.*s", (int)strcspn(b ? b + 1 : from, "."), b ? b + 1 : from); }
                if (!transmog_outfit_write(path, &t)) { info_box(SDL_MESSAGEBOX_ERROR, "Outfits", "The outfit's file couldn't be written.", g_win); break; }
                outfit_changed();
                char bad[800], said[1100];
                if (outfit_bad_text(&t, bad, sizeof bad)) {
                    snprintf(said, sizeof said, "Imported as outfit %d (%s), but some lines can't be used, so those slots show what is really worn:\n%s", n, t.name, bad);
                    info_box(SDL_MESSAGEBOX_WARNING, "Import", said, g_win);
                } else notice("Outfit %d: %s (imported)", n, t.name);
                break;
            }
            case A_EXPORT: {
                char dir[1000];
                if (browse("Export the outfit to", 1, dir, sizeof dir) != 1) break;
                char base[48]; size_t w = 0;                     /* a file name from its name (letters, digits, - and _) */
                for (const char* q = o.name; *q && w < sizeof base - 1; q++)
                    base[w++] = isalnum((unsigned char)*q) || *q == '-' || *q == '_' ? *q : '_';
                base[w] = 0;
                char to[1100]; snprintf(to, sizeof to, "%s%c%s.txt", dir, PATH_SEP, w ? base : "outfit");
                FILE* ex = fopen(to, "r");
                if (ex) { fclose(ex); snprintf(text, sizeof text, "%s.txt is already there. Replace it?", w ? base : "outfit");
                          if (!ask_yes("Export", text, "Replace it")) break; }
                if (!transmog_outfit_write(to, &o)) { info_box(SDL_MESSAGEBOX_ERROR, "Outfits", "That folder couldn't be written to.", g_win); break; }
                snprintf(text, sizeof text, "Saved as %s.txt in\n%s", w ? base : "outfit", dir);
                info_box(SDL_MESSAGEBOX_INFORMATION, "Export", text, g_win);
                break;
            }
            case A_EMPTY:
                snprintf(text, sizeof text, "Empty outfit %d (%s)?\n\nIts file is deleted%s%s.", n, o.name,
                         who[0] ? "; it is taken off " : "", who);
                if (!ask_yes("Outfits", text, "Empty it")) break;
                remove(path);
                transmog_outfit_emptied(n);
                notice("Outfit %d is empty", n);
                stay = 0;
                break;
            }
        }
    }
}

/* Mods > How transmog works: mods/transmog/README.txt, written by the game (again when this text
 * changes), read inside the game a part at a time ("## " starts one), or opened in a text editor. */
#define TM_README TM_DIR "/README.txt"
static const char TM_README_TEXT[] =
    "TRANSMOG - READ ME\n"
    "==================\n"
    "The game writes this file. Read it inside the game with Mods > How transmog works.\n"
    "\n"
    "## What it does\n"
    "A character looks as if they wore other equipment. What they really wear,\n"
    "their stats and your save stay the same. Mods > Transmog turns it on and off.\n"
    "While playing together (Wireless) everyone looks as they are.\n"
    "\n"
    "## Change one piece of equipment\n"
    "Example: Riastea should wear another hat, the rest as she is.\n"
    "1. Mods > Transmog: make sure it is ticked (on).\n"
    "2. Mods > Outfits: choose an empty outfit > Make a new outfit.\n"
    "   Everything in it is \"as worn\" for now.\n"
    "3. Put it on a party member > Riastea.\n"
    "4. Change a piece > head > choose the hat from the list.\n"
    "Riastea wears the new hat at once; everything else is still what she\n"
    "really wears. Change more pieces the same way. \"Nothing\" hides a slot\n"
    "(no hat: the hair shows); \"As worn\" shows the real one again.\n"
    "\n"
    "## Outfits\n"
    "Mods > Outfits keeps up to 10 outfits, like the save slots keep saves. The list\n"
    "shows who wears each one. Choose one, then:\n"
    "- Put it on a party member (1-4), or Take it off.\n"
    "- Change a piece: choose a slot, then its look from the game's items.\n"
    "- Copy a party member's looks into it: everything they look like now.\n"
    "- Name it, Empty it.\n"
    "- Import or Export it (see Sharing outfits).\n"
    "The last row, Take a party member's outfit off, shows them as they are again.\n"
    "\n"
    "## Sharing outfits\n"
    "Each outfit is a small text file: mods/transmog/outfit_01.txt ... outfit_10.txt.\n"
    "- Export it to a folder: saves it there as <name>.txt, to send to someone.\n"
    "- Import an outfit file here: puts an outfit file (.txt) someone sent you into\n"
    "  that slot. A file that isn't an outfit changes nothing.\n"
    "\n"
    "## Editing the files\n"
    "Optional; needs a text editor (not on Steam Deck in Game Mode: use Change a piece).\n"
    "Choose an outfit > Edit its file. Each line is one slot, always in this order:\n"
    "  name      = Knight\n"
    "  head      = 12170   # Wonder helm\n"
    "  torso     = worn\n"
    "  arms      = worn\n"
    "  legs      = empty   # nothing\n"
    "  ...\n"
    "\n"
    "Write an item number, \"worn\" (what is really worn shows) or \"empty\" (as if\n"
    "nothing were worn there). What comes after # is only for reading: the game\n"
    "writes the item's name there. Mods > Item numbers for transmog lists every\n"
    "item's number and name. Save the file and go back to the game: it shows the\n"
    "change by itself.\n"
    "\n"
    "Numbers by slot: head 12xxx, torso 13xxx, arms 14xxx-15xxx, legs 16xxx,\n"
    "feet 17xxx, accessory 18xxx, weapon 19xxx-20xxx, shield 21xxx. A weapon look\n"
    "only shows on the same kind of weapon (a whip look only on a whip).\n"
    "\n"
    "A number that doesn't fit its slot (head = 13621 is a torso piece), or isn't an\n"
    "item of the game, is ignored: that slot shows what is really worn, and the game\n"
    "tells you which line it was (also when you import a file).\n"
    "\n"
    "## The files\n"
    "In mods/transmog (next to the game):\n"
    "- outfit_01.txt ... outfit_10.txt: the outfits.\n"
    "- wearing.ini: who wears which outfit (the game writes it).\n"
    "- transmog_items.txt: every item's number and name.\n"
    "- README.txt: this file.\n"
    "Next to the game, if you used transmog before the outfits:\n"
    "- transmog_old.ini: your old transmog.ini. Its looks became outfits, worn by\n"
    "  the same characters. The game doesn't read it anymore: delete it whenever\n"
    "  you like.\n";
static void transmog_readme_write(void) {
    char cur[sizeof TM_README_TEXT + 1] = { 0 };
    FILE* f = fopen(TM_README, "rb");
    if (f) { size_t n = fread(cur, 1, sizeof cur - 1, f); cur[n] = 0; fclose(f); if (!strcmp(cur, TM_README_TEXT)) return; }
    if ((f = fopen(TM_README, "wb"))) { fputs(TM_README_TEXT, f); fclose(f); }
}
static void transmog_readme(void) {
    transmog_readme_write();
    if (!g_gl || !g_win || g_hidden) { open_folder(TM_README); return; }
    enum { MAXP = 16 };
    static char head[MAXP][64], body[MAXP][1400]; int np = 0;
    FILE* f = fopen(TM_README, "r");                             /* the parts: a "## " line, then its text */
    char line[300];
    while (f && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strncmp(line, "## ", 3)) { if (np < MAXP) { snprintf(head[np], sizeof head[np], "%s", line + 3); body[np][0] = 0; np++; } continue; }
        if (!np) continue;
        char* b = body[np - 1]; size_t l = strlen(b);
        if (!line[0]) { if (l && b[l - 1] != '\n') snprintf(b + l, sizeof body[0] - l, "\n"); continue; }
        /* a line goes on the one before (the file's lines are wrapped), except a list item, an example, or after one */
        const char* last = strrchr(b, '\n'); last = last ? last + 1 : b;
        int example = line[0] == ' ' && strchr(line, '=') != NULL;          /* "  name = Knight" */
        int after_example = last[0] == ' ' && strchr(last, '=') != NULL;
#define TM_ITEM(t) (!strncmp((t), "- ", 2) || (isdigit((unsigned char)(t)[0]) && (t)[1] == '.' && (t)[2] == ' '))   /* "- " or "1. " */
        int item = TM_ITEM(line), more = line[0] == ' ' && !example;   /* a list item; its next line */
        int after_item = TM_ITEM(last);
        const char* t = line; if (more) while (*t == ' ') t++;
        if (l == 0 || b[l - 1] == '\n') snprintf(b + l, sizeof body[0] - l, "%s", line);
        else if (item || example || after_example || (after_item && !more)) snprintf(b + l, sizeof body[0] - l, "\n%s", line);
        else snprintf(b + l, sizeof body[0] - l, " %s", t);
    }
    if (f) fclose(f);
    if (!np) { open_folder(TM_README); return; }
    const char* items[MAXP + 1]; int sel = 0;
    for (int i = 0; i < np; i++) items[i] = head[i];
    items[np] = "Open README.txt in a text editor";
    for (;;) {
        int r = list_run("How transmog works (mods/transmog/README.txt)", items, NULL, np + 1, sel, "A / Enter: read     B / Esc: back");
        if (r < 0) return;
        if (r == np) { open_folder(TM_README); return; }
        for (sel = r;;) {                                        /* a part; Next goes on to the following one */
            const char* b[3] = { "Next", "Back", "Done" };
            int last = sel == np - 1;
            const char* bl[2] = { "Back", "Done" };
            int c = last ? choice_any(head[sel], body[sel], bl, 2, 1, 0, NULL, NULL) + 1
                         : choice_any(head[sel], body[sel], b, 3, 0, 1, NULL, NULL);
            if (c == 0) { sel++; continue; }
            if (c == 2) return;
            break;                                               /* Back: the list */
        }
    }
}

/* ---- Mods > Music pack store: the packs listed, with a card about the one selected; sharing your own ---- */
static MsPack* g_st_packs; static int g_st_n;
static char g_st_inst[64][48]; static int g_st_ninst;
static int st_installed(const char* name) {               /* the folder name a pack installs to, if it is there */
    char f[48]; size_t k = 0;
    for (const char* p = name; *p && k + 1 < sizeof f && k < 40; p++) { unsigned char c = (unsigned char)*p; f[k++] = isalnum(c) || c == ' ' || c == '-' || c == '_' || c == '.' ? (char)c : '_'; }
    while (k && (f[k - 1] == ' ' || f[k - 1] == '.')) k--;
    f[k] = 0;
    for (int i = 0; i < g_st_ninst; i++) if (!strcmp(g_st_inst[i], f)) return i;
    return -1;
}
static int st_in_use(const char* name) { int i = st_installed(name); return i >= 0 && !strcmp(g_st_inst[i], g_mus_in_use); }
/* the text about the selected row, shown in the list's own panel below the packs */
static const char* st_details(int row) {
    static char t[900];
    if (row == 0)
        snprintf(t, sizeof t, "Share your own pack\nThe game zips your recordings, then shows you step by step how to put the zip on Google Drive "
                 "and send the link. Once it's accepted, everyone sees your pack here.");
    else if (row == 1)
        snprintf(t, sizeof t, "Your own recordings\n%d songs in the music folder next to the game.\n%s", modstore_count_songs("music"),
                 g_mus_in_use[0] ? "Choose this to use them again." : "In use now.");
    else if (row - 2 < g_st_n) {
        const MsPack* p = &g_st_packs[row - 2];
        int inst = st_installed(p->name) >= 0, use = st_in_use(p->name);
        char facts[200] = "";
        if (p->by[0]) snprintf(facts, sizeof facts, "by %s", p->by);
        if (p->size[0]) snprintf(facts + strlen(facts), sizeof facts - strlen(facts), "%s%s", facts[0] ? "   |   " : "", p->size);
        if (p->songs[0]) snprintf(facts + strlen(facts), sizeof facts - strlen(facts), "%s%s songs", facts[0] ? "   |   " : "", p->songs);
        snprintf(t, sizeof t, "%s  (%s)\n%s\n%s", p->name, use ? "in use" : inst ? "downloaded" : "not downloaded", facts,
                 p->about[0] ? p->about : "(no description)");
    } else t[0] = 0;
    return t;
}

static void share_pack(void);
static void music_use(const char* folder, const char* shown) {
    research_note("music_pack_switch");
    snprintf(g_mus_in_use, sizeof g_mus_in_use, "%s", folder);
    char md[300]; modstore_folder(g_mus_in_use, md, sizeof md); music_set_folder(md);
    int k = music_reload();
    if (!g_mus_pack) { g_mus_pack = 1; music_enable(1); }
    settings_save(); menu_sync();
    notice("%s: %d songs replaced (from the next time each starts)", shown, k);
}
static void music_store(void) {
    char t[300]; int ok;
    if (modstore_poll(t, sizeof t, &ok) == 1) {
        if (ask_yes("Music pack store", t, "Stop the download")) modstore_cancel();
        return;
    }
    research_note("store_open");
    notice("Getting the list of packs...");
    free(g_st_packs); g_st_packs = NULL;
    char why[300];
    g_st_n = modstore_catalog(&g_st_packs, why, sizeof why);
    int offline = g_st_n < 0;
    if (offline) g_st_n = 0;
    if (g_st_n > 60) g_st_n = 60;
    g_st_ninst = modstore_installed(g_st_inst, 64);
    static char lab[64][64], rgt[64][64]; const char* items[64]; const char* rights[64];
    snprintf(lab[0], sizeof lab[0], "+ Share a pack of your own..."); snprintf(rgt[0], sizeof rgt[0], "step by step");
    snprintf(lab[1], sizeof lab[1], "Your own recordings (music folder)"); snprintf(rgt[1], sizeof rgt[1], "%s", g_mus_in_use[0] ? "" : "in use");
    int sel = 2;
    for (int i = 0; i < g_st_n; i++) {
        const MsPack* p = &g_st_packs[i];
        snprintf(lab[i + 2], sizeof lab[i + 2], "%s", p->name);
        snprintf(rgt[i + 2], sizeof rgt[i + 2], "%s", st_in_use(p->name) ? "in use" : st_installed(p->name) >= 0 ? "downloaded" : p->size);
    }
    for (int i = 0; i < g_st_n + 2; i++) { items[i] = lab[i]; rights[i] = rgt[i]; }
    if (!g_st_n) sel = 0;
    char foot[200];
    snprintf(foot, sizeof foot, "%s", offline ? "Couldn't get the list (no internet?). A / Enter: choose     B / Esc: back"
                                     : g_st_n ? "A / Enter: download, use or switch     B / Esc: back" : "No packs listed yet: be the first!     B / Esc: back");
    g_list_details = st_details;
    int r = list_run("Music pack store", items, rights, g_st_n + 2, sel, foot);
    g_list_details = NULL;
    if (r == 0) { share_pack(); return; }
    if (r == 1) { if (g_mus_in_use[0]) music_use("", "Your own recordings"); else notice("Your own recordings are already in use"); return; }
    if (r < 2 || r - 2 >= g_st_n) return;
    MsPack* p = &g_st_packs[r - 2];
    int i = st_installed(p->name);
    if (i >= 0) {
        if (!strcmp(g_st_inst[i], g_mus_in_use)) {
            const char* b[3] = { "Download again", "Use my own recordings", "Back" };
            int c = choose("Music pack store", "This pack is in use.", b, 3, 2, 2);
            if (c == 1) music_use("", "Your own recordings");
            if (c != 0) return;
        } else {
            const char* b[3] = { "Use it", "Download again", "Back" };
            snprintf(t, sizeof t, "%s is downloaded.", p->name);
            int c = choose("Music pack store", t, b, 3, 0, 2);
            if (c == 0) { char nm[48]; snprintf(nm, sizeof nm, "%s", g_st_inst[i]); music_use(nm, p->name); }
            if (c != 1) return;
        }
    } else {
        char msg[700];
        snprintf(msg, sizeof msg, "Download %s%s%s%s%s?\n\nThe game keeps going while it downloads, then the pack is used at once "
                 "(the store or Mods > Use a music pack switches back).", p->name, p->size[0] ? " (" : "", p->size, p->size[0] ? ")" : "",
                 p->by[0] ? "" : "");
        if (!ask_yes("Music pack store", msg, "Download and use")) return;
    }
    if (modstore_install_start(p)) { research_note("store_download"); notice("Downloading %s...", p->name); }
    else info_box(SDL_MESSAGEBOX_INFORMATION, "Music pack store", "Another pack is still downloading.", g_win);
}

/* Share a pack of your own, step by step: the recordings zipped, the zip put on Google Drive, its link
 * checked, and GitHub's form for listing it opened with everything filled in. */
static struct { int on; char name[48], by[48], about[200], folder[300]; } g_share;
static void url_enc(char* out, size_t n, const char* s) {
    size_t k = 0;
    for (; *s && k + 4 < n; s++) {
        unsigned char c = (unsigned char)*s;
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out[k++] = (char)c;
        else k += (size_t)snprintf(out + k, n - k, "%%%02X", c);
    }
    out[k] = 0;
}
static void share_pack(void) {
    if (g_share.on) { notice("Your pack's zip is still being made..."); return; }
    /* 1: which recordings */
    static char names[63][48]; static char lab[64][80], rgt[64][24]; const char* items[64]; const char* rights[64];
    int n = modstore_installed(names, 63), m = 0;
    snprintf(lab[0], sizeof lab[0], "Your own recordings (the music folder)"); snprintf(rgt[0], sizeof rgt[0], "%d songs", modstore_count_songs("music"));
    items[0] = lab[0]; rights[0] = rgt[0]; m = 1;
    for (int i = 0; i < n; i++) {
        char f[300]; modstore_folder(names[i], f, sizeof f);
        snprintf(lab[m], sizeof lab[m], "%s", names[i]); snprintf(rgt[m], sizeof rgt[m], "%d songs", modstore_count_songs(f));
        items[m] = lab[m]; rights[m] = rgt[m]; m++;
    }
    int r = m == 1 ? 0 : list_run("Share: which recordings?", items, rights, m, 0, "A / Enter: these     B / Esc: back");
    if (r < 0) return;
    if (r == 0) snprintf(g_share.folder, sizeof g_share.folder, "music"); else modstore_folder(names[r - 1], g_share.folder, sizeof g_share.folder);
    int songs = modstore_count_songs(g_share.folder);
    if (!songs) {
        info_box(SDL_MESSAGEBOX_INFORMATION, "Share a pack",
                 "There are no recordings to share yet.\n\nA pack is a set of BG_ and ME_ recordings (.ogg, .flac or .wav), one per song, named like the "
                 "game's songs (Mods > Export the game's songs shows the names). Put yours in the music folder next to the game, then come back here.", g_win);
        return;
    }
    if (!ask_yes("Share a pack",
                 "Only share recordings you made yourself (your own performances, arrangements or recordings), or ones you have "
                 "permission to share.\n\nNext: a name for the pack, the name to credit, and one line about it. The game then makes a zip of the recordings.",
                 "They're mine to share")) return;
    /* 2: about it */
    char* t = ask_text_any("Share a pack (1 of 3)", "The pack's name:", g_share.name[0] ? g_share.name : "", 40);
    if (!t || !t[0]) { free(t); return; }
    snprintf(g_share.name, sizeof g_share.name, "%s", t); free(t);
    t = ask_text_any("Share a pack (2 of 3)", "Made by (the name to show):", g_share.by[0] ? g_share.by : g_player_name, 40);
    if (!t || !t[0]) { free(t); return; }
    snprintf(g_share.by, sizeof g_share.by, "%s", t); free(t);
    t = ask_text_any("Share a pack (3 of 3)", "One line about it (the style, the instruments...):", g_share.about, 180);
    if (!t) return;
    snprintf(g_share.about, sizeof g_share.about, "%s", t); free(t);
    if (!modstore_share_start(g_share.folder, g_share.name, g_share.by, g_share.about)) { notice("A zip is still being made"); return; }
    g_share.on = 1;
    research_note("share_zip");
    notice("Making the zip of %d recordings (the game goes on)...", songs);
}
/* the zip is made: the rest of the steps */
static void share_pack_ready(int ok, const char* text, int songs, unsigned long long bytes) {
    g_share.on = 0;
    if (!ok) { info_box(SDL_MESSAGEBOX_INFORMATION, "Share a pack", text, g_win); return; }
    char size[32];
    if (bytes >= (100ull << 20)) snprintf(size, sizeof size, "%llu MB", bytes >> 20); else snprintf(size, sizeof size, "%.1f MB", (double)bytes / 1048576.0);
    char msg[1400];
    snprintf(msg, sizeof msg,
             "Your pack is ready: %s (%d songs, %s).\n\n"
             "Now put it on your Google Drive:\n"
             "1. The music\\share folder opens: the zip is there.\n"
             "2. Google Drive opens in your browser (sign in if it asks). Drag the zip into it, or New > File upload.\n"
             "3. When it's uploaded, right-click it > Share > Share. Under General access, choose \"Anyone with the link\".\n"
             "4. Press Copy link, then come back here.",
             text, songs, size);
    const char* b[2] = { "Open Drive and the folder", "Cancel" };
    if (choose("Share a pack: upload it", msg, b, 2, 0, 1) != 0) return;
    open_folder("music/share");
    SDL_OpenURL("https://drive.google.com/drive/my-drive");
    char link[700] = "";
    for (;;) {
        char* t = ask_text_any("Share a pack: the link", "Paste the link you copied (Ctrl+V), then Enter:", link, 600);
        if (!t) return;
        snprintf(link, sizeof link, "%s", t); free(t);
        char* p = link; while (*p == ' ') p++; memmove(link, p, strlen(p) + 1);
        size_t L = strlen(link); while (L && link[L - 1] == ' ') link[--L] = 0;
        char why[400] = "";
        if (strncmp(link, "https://", 8) && strncmp(link, "http://", 7)) snprintf(why, sizeof why, "That isn't a link (it should start with https://).");
        else { notice("Checking that the link works for everyone..."); present(); if (modstore_check_link(link, why, sizeof why)) { research_note("share_link_ok"); break; } }
        char m2[700]; snprintf(m2, sizeof m2, "The link doesn't work yet: %s\n\nFix it, then paste it again.", why);
        const char* b2[2] = { "Paste it again", "Cancel" };
        if (choose("Share a pack: the link", m2, b2, 2, 0, 1) != 0) return;
    }
    /* 3: GitHub's form, filled in */
    char e_name[200], e_by[200], e_about[700], e_link[2200], e_size[64], e_songs[16], e_title[260], url[4000];
    url_enc(e_name, sizeof e_name, g_share.name); url_enc(e_by, sizeof e_by, g_share.by); url_enc(e_about, sizeof e_about, g_share.about);
    url_enc(e_link, sizeof e_link, link); url_enc(e_size, sizeof e_size, size);
    snprintf(e_songs, sizeof e_songs, "%d", songs);
    { char tt[120]; snprintf(tt, sizeof tt, "Music pack: %s", g_share.name); url_enc(e_title, sizeof e_title, tt); }
    snprintf(url, sizeof url, "https://github.com/sackchief/dqix-enhanced/issues/new?template=music-pack.yml&title=%s&name=%s&by=%s&about=%s&link=%s&size=%s&songs=%s",
             e_title, e_name, e_by, e_about, e_link, e_size, e_songs);
    char entry[1400];
    snprintf(entry, sizeof entry, "[%s]\nby    = %s\nabout = %s\nlink  = %s\nsize  = %s\nsongs = %d\n", g_share.name, g_share.by, g_share.about, link, size, songs);
    SDL_SetClipboardText(entry);
    snprintf(msg, sizeof msg,
             "The link works. Last step: ask for it to be listed.\n\n"
             "GitHub opens in your browser with the form already filled in. Sign in (a free account), tick the two boxes, "
             "and press Create.\n\nOnce the project accepts it, your pack shows in the store for everyone. "
             "Keep the zip on your Drive: the store downloads it from there.\n\n"
             "(No GitHub account? The pack's details are copied: paste them on the players' Discord instead.)");
    const char* b3[2] = { "Open the form", "Not now" };
    if (choose("Share a pack: send it", msg, b3, 2, 0, 1) == 0) { research_note("share_form"); SDL_OpenURL(url); }
}
static void share_poll(void) {
    char t[400]; int ok = 0, songs = 0; unsigned long long bytes = 0;
    if (g_share.on && modstore_share_poll(t, sizeof t, &ok, &songs, &bytes) == 0) share_pack_ready(ok, t, songs, bytes);
}

static void do_action(int id) {
    int relayout = 0;
    {   const char* cmsg;                                        /* the Cheats menu (cheats.c) */
        if (cheats_action(id, &cmsg)) {
            if (id == MI_CH_ALLOFF) enemy_info_set_reveal_all(0);  /* (the enemy info's cheat too) */
            if (id == MI_CH_HELP)
                info_box(SDL_MESSAGEBOX_INFORMATION, "Cheats",
                    "All cheats and codes... opens the big list: over a hundred cheats and the Action Replay codes that fit your ROM, "
                    "checked against it when the game was built. Party, battle, items, alchemy, speed and the camera, battling any monster "
                    "or boss you choose, and challenges that make the game harder. Every cheat switches while you play, for both versions "
                    "of the game, and also while playing together: each player's cheats work on their own character, and a guest can "
                    "take the host's. Battle cheats... is the same in a battle: heal, buff, revive or defeat any fighter.\n\n"
                    "The cheats below the line are for the USA version, kept in cheats.ini next to the game. They're off while playing together.\n\n"
                    "Party: infinite HP and MP and a full heal (in battles: outside them the game keeps HP its own way), and every stat kept at 999.\n\n"
                    "Battle: who strikes first, coup de gr\xc3\xa2" "ce always ready, tension always at 100, critical hits and spells every time, "
                    "the full combo bonus on every attack, buffs and debuffs that last the whole battle, monsters that can't run away, "
                    "platinum king jewels or gem slimes in every monster battle (boss battles stay as they are), and the enemies' HP and MP "
                    "shown in the window's title bar.\n\n"
                    "Money and items: max gold, gold in the bank and mini medals, and 99 of every item you already have.\n\n"
                    "Cheats change your adventure: save on a copy of your save file if you'd like to keep the original as it is "
                    "(Game > Save file > Export).\n\n"
                    "The lists of cheats and codes are by mogelpeter; the cheats below the line are from Duwang2's Cheats menu.", g_win);
            else if (cmsg) notice("%s", cmsg);
            menu_sync();                                         /* its ticks */
            return;
        }
    }
    switch (id) {
    case MI_PAUSE: g_paused = !g_paused; break;
    case MI_TURBO: g_turbo = !g_turbo; notice(g_turbo ? "Fast forward on (Tab)" : "Fast forward off"); break;
    case MI_DLC:
        g_opt.dlc = !g_opt.dlc;
        info_box(SDL_MESSAGEBOX_INFORMATION, "Downloadable content", g_opt.dlc ?
            "The 64 downloadable quests and the 23 special guests will be switched on in your save the next "
            "time the game starts (they come with the save, as if downloaded from Nintendo Wi-Fi Connection).\n\n"
            "Close the game and start it again, load your adventure log, and save once in the game to keep them.\n\n"
            "The quests are offered by their quest givers once you reach them in the story; the guests visit "
            "Quester's Rest." :
            "Off. A save that already has them keeps them; this only stops switching them on at start.", g_win);
        break;
    case MI_NET:
        g_net_want = !g_net_want;
        wireless_apply(0);
        if (g_net_want) info_box(SDL_MESSAGEBOX_INFORMATION, "Wireless",
            "Connected mode is on. In the game, talk to Sellma at the DQVC counter in Stornway's Quester's Rest "
            "and the DS will connect through this PC "
            "to the server chosen under Wireless > Server.\n\n"
            "If the connection fails, press F10 right after: the bug report records how far it got.", g_win);
        break;
    case MI_SRV_BUILTIN: case MI_SRV_ALTWFC: case MI_SRV_WIIMMFI:
        snprintf(g_wfc_server, sizeof g_wfc_server, "%s", WFC[id == MI_SRV_BUILTIN ? 0 : id == MI_SRV_ALTWFC ? 1 : 2].key);
        wireless_apply(0);
        break;
    case MI_SRV_CUSTOM: break;
    case MI_NET_HELP:
        info_box(SDL_MESSAGEBOX_INFORMATION, "Wireless",
            "Nintendo Wi-Fi Connection closed in 2014. Fans run replacement servers (AltWFC, Wiimmfi) that a "
            "real DS reaches by changing its DNS setting; this game does the same.\n\n"
            "The PC plays the part of a wireless access point called DQIX-PC and passes the DS's traffic to the "
            "internet. Nothing else on your PC is changed.\n\n"
            "Server > Built-in: nothing goes to the internet. The PC answers the game itself with DQIX's "
            "downloads as Nintendo served them (preserved by fans, in the wfc folder).\n\n"
            "Connect to the internet: the DS gets online when the game asks for it, e.g. when Sellma downloads "
            "DQVC items and new quests. Turn it off and the game behaves like a DS with no access point.\n\n"
            "Unlock all downloadable content now: switches on every downloadable quest and special guest in "
            "your save when the game starts, without visiting Sellma.", g_win);
        break;
    case MI_SES_HOST: case MI_SES_JOIN: case MI_SES_LEAVE: case MI_SES_NAME: case MI_SES_START: case MI_SES_HELP: case MI_SES_FIND: case MI_SES_CHAT_TYPE: case MI_SES_CHAT_FOLD: case MI_SES_BROWSE: case MI_SES_KICK:
        session_action(id);
        break;
    case MI_SHOT: g_shot_req = 1; break;
    case MI_SEND_REPORT:                                          /* Help > Send a bug report: the same as F10 */
    case MI_REPORT: {
        extern char g_report_last_dir[300];
        report_write("F10 pressed");                               /* captured first: the moment you pressed it */
        if (g_report_last_dir[0]) {
            report_display(g_report_last_dir);
            if (g_gl && g_win) {                                   /* the window now: drawn again (not shown), read back */
                snprintf(g_report_shot_dir, sizeof g_report_shot_dir, "%s", g_report_last_dir); snprintf(g_report_shot_file, sizeof g_report_shot_file, "window.png");
                int w, h; SDL_GL_GetDrawableSize(g_win, &w, &h);
                GlPresent v; canvas_layout(&v, w, h); v.again = 1;
                gl_present(&v);
                report_window_shot(w, h);
            }
        }
        char* text = g_win ? ask_text_any("Bug report " DQIX_VERSION,
            "The report is saved. Describe what went wrong (what you did, what you expected, what happened), "
            "as much as you like. Done adds it to the report; Esc keeps the report without a description.", "", 1000) : NULL;
        if (text && g_report_last_dir[0]) {
            char path[400]; snprintf(path, sizeof path, "%s/description.txt", g_report_last_dir);
            FILE* f = fopen(path, "wb");
            if (f) { fputs(text, f); fputs("\n", f); fclose(f); }
        }
        if (g_win && g_report_last_dir[0]) report_send(g_report_last_dir, text);   /* send it? (asks first) */
        free(text);
        if (g_win) SDL_SetWindowTitle(g_win, "Dragon Quest IX - report saved (see the reports folder)");
        g_fps_t0 = SDL_GetPerformanceCounter();                    /* keep that title up for a second */
        g_next_frame = SDL_GetPerformanceCounter();                /* the game waited while you typed */
        break;
    }
    case MI_EXIT: quit_ask(); break;
    case MI_CLASSIC: case MI_ENHANCED:
        if (!g_gl) break;
        g_classic = id == MI_CLASSIC; apply_mode(); g_fps_t0 = 0;
        break;
    case MI_RES1: case MI_RES2: case MI_RES3: case MI_RES4: case MI_RES6: case MI_RES8:
        if (!g_gl || g_classic) break;
        g_res_auto = 0;
        g_scale3d = id == MI_RES6 ? 6 : id == MI_RES8 ? 8 : id - MI_RES1 + 1; gl_render_set_scale(g_scale3d);
        break;
    case MI_RES_AUTO: if (g_gl && !g_classic) g_res_auto = 1; break;          /* auto_scale() picks it */
    case MI_SMOOTH: if (g_gl) { g_smooth = !g_smooth; gl_set_smooth(g_smooth); } break;
    case MI_SCENE_BARS: scene_toggle_bars(); break;
    case MI_DISCORD: g_discord = !g_discord; discord_enable(g_discord && !g_headless); break;
    case MI_TEXPACK:
        g_tex_pack = !g_tex_pack; gl_set_texture_pack(g_tex_pack);
        if (g_tex_pack) { int n = gl_reload_texture_pack(); notice(n ? "Texture packs: %d pictures" : "Texture packs on (the textures folder has none yet)", n); }
        else notice("Texture packs off: the game's own textures");
        break;
    case MI_TEXUP: g_tex_up = !g_tex_up; gl_set_tex_upscale(g_tex_up); notice("Upscaled 3D textures: %s", g_tex_up ? "on (hold ` to compare)" : "off"); break;
    case MI_TEXDUMP: g_tex_dump = !g_tex_dump; gl_set_texture_dump(g_tex_dump); notice(g_tex_dump ? "Dumping textures to textures\\dump" : "Dumping off"); break;
    case MI_TEXRELOAD: { int n = gl_reload_texture_pack(); notice("Texture packs: %d pictures", n); break; }
    case MI_TEXFOLDER: {
#ifdef _WIN32
        _mkdir("textures");
#else
        mkdir("textures", 0777);
#endif
        open_folder("textures");
        break;
    }
    case MI_MUSPACK: {
        g_mus_pack = !g_mus_pack;
        int n = music_enable(g_mus_pack);
        if (!g_mus_pack) notice("Music packs off: the game's own music (from the next song)");
        else notice(n ? "Music packs: %d songs replaced (from the next time each starts)" : "Music packs on (the music folder has no songs yet)", n);
        break;
    }
    case MI_MUSRELOAD: { int n = music_reload(); notice("Music packs: %d songs replaced (from the next time each starts)", n); break; }
    case MI_MUSNAMES: g_mus_names = !g_mus_names; notice(g_mus_names ? "Each song's name shows as it starts" : "Song names off"); break;
    case MI_MUSFOLDER: {
#ifdef _WIN32
        _mkdir("music");
#else
        mkdir("music", 0777);
#endif
        music_write_list("music/songs.txt");
        open_folder("music");
        break;
    }
    case MI_MUSEXPORT: music_export_start(); break;
    case MI_MUSSTORE: music_store(); break;
    case MI_MUSUSE: {
        static char names[63][48]; static char lab[64][80]; const char* items[64]; const char* rights[64]; static char rgt[64][24];
        int n = modstore_installed(names, 63);
        snprintf(lab[0], sizeof lab[0], "Your own recordings (the music folder)"); items[0] = lab[0];
        snprintf(rgt[0], sizeof rgt[0], "%s", g_mus_in_use[0] ? "" : "in use"); rights[0] = rgt[0];
        int sel = 0;
        for (int i = 0; i < n; i++) {
            snprintf(lab[i + 1], sizeof lab[i + 1], "%s", names[i]); items[i + 1] = lab[i + 1];
            int on = !strcmp(names[i], g_mus_in_use); if (on) sel = i + 1;
            snprintf(rgt[i + 1], sizeof rgt[i + 1], "%s", on ? "in use" : ""); rights[i + 1] = rgt[i + 1];
        }
        int r = list_run("Use a music pack", items, rights, n + 1, sel, "A / Enter: use it     B / Esc: back");
        if (r < 0) break;
        snprintf(g_mus_in_use, sizeof g_mus_in_use, "%s", r ? names[r - 1] : "");
        char md[300]; modstore_folder(g_mus_in_use, md, sizeof md); music_set_folder(md);
        int k = music_reload();
        if (!g_mus_pack) { g_mus_pack = 1; music_enable(1); }
        settings_save(); menu_sync();
        notice("%s: %d songs replaced (from the next time each starts)", r ? names[r - 1] : "Your own recordings", k);
        break;
    }
    case MI_TRANSMOG:
        g_transmog = !g_transmog;
        transmog_enable(g_transmog);
        transmog_refresh();
        notice(g_transmog ? "Transmog on" : "Transmog off");
        break;
    case MI_TMREADME: transmog_readme(); break;               /* mods/transmog/README.txt, read inside the game */
    case MI_ENEMYINFO:
        g_enemy_info = !g_enemy_info;
        mods_folder(); enemy_info_load(EI_DIR "/enemy_info.ini"); enemy_info_set(g_enemy_info);
        notice(g_enemy_info ? "Enemy info on: choose Examine in a battle (mods/enemy_info/enemy_info.ini: how it learns)" : "Enemy info off");
        break;
    case MI_EIREVEAL:                                            /* Cheats: the enemy info shows everything */
        mods_folder(); enemy_info_load(EI_DIR "/enemy_info.ini");
        enemy_info_set_reveal_all(!enemy_info_reveal_all());
        notice(enemy_info_reveal_all() ? (g_enemy_info ? "Enemy info: everything about every monster shown (a cheat)"
                                                       : "Enemy info: everything shown (a cheat; Mods > Enemy info turns the panel on)")
                                       : "Enemy info: only what you learned");
        break;
    case MI_BATTLELOG:
        g_battle_log = !g_battle_log;
        mods_folder(); battle_log_load(BL_DIR "/battle_log.ini"); battle_log_set(g_battle_log);
        notice(g_battle_log ? "Battle log on: the current battle's lines in the top right corner (mods/battle_log/battle_log.ini)" : "Battle log off");
        break;
    case MI_BLOGFILE: {
        const char* p = battle_log_file();                       /* the newest battle's file (none yet: battle_log.ini) */
#ifndef _WIN32
        char full[1400], cwd[1024];                              /* (a file:// link needs the full path) */
        if (p[0] != '/' && getcwd(cwd, sizeof cwd)) { snprintf(full, sizeof full, "%s/%s", cwd, p); p = full; }
#endif
        open_folder(p);
        break;
    }
    case MI_TMEDIT:                                              /* adds the party's names and what they wear, then opens it */
        transmog_load(NULL);                                     /* what is in the file first: edits not reloaded yet stay */
        transmog_save();
        open_folder("transmog.ini");
        notice("transmog.ini: replace \"worn\" with an item number, save, then Mods > Reload transmog.ini");
        break;
    case MI_TMITEMS: {                                           /* every piece of equipment's number, from the ROM, in the game's language */
        int n = transmog_write_items(TM_DIR "/transmog_items.txt", g_fw_language);
        if (n < 0) { notice("Couldn't write transmog_items.txt (the item names weren't found in the ROM)"); break; }
        open_folder(TM_DIR "/transmog_items.txt");
        notice("transmog_items.txt: %d items, by slot", n);
        break;
    }
    case MI_TMRELOAD: {
        int n = transmog_load(NULL);                             /* wearing.ini and the outfit files again */
        transmog_refresh();
        if (n) notice("Outfits reloaded: the party is dressed again%s", g_transmog ? "" : " (turn Mods > Transmog on)");
        else notice("Outfits reloaded: no one wears one (Mods > Outfits: Put it on a party member)");
        break;
    }
    case MI_MODS_HELP:
        info_box(SDL_MESSAGEBOX_INFORMATION, "Mods",
            "Texture packs: PNG pictures in the textures folder (next to the game) are drawn instead of the game's own textures, "
            "in Enhanced mode. Each is named after the texture it replaces.\n\n"
            "To make one: turn on Dump textures and play. Every texture shown is saved in textures\\dump. Redraw or upscale those "
            "PNGs (keep their names and see-through parts) and put them anywhere in the textures folder outside dump, "
            "then Reload the texture packs.\n\n"
            "Upscale the 3D textures: the game's textures enlarged 4x with xBR, so slopes and curves stay smooth (a pack's pictures come first).\n\n"
            "Hold ` (the key left of 1) to see the game's own textures, to compare.\n\n"
            "Music packs: OGG or FLAC recordings in the music folder play instead of the game's songs. Each is named after the "
            "song it replaces (BG_012.ogg); Open the music folder lists them all in songs.txt, and Show each song's name tells you "
            "which one is playing. Songs loop between the LOOPSTART and LOOPLENGTH tags (in samples) if the file has them, "
            "else the whole file; jingles (ME_) play once. The game's fades and pauses carry over. "
            "Export the game's songs writes each as a WAV file (with its loop) to music\\export, to hear which is which; "
            "a WAV with a loop works in the music folder too. "
            "music_pack_volume in settings.ini sets how loud they are. While playing together (Wireless) the game's own music plays.\n\n"
            "Enemy info in battles: choose Examine in a battle, and a panel in the top right corner shows each enemy's HP and MP, its "
            "weaknesses and resistances to the elements (fire, ice, wind, blast, earth, dark, light) and to status effects. You learn "
            "each one by trying it on that monster (an attack, spell or skill of that element or effect, hit or resisted; an attack "
            "under an Armamentalist's Fource counts for its element, a weapon's own extra effects count too; Eye for Trouble teaches more), for all "
            "your save files (mods/enemy_info/enemy_info_learned.txt); the HP, MP, EXP and gold after 3 defeats; each of its two "
            "drops once you got it (dropped or stolen) or used Eye for Trouble on it, with its chance (as your ROM has it). "
            "mods/enemy_info/enemy_info.ini (in the mods folder next to the game) sets how "
            "many defeats it takes and how many unknown weaknesses Eye for Trouble reveals, and show = always keeps the "
            "panel up for the whole battle. \xc3\x97" "1 is as usual: \xc3\x97" "1.5 means it takes half as much again, \xc3\x97" "0.5 half, \xc3\x97" "0 nothing.\n\n"
            "Battle log: the lines the game shows in the current battle, in order, the last ones in a panel in the top right corner "
            "(the enemy info takes its place while Examine is open): the party's lines light blue, the monsters' orange, numbers "
            "yellow, a line between the turns. The whole battle is kept: the mouse wheel over the panel or Page Up / Page Down "
            "scroll back, End follows the battle again. mods/battle_log/battle_log.ini sets how many lines the panel shows, and "
            "keep_file = 1 also keeps the last 5 battles in mods/battle_log, each in a file named after the time it was saved "
            "(battle_log_2026-12-03_13-34-22.txt).\n\n"
            "Transmog: a character looks as if they wore other equipment, while what they really wear (and every number) stays the same. "
            "Outfits keeps up to 10 looks, each a text file (mods/transmog/outfit_01.txt ...): make one, put it on any party member, "
            "change its pieces from the game's items, or import and export them to share. "
            "How transmog works shows its README.txt (in mods/transmog). "
            "Your save isn't changed. While playing together (Wireless) everyone looks as they are.", g_win);
        break;
    case MI_HD_TEXT:
        if (g_gl) {
            g_hd_text = !g_hd_text; gl_set_hd_text(g_hd_text);
            notice(g_classic ? "HD text %s (shows in Enhanced, F5)" : "HD text %s", g_hd_text ? "on" : "off");
        }
        break;
    case MI_SOFT_SHADOWS:
        g_gl_soft_alpha = !g_gl_soft_alpha;
        notice("Soft shadows: %s%s", g_gl_soft_alpha ? "on" : "off (the DS's steps)", g_scale3d < 2 && !g_res_auto ? " - shows at 2x and above" : "");
        break;
    case MI_SMOOTH_SHADE:
        g_gl_soft_shade = !g_gl_soft_shade;
        notice("Smooth shading: %s%s", g_gl_soft_shade ? "on" : "off (the DS's steps)", g_scale3d < 2 && !g_res_auto ? " - shows at 2x and above" : "");
        break;
    case MI_SAVE_EXPORT: save_export(); break;
    case MI_SAVE_IMPORT: save_import(); break;
    case MI_SAVE_SLOTS: save_slots(); break;
    case MI_TMOUTFITS: transmog_outfits(); break;           /* Mods > Transmog > Outfits (like the save slots) */
    case MI_SNAP_SAVE: sn_take(g_snap_slot - 1, 0); break;
    case MI_SNAP_LOAD: sn_load(g_snap_slot - 1); break;
    case MI_SNAPS: snapshots_window(); break;
    case MI_SNAP_UNDO: sn_load(SN_UNDO); break;
    case MI_SNAP_AUTO:
        g_snap_auto = !g_snap_auto; g_sn_auto_at = 0; settings_save(); menu_sync();
        sn_say("Snapshots", g_snap_auto ? "an automatic snapshot every 5 minutes of play" : "no automatic snapshots any more");
        break;
    case MI_SNAP_HELP: info_box(SDL_MESSAGEBOX_INFORMATION, "Snapshots", SNAP_HELP, g_win); break;
    case MI_OUTLINE0: case MI_OUTLINE0 + 1: case MI_OUTLINE0 + 2:
        g_gl_outline = id == MI_OUTLINE0 ? 1 : id == MI_OUTLINE0 + 1 ? 2 : 0;
        notice("Outlines: %s", g_gl_outline == 1 ? "thin" : g_gl_outline == 2 ? "medium" : "like the DS");
        break;
    case MI_POPOUT:
        if (!g_gl) break;
        if (g_wide && !g_side_by_side) g_wide_pop = !g_wide_pop;
        else { g_wide_pop = 1; g_wide = 1; g_corner = g_side_by_side = g_two = 0; }   /* turns widescreen on too */
        relayout = 1;
        break;
    case MI_HUD: g_hud = !g_hud; break;
    case MI_FULL2: second_window_fullscreen(); break;
    case MI_LCD: if (g_gl) g_opt.lcd = !g_opt.lcd; g_fps_t0 = 0; break;
    case MI_LCDCOL: g_opt.lcd_color = !g_opt.lcd_color; break;
    case MI_GRID: g_opt.grid = !g_opt.grid; break;
    case MI_LCDTEST: {                                          /* Screen > Test pattern: for photographing the screen next to a DS Lite */
        static const char* const NAMES[] = { "off", "white", "red", "green", "blue", "single white pixels" };
        g_lcd_test = (g_lcd_test + 1) % 6;
        notice("Test pattern: %s%s", NAMES[g_lcd_test], g_lcd_test ? " (the menu item again: the next one)" : "");
        break;
    }
    case MI_GHOST: g_opt.ghost = !g_opt.ghost; break;
    case MI_BL1: case MI_BL2: case MI_BL3: case MI_BL4: g_opt.backlight = id - MI_BL1 + 1; break;
    case MI_SHELL: if (g_gl && !g_side_by_side) { g_opt.shell = !g_opt.shell; relayout = 1; } break;
    case MI_GAP: if (g_gl) { g_opt.gap = !g_opt.gap; relayout = 1; } break;
    case MI_STACKED: case MI_SIDE: g_side_by_side = id == MI_SIDE; g_corner = g_wide = g_two = g_single = 0; relayout = 1; break;
    case MI_CORNER: if (g_gl) { g_corner = !(g_corner && !g_wide && !g_side_by_side && !g_single); g_wide = g_side_by_side = g_two = g_single = 0; relayout = 1; } break;
    case MI_WIDE: case MI_WIDE_DYN:                               /* basic or dynamic widescreen (again: off) */
        if (g_gl) {
            int dyn = id == MI_WIDE_DYN, on = g_wide && !g_side_by_side && g_wide_dyn == dyn;
            g_wide = !on; g_wide_dyn = dyn; g_corner = g_side_by_side = g_two = g_single = 0; relayout = 1;
        }
        break;
    case MI_TWO: if (g_gl) { g_two = !(g_two && !g_side_by_side && !g_single); g_corner = g_wide = g_side_by_side = g_single = 0; relayout = 1; } break;
    case MI_SINGLE:                                               /* U / left trigger: one screen; in widescreen the small one hides */
        if (g_wide && g_gl && !g_side_by_side) { g_small_hide = !g_small_hide; notice(g_small_hide ? "Small screen hidden" : "Small screen shown"); }
        else { g_single = !g_single; relayout = 1; notice(g_single ? "Single screen (%s)" : "Both screens", g_swap ? "top" : "bottom"); }
        break;
    case MI_SWAP: if (!(g_wide && g_gl && !g_side_by_side)) { g_swap = !g_swap; relayout = 1; } break;
    case MI_OPACITY1: case MI_OPACITY1 + 1: case MI_OPACITY1 + 2: case MI_OPACITY1 + 3:
        g_small_opacity = 100 - 25 * (id - MI_OPACITY1); notice("Small screen: %d%%", g_small_opacity); break;
    case MI_CORNER0: case MI_CORNER0 + 1: case MI_CORNER0 + 2: case MI_CORNER0 + 3: {
        static const char* const N[4] = { "top left", "top right", "bottom right", "bottom left" };
        g_small_corner = id - MI_CORNER0; notice("Small screen: %s", N[g_small_corner]); break;
    }
    case MI_SSIZE0: case MI_SSIZE0 + 1: case MI_SSIZE0 + 2: {
        static const char* const N[3] = { "small", "medium", "large" };
        g_small_size = id - MI_SSIZE0; notice("Small screen: %s", N[g_small_size]); break;
    }
    case MI_RESET:
        if (session_requested()) { info_box(SDL_MESSAGEBOX_INFORMATION, "Reset", "Not while playing with friends: it would leave them out of step. Leave the session first (Wireless menu).", g_win); break; }
        if (ask_yes("Reset", "Start the game again from the beginning, like switching the DS off and on?\n\nAnything since you last saved in the game is lost.", "Reset")) restart_with(NULL);
        break;
    case MI_VOLUME:
        if (g_win) volume_window_open(g_win, &g_volume, &g_mute);
#ifndef _WIN32
        notice("Volume %d%% (- and = change it)", g_volume);
#endif
        break;
    case MI_RC_WHO: {                                         /* Mods > Recreate a character: its screen, over the game */
        if (ingame_menu_is_open()) ingame_menu_close();
        const char* why = rced_open();
        if (why) info_box(SDL_MESSAGEBOX_INFORMATION, "Recreate a character", why, g_win);
        break;
    }
    case MI_MUTE: g_mute = !g_mute; volume_window_refresh(); notice(g_mute ? "Sound off" : "Volume %d%%", g_volume); break;
    case MI_CONTROLS_EDIT:
        if (controls_ingame()) break;                           /* inside the game */
#ifdef _WIN32
        if (g_win) controls_window_open(g_win);
#else
        info_box(SDL_MESSAGEBOX_INFORMATION, "Controls", "Change the keys and controller buttons in controls.ini, next to the game (the game writes it with every action listed), then start the game again.", g_win);
#endif
        break;
    case MI_ANALOG: g_analog_walk = !g_analog_walk; break;
    case MI_P_BASIC: case MI_P_BASIC_DUAL: case MI_P_DYN: case MI_P_CL_STACKED: case MI_P_CL_SHOWDS:
    case MI_P_CL_SIDE: case MI_P_CL_CORNER: case MI_P_CL_TWO:
        preset_apply(id); relayout = 1; break;
    case MI_LANG1: case MI_LANG1 + 1: case MI_LANG1 + 2: case MI_LANG1 + 3: case MI_LANG1 + 4: {
        int lang = id - MI_LANG1 + 1;
        if (lang == g_fw_language) break;
        g_fw_language = lang;
        char text[300];
        snprintf(text, sizeof text, "The game will be in %s the next time it starts: close it and start it again.\n\n"
                 "Your adventure log is the same in every language.", LANGUAGE_NAME[lang]);
        info_box(SDL_MESSAGEBOX_INFORMATION, "Language", text, g_win);
        break;
    }
    case MI_MODERN_HELP:
        info_box(SDL_MESSAGEBOX_INFORMATION, "Presets",
            "Each preset sets the graphics and the screens together, for a ready way to play. The one your settings match is ticked; "
            "choosing another changes over to it (there is nothing to untick). Every part can still be changed on its own under Graphics "
            "and View: then no preset is ticked.\n\n"
            "Basic Widescreen (Enhanced, 4x): the action (the field, or a battle) is drawn wider than the DS's screen, so you see more of "
            "the world left and right. Single monitor: the other screen (the map, or the battle commands) sits small in a corner over it: "
            "K (or the right stick click) moves it to the next corner, I changes its size, O (or the left stick click) how see-through it is; "
            "U (or the left trigger) hides it; holding F9 (or the right trigger) shows it big. Dual monitor: the other screen in a window of "
            "its own, to drag to a second monitor.\n\n"
            "Dynamic Widescreen (Enhanced, 4x; a new install starts with it): the field fills the screen and never moves; the map stays top "
            "left, the game's windows move right, clear of it (dialogue stays in the middle); screens of their own (Stella's lists, "
            "Equipment) show 4:3 at the right; in battles the party's panels sit stacked in the bottom left.\n\n"
            "Classic Mode: the DS's own graphics, exactly. Stacked: the two screens one above the other. Stacked (Show DS): inside a DS Lite. "
            "Side by side. Small screen in corner: the field as on the DS, the top screen small beside it. Dual monitor: one screen in each "
            "window, for two monitors (each can be fullscreen).\n\n"
            "Walk in any direction with the left stick (on at first): on the DS the D-pad walks in 8 directions and only the stylus walks in "
            "any. With this on, a controller's left stick steers like the stylus while you walk around. In menus, dialogue and battles the "
            "stick stays a D-pad.\n\n"
            "Show on Discord what I'm playing (on at first): your Discord status shows DQIX Enhanced, while Discord is running.", g_win);
        break;
    case MI_SIZE1: case MI_SIZE2: case MI_SIZE3: case MI_SIZE4: g_scale = id - MI_SIZE1 + 1; relayout = 1; break;
    case MI_INTEGER: g_opt.integer = !g_opt.integer; break;
    case MI_ACTUAL:
        if (!g_gl) break;
        g_opt.actual = !g_opt.actual; relayout = 1;
        update_actual();
        if (g_opt.actual && g_actual_sc <= 0)
            info_box(SDL_MESSAGEBOX_INFORMATION, "Actual size",
                "Your monitor didn't say how big it is, so the real size can't be worked out.\n\n"
                "Measure the width of its picture area in millimetres and put it in settings.ini\n"
                "(next to the game) as monitor_width_mm, e.g. monitor_width_mm = 597", g_win);
        break;
    case MI_FULL:
        g_fullscreen = !g_fullscreen;
        g_menu_peek = 0;
        menu_strip(0);
        if (g_fullscreen) { menu_show(0); window_fullscreen(g_win, 1); }
        else {
            /* back to a window: its frame (title bar, borders) first, then the
             * menu bar, then its size and a place on the screen (GitHub #11:
             * it came back frameless, stuck in the corner) */
            window_fullscreen(g_win, 0);
            SDL_SetWindowBordered(g_win, SDL_TRUE);
            SDL_SetWindowResizable(g_win, SDL_TRUE);
            window_fix_frame(g_win);
            menu_show(1);
            {   int x, y; SDL_GetWindowPosition(g_win, &x, &y);
                int d = SDL_GetWindowDisplayIndex(g_win); SDL_Rect r;
                if (d >= 0 && SDL_GetDisplayUsableBounds(d, &r) == 0 && x <= r.x + 1 && y <= r.y + 1)
                    SDL_SetWindowPosition(g_win, SDL_WINDOWPOS_CENTERED_DISPLAY(d), SDL_WINDOWPOS_CENTERED_DISPLAY(d));
            }
        }
        relayout = !g_fullscreen;
        break;
    case MI_CONTROLS: info_box(SDL_MESSAGEBOX_INFORMATION, "Controls", CONTROLS_TEXT, g_win); break;
    case MI_UPDATE: update_menu(); break;
    case MI_AR_ALL: case MI_AR_BATTLE:
        if (!g_gl || !g_win) { info_box(SDL_MESSAGEBOX_INFORMATION, "Cheats", "The lists of cheats and codes are shown inside the game window (Enhanced mode).", g_win); break; }
        if (id == MI_AR_BATTLE) mod_battle_show(); else mod_cheatwin_show();
        if (!ingame_menu_is_open()) ingame_menu_open();
        break;
    case MI_UPDATE_AUTO: g_update_auto = !g_update_auto; settings_save(); break;
    case MI_AR_OVERLAY: g_battle_overlay = !g_battle_overlay; settings_save(); notice(g_battle_overlay ? "Battle overlay on" : "Battle overlay off"); break;
    case MI_AR_GROTTO_OVL: g_grotto_overlay = !g_grotto_overlay; settings_save(); notice(g_grotto_overlay ? "Grotto overlay on" : "Grotto overlay off"); break;
    case MI_AR_ALCH_OVL: g_alchemy_overlay = !g_alchemy_overlay; settings_save(); notice(g_alchemy_overlay ? "Alchemy overlay on" : "Alchemy overlay off"); break;
    case MI_RESEARCH: research_toggle(); break;
    case MI_RESEARCH_ABOUT: research_about(); break;
    case MI_COUNT_ME:
        g_count_me = !g_count_me;
        if (!g_count_me) g_count_day[0] = g_count_id[0] = 0;   /* (off: the number is forgotten too) */
        settings_save();
        notice("%s", g_count_me ? "You're counted in the daily player count (anonymous)" : "Not counted in the player count any more");
        break;
    case MI_JOIN_DISCORD: open_discord(); break;              /* the players' Discord server: questions, help, news */
    case MI_ABOUT:
        info_box(SDL_MESSAGEBOX_INFORMATION, "About",
            "Dragon Quest IX for PC, " DQIX_VERSION " (" DQIX_VERSION_DATE "), built " __DATE__ "\n\n"
            "Classic draws the game exactly like the DS; Enhanced draws its 3D "
            "on the graphics card at up to 12x.\n\n"
            "DS Lite screen colours: Pokefan531's measured DS Lite profile.\n\n"
            "Cheats: the lists of cheats and codes by mogelpeter, the Cheats menu's own by Duwang2.\n\n"
            "Questions, or stuck? Join the players' Discord: " DISCORD_INVITE " (Help > Join the Discord).", g_win);
        break;
    default:
        if (id >= MI_SHELLC0 && id < MI_SHELLC0 + N_SHELLS) { g_opt.shell_color = id - MI_SHELLC0; g_color_chosen = 1; relayout = 1; }
        else return;
    }
    if (relayout && g_win) {                                   /* a new window size only when one was asked for */
        int sized = (id >= MI_SIZE1 && id <= MI_SIZE4) || id == MI_ACTUAL;
        layout_window_keep(!sized);
        second_window_sync();
    }
    menu_sync();
    if (id != MI_SHOT && id != MI_REPORT && id != MI_SEND_REPORT && id != MI_PAUSE && id != MI_TURBO) settings_save();
}

/* ---------------------------------------------------------------- hotkeys (Game > Controls) */
static int wide_now(void) { return g_wide && g_gl && !g_side_by_side; }
static void hotkey(int a) {
    switch (a) {
    case CA_FAST: if (!g_ff_hold) do_action(MI_TURBO); break;    /* Tab: on, then off (hold: see g_fast) */
    case CA_PAUSE: do_action(MI_PAUSE); break;
    case CA_FULL: do_action(MI_FULL); break;
    case CA_LAYOUT: {                                            /* stacked -> side by side -> corner -> widescreen -> dynamic (-> two windows, with two monitors) */
        int two_ok = SDL_GetNumVideoDisplays() > 1, gl = g_gl;
        int id = g_single ? MI_STACKED : g_side_by_side ? (gl ? MI_CORNER : MI_STACKED) : (g_corner && gl) ? MI_WIDE
               : (g_wide && gl && !g_wide_dyn) ? MI_WIDE_DYN : (g_wide && gl) ? (two_ok ? MI_TWO : MI_STACKED) : (g_two && gl) ? MI_STACKED : MI_SIDE;
        do_action(id);
        break;
    }
    case CA_SINGLE: do_action(MI_SINGLE); break;
    case CA_SWAP: if (wide_now()) g_peek = 1; else do_action(MI_SWAP); break;   /* widescreen: held (released in frontend_frame) */
    case CA_CORNER: if (!g_wide_dyn) { do_action(MI_CORNER0 + (g_small_corner + 1) % 4); settings_save(); } break;
    case CA_SMALLSIZE: if (!g_wide_dyn) { do_action(MI_SSIZE0 + (g_small_size + 1) % 3); settings_save(); } break;
    case CA_OPACITY: do_action(MI_OPACITY1 + ((100 - g_small_opacity) / 25 + 1) % 4); break;
    case CA_WINSIZE: do_action(MI_SIZE1 + g_scale % 4); break;
    case CA_RES3D:
        if (g_gl && !g_classic) {                                /* 1x 2x 3x 4x 6x 8x Auto */
            static const int ids[7] = { MI_RES1, MI_RES2, MI_RES3, MI_RES4, MI_RES6, MI_RES8, MI_RES_AUTO }, sc[7] = { 1, 2, 3, 4, 6, 8, 0 };
            int cur = 6; for (int i = 0; i < 6; i++) if (!g_res_auto && g_scale3d == sc[i]) cur = i;
            do_action(ids[(cur + 1) % 7]);
        }
        break;
    case CA_MODE: if (g_gl) do_action(g_classic ? MI_ENHANCED : MI_CLASSIC); break;
    case CA_LCD: do_action(MI_LCD); break;
    case CA_SHELL: do_action(MI_SHELL); break;
    case CA_ACTUAL: do_action(MI_ACTUAL); break;
    case CA_VOLDOWN: case CA_VOLUP:
        g_volume += a == CA_VOLUP ? 10 : -10;
        g_volume = g_volume < 0 ? 0 : g_volume > 100 ? 100 : g_volume;
        g_mute = 0;
        volume_window_refresh(); notice("Volume %d%%", g_volume); settings_save(); menu_sync();
        break;
    case CA_RESET: do_action(MI_RESET); break;
    case CA_SHOT: do_action(MI_SHOT); break;
    case CA_REPORT: do_action(MI_REPORT); break;
    case CA_HDTEXT: do_action(MI_HD_TEXT); break;
    case CA_SNAP_TAKE: do_action(MI_SNAP_SAVE); break;
    case CA_SNAP_LOAD: do_action(MI_SNAP_LOAD); break;
    case CA_SNAPS: do_action(MI_SNAPS); break;
    case CA_MENU: if (g_gl) { if (ingame_menu_is_open()) ingame_menu_close(); else ingame_menu_open(); } break;
    }
}

/* Game > Controls: waiting for the key or button the player presses for an action */
static int g_cap_action = -1, g_cap_what;                    /* what: 0 key, 1 second key, 2 controller button */
static int g_pad_resync;                                     /* a button just given out: don't fire it while still held */
static void capture_done(const char* what) {
    if (what) notice("%s: %s", g_ctl[g_cap_action].name, what); else notice("Not changed");
    g_cap_action = -1;
    controls_save();
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "0");
    controls_window_capture(0, NULL);
    controls_window_refresh();
}
static void capture_key(SDL_Scancode k, Uint16 mod) {
    if (k == SDL_SCANCODE_ESCAPE) { capture_done(NULL); return; }
    if (g_cap_what == 2) return;                                 /* a controller button is wanted */
    int is_mod = k == SDL_SCANCODE_LCTRL || k == SDL_SCANCODE_RCTRL || k == SDL_SCANCODE_LALT || k == SDL_SCANCODE_RALT ||
                 k == SDL_SCANCODE_LSHIFT || k == SDL_SCANCODE_RSHIFT;
    int key = (int)k;
    if (!is_mod && g_cap_action >= CA_N_DS) key |= (mod & KMOD_CTRL ? CTL_MOD_CTRL : 0) | (mod & KMOD_ALT ? CTL_MOD_ALT : 0) | (mod & KMOD_SHIFT ? CTL_MOD_SHIFT : 0);
    controls_set_key(g_cap_action, g_cap_what, key);
    char n[64]; controls_key_name(key, n, sizeof n);
    capture_done(n);
}
static void capture_pad(int pad) {
    if (g_cap_what != 2) return;
    controls_set_pad(g_cap_action, pad);
    char n[64]; controls_pad_name(pad, n, sizeof n);
    capture_done(n);
}
static void capture_wait(void) {                                /* the game waits meanwhile */
    {   char pr[160];
        snprintf(pr, sizeof pr, g_cap_what == 2 ? "Press a controller button for: %s   (Esc cancels)" : "Press a key for: %s   (Esc cancels)", g_ctl[g_cap_action].name);
        /* the controller's buttons come through even if the dialog keeps the focus */
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
        controls_window_capture(1, pr);
    }
    SDL_RaiseWindow(g_win);
    while (g_cap_action >= 0) {
        snprintf(g_notice, sizeof g_notice, g_cap_what == 2 ? "Press a controller button for: %s (Esc cancels)" : "Press a key for: %s (Esc cancels)", g_ctl[g_cap_action].name);
        g_notice_until = SDL_GetPerformanceCounter() + g_perf_freq;
        update_title(g_last_fps);
        handle_events(); present(); SDL_Delay(15);
    }
    g_next_frame = SDL_GetPerformanceCounter();
    g_pad_resync = 1;
}

/* Game > Controls inside the game: every action with its keys and button; pick
 * one, then what to change, then press the new key or button. */
static void capture_wait_ingame(void) {
    char pr[200];
    snprintf(pr, sizeof pr, g_cap_what == 2 ? "Press a controller button for:\n\n%s\n\n(Esc on the keyboard cancels.)" : "Press a key for:\n\n%s\n\n(Esc cancels.)", g_ctl[g_cap_action].name);
    static const char* B[1] = { "Waiting..." };
    ingame_dialog_begin("Controls", pr, B, 1, 0, 0, NULL, 0);
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    while (g_cap_action >= 0) { handle_events(); present(); SDL_Delay(15); }
    ingame_dialog_cancel(); (void)ingame_dialog_result(NULL);
    g_next_frame = SDL_GetPerformanceCounter();
    g_pad_resync = 1; g_menu_release = 1;
}
static int controls_ingame(void) {
    if (!g_gl || !g_win || g_hidden) return 0;
    int sel = 0;
    for (;;) {
        static char itxt[CA_N + 1][160], rtxt[CA_N + 1][80]; static const char* items[CA_N + 1]; static const char* rights[CA_N + 1];
        for (int a = 0; a < CA_N; a++) {
            char k0[48], k1[48], pd[48];
            controls_key_name(g_ctl_key[a][0], k0, sizeof k0); controls_key_name(g_ctl_key[a][1], k1, sizeof k1); controls_pad_name(g_ctl_pad[a], pd, sizeof pd);
            snprintf(itxt[a], sizeof itxt[a], "%s", g_ctl[a].name);
            if (g_ctl_key[a][1]) snprintf(rtxt[a], sizeof rtxt[a], "%s, %s  |  %s", k0, k1, pd); else snprintf(rtxt[a], sizeof rtxt[a], "%s  |  %s", k0, pd);
            items[a] = itxt[a]; rights[a] = rtxt[a];
        }
        snprintf(itxt[CA_N], sizeof itxt[CA_N], "Put back every key and button as they were at first"); rtxt[CA_N][0] = 0;
        items[CA_N] = itxt[CA_N]; rights[CA_N] = rtxt[CA_N];
        int r = list_run("Controls (keyboard  |  controller)", items, rights, CA_N + 1, sel, "A / Enter: change     B / Esc: back");
        if (r < 0) return 1;
        sel = r;
        if (r == CA_N) { if (ask_yes("Controls", "Put back every key and button as they were at first?", "Put them back")) { controls_defaults(); controls_save(); } continue; }
        static const char* B[4] = { "Its key", "A second key", "Its controller button", "Back" };
        int w = choose(g_ctl[r].name, "What do you want to change? Then press the new key or button. If another action had it, the two swap.", B, 4, 0, 3);
        if (w < 0 || w > 2) continue;
        if (w == 2 && !g_pad) { info_box(SDL_MESSAGEBOX_INFORMATION, "Controls", "No controller found: connect one, then try again.", g_win); continue; }
        g_cap_action = r; g_cap_what = w;
        capture_wait_ingame();
    }
}

/* the chat box first: clicks on it, and every key while typing in it */
/* The re-creator's screen (rceditor.c): the keys, a controller and clicks on it are its own. */
static int rced_event(const SDL_Event* e) {
    if (!g_gl || !g_win || !rced_shown() || ingame_menu_is_open()) return 0;
    Uint32 me = SDL_GetWindowID(g_win);
    if (e->type == SDL_KEYDOWN && e->key.windowID == me && !e->key.repeat && e->key.keysym.scancode == SDL_SCANCODE_H) { rced_fold(!rced_folded()); return 1; }
    if (rced_folded()) {                                         /* a tab: the game gets everything but a click on it */
        if ((e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEBUTTONUP) && e->button.windowID == me && e->button.button == SDL_BUTTON_LEFT) {
            int dw, dh, ww, wh; SDL_GL_GetDrawableSize(g_win, &dw, &dh); SDL_GetWindowSize(g_win, &ww, &wh);
            int x = ww > 0 ? e->button.x * dw / ww : e->button.x, y = wh > 0 ? e->button.y * dh / wh : e->button.y;
            if (e->type == SDL_MOUSEBUTTONUP) return rced_contains(x, y);
            return rced_mouse_down(x, y);
        }
        return 0;
    }
    if (e->type == SDL_CONTROLLERBUTTONDOWN && e->cbutton.button == SDL_CONTROLLER_BUTTON_Y) { rced_fold(1); return 1; }
    if (e->type == SDL_KEYDOWN && e->key.windowID == me) {
        SDL_Scancode k = e->key.keysym.scancode;
        int a = k == SDL_SCANCODE_UP || k == SDL_SCANCODE_W ? RCED_UP : k == SDL_SCANCODE_DOWN || k == SDL_SCANCODE_S ? RCED_DOWN :
                k == SDL_SCANCODE_LEFT || k == SDL_SCANCODE_A ? RCED_LEFT : k == SDL_SCANCODE_RIGHT || k == SDL_SCANCODE_D ? RCED_RIGHT :
                k == SDL_SCANCODE_RETURN || k == SDL_SCANCODE_KP_ENTER || k == SDL_SCANCODE_SPACE ? RCED_OK :
                k == SDL_SCANCODE_ESCAPE || k == SDL_SCANCODE_BACKSPACE ? RCED_BACK : 0;
        if (a) { rced_input(a); return 1; }
        if (controls_key_action(k, e->key.keysym.mod) == CA_MENU) return 0;   /* (the in-game menu still opens) */
        return 1;
    }
    if (e->type == SDL_KEYUP && e->key.windowID == me) return 1;
    if (e->type == SDL_CONTROLLERBUTTONDOWN) {
        int b = e->cbutton.button;
        int a = b == SDL_CONTROLLER_BUTTON_DPAD_UP ? RCED_UP : b == SDL_CONTROLLER_BUTTON_DPAD_DOWN ? RCED_DOWN :
                b == SDL_CONTROLLER_BUTTON_DPAD_LEFT ? RCED_LEFT : b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT ? RCED_RIGHT :
                b == SDL_CONTROLLER_BUTTON_A ? RCED_OK : b == SDL_CONTROLLER_BUTTON_B ? RCED_BACK : 0;
        if (a) { rced_input(a); return 1; }
        return 0;
    }
    if (e->type == SDL_CONTROLLERAXISMOTION && (e->caxis.axis == SDL_CONTROLLER_AXIS_LEFTX || e->caxis.axis == SDL_CONTROLLER_AXIS_LEFTY)) {
        static int held[2]; int i = e->caxis.axis == SDL_CONTROLLER_AXIS_LEFTY, v = e->caxis.value;
        int dir = v > 20000 ? 1 : v < -20000 ? -1 : 0;
        if (dir && dir != held[i]) rced_input(i ? (dir > 0 ? RCED_DOWN : RCED_UP) : (dir > 0 ? RCED_RIGHT : RCED_LEFT));
        if (abs(v) < 12000 || dir) held[i] = dir;
        return 1;
    }
    if ((e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEBUTTONUP) && e->button.windowID == me) {
        int dw, dh, ww, wh; SDL_GL_GetDrawableSize(g_win, &dw, &dh); SDL_GetWindowSize(g_win, &ww, &wh);
        int x = ww > 0 ? e->button.x * dw / ww : e->button.x, y = wh > 0 ? e->button.y * dh / wh : e->button.y;
        if (e->type == SDL_MOUSEBUTTONUP) return rced_contains(x, y);
        if (e->button.button == SDL_BUTTON_LEFT) return rced_mouse_down(x, y);
        return rced_contains(x, y);
    }
    return 0;
}

/* What the re-creator's screen asked for: a name typed, its help. */
static void rced_requests(void) {
    int r = rced_request();
    if (r == RCED_REQ_RENAME) {
        RcLook l; if (!recreate_read(rced_member(), &l)) return;
        char* t = ask_text_any("Rename", "A new name: up to 10 letters, digits, spaces and . - '", (const char*)l.name, RC_NAME_MAX);
        if (t) { rced_set_name(t); free(t); }
    } else if (r == RCED_REQ_HELP)
        info_box(SDL_MESSAGEBOX_INFORMATION, "Recreate a character",
                 "Change a party member's looks and name while you play. The game keeps running behind this screen, so the character "
                 "changes on screen a moment after each change.\n\n"
                 "Mouse: click a face, a hairstyle or a colour; the arrows step through characters, height and width.\n"
                 "Keyboard or controller: up and down choose a row, left and right change it, Enter (A) on Rename types a new name.\n"
                 "Hide to look (H, or Y on a controller) folds the screen to a tab: walk or turn the camera to see the character, then H or a click on the tab opens it again.\n\n"
                 "Faces and hairstyles 1-10 are the character creator's. The ones marked + are extras it doesn't offer "
                 "(a man has one of each, a woman three; extra hairstyles have their own colour).\n\n"
                 "Only while walking around, never while playing together. Gear only one body can wear has to come off before changing the body.\n\n"
                 "Done keeps the changes; Cancel puts back the looks from when the screen was opened. "
                 "To keep the new look, save in the game as usual.", g_win);
}

static int chat_event(const SDL_Event* e) {
    if (!g_gl || !g_win || !chat_shown()) return 0;
    Uint32 me = SDL_GetWindowID(g_win);
    if (chat_typing()) {
        if (e->type == SDL_KEYDOWN && e->key.windowID == me) { chat_key(e->key.keysym.scancode, (e->key.keysym.mod & KMOD_CTRL) != 0); return 1; }
        if (e->type == SDL_KEYUP && e->key.windowID == me) return 1;
        if (e->type == SDL_TEXTINPUT) { chat_text(e->text.text); return 1; }
    }
    if ((e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEBUTTONUP) && e->button.windowID == me) {
        int dw, dh, ww, wh; SDL_GL_GetDrawableSize(g_win, &dw, &dh); SDL_GetWindowSize(g_win, &ww, &wh);
        int x = ww > 0 ? e->button.x * dw / ww : e->button.x, y = wh > 0 ? e->button.y * dh / wh : e->button.y;
        if (e->type == SDL_MOUSEBUTTONUP) return chat_contains(x, y);
        if (e->button.button == SDL_BUTTON_LEFT) return chat_mouse_down(x, y);
        return chat_contains(x, y);
    }
    return 0;
}

static void handle_events(void) {
    SDL_Event e;
    {   static int said; if (!said && g_frame > 90 && g_win) { said = 1;   /* playing another slot than the first: say which */
            if (slots_active() > 1) { SlotInfo si; slot_info(slots_active(), &si); const char* nm = slot_name(slots_active());
                notice("Save slot %d%s%s", slots_active(), nm[0] || si.hero[0] ? ": " : "", nm[0] ? nm : si.hero); } } }
    if (g_switched_to_dyn && g_frame > 60 && g_win) {             /* v35.1, once: why the screen looks different */
        g_switched_to_dyn = 0;
        settings_save();
        info_box(SDL_MESSAGEBOX_INFORMATION, "Dynamic Widescreen",
            "DQIX Enhanced now starts in Dynamic Widescreen: the field fills the screen, the map stays in the corner.\n\n"
            "Your screen settings were reset to it once, for this update. To play another way, open the new Presets menu "
            "(Basic Widescreen, Dynamic Widescreen, or Classic Mode as on the DS). You'll only see this message once.", g_win);
    }
    while (SDL_PollEvent(&e)) {
        int mi = menu_command(&e);
        if (mi) { do_action(mi); continue; }
        if (rced_event(&e)) continue;
        if (chat_event(&e)) continue;
        if (ingame_menu_is_open() && g_win && g_cap_action < 0) {   /* the in-game menu takes the keys and the mouse */
            int act = 0, used = 0;
            if (e.type == SDL_KEYDOWN && e.key.windowID == SDL_GetWindowID(g_win)) {
                int a = e.key.repeat ? -1 : controls_key_action(e.key.keysym.scancode, e.key.keysym.mod);
                if (a == CA_MENU) ingame_menu_close();
                else used = ingame_menu_key(e.key.keysym.scancode, &act);
                used = 1;
            } else if ((e.type == SDL_MOUSEMOTION && e.motion.windowID == SDL_GetWindowID(g_win)) ||
                       ((e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) && e.button.windowID == SDL_GetWindowID(g_win)) ||
                       e.type == SDL_MOUSEWHEEL) {
                int dw, dh, ww, wh; SDL_GL_GetDrawableSize(g_win, &dw, &dh); SDL_GetWindowSize(g_win, &ww, &wh);
                SDL_Event c = e;                                      /* (drawable pixels: high-DPI screens) */
                if (ww > 0 && wh > 0) {
                    if (c.type == SDL_MOUSEMOTION) { c.motion.x = c.motion.x * dw / ww; c.motion.y = c.motion.y * dh / wh; }
                    else if (c.type != SDL_MOUSEWHEEL) { c.button.x = c.button.x * dw / ww; c.button.y = c.button.y * dh / wh; }
                }
                used = ingame_menu_mouse(&c, &act);
            } else if (e.type == SDL_TEXTINPUT) { ingame_text_input(e.text.text); used = 1; }
            else if (e.type == SDL_KEYUP) used = 1;
            if (act) do_action(act);
            if (used) continue;
        }
        switch (e.type) {
        case SDL_QUIT: quit_ask(); break;
        case SDL_MOUSEWHEEL:                                     /* the battle log: the wheel over it scrolls back */
            if (g_win && e.wheel.windowID == SDL_GetWindowID(g_win) && battle_log_wheel(e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y)) break;
            break;
        case SDL_KEYDOWN: {
            if (e.key.repeat || !g_win) break;
            SDL_Scancode k = e.key.keysym.scancode;
            if (g_cap_action >= 0) { capture_key(k, e.key.keysym.mod); break; }   /* Game > Controls: the new key */
            int in2 = g_win2 && e.key.windowID == SDL_GetWindowID(g_win2);   /* typed in the second window */
            if (k == SDL_SCANCODE_ESCAPE) {                          /* fullscreen: back to a window; in a window: the in-game menu (` too) */
                if (in2 && g_win2_full) second_window_fullscreen();
                else if (g_fullscreen) do_action(MI_FULL);
                else if (g_gl) ingame_menu_open();
                else quit_ask();
                break;
            }
            if (k == SDL_SCANCODE_RETURN && (e.key.keysym.mod & KMOD_ALT)) { if (in2) { second_window_fullscreen(); settings_save(); } else do_action(MI_FULL); break; }
            int a = controls_key_action(k, e.key.keysym.mod);
            if (a < 0 && battle_log_shown(NULL) && (k == SDL_SCANCODE_PAGEUP || k == SDL_SCANCODE_PAGEDOWN || k == SDL_SCANCODE_END)) {
                battle_log_scroll(k == SDL_SCANCODE_END ? 0 : k == SDL_SCANCODE_PAGEUP ? 5 : -5);   /* the battle log: back, forward, the newest */
                break;
            }
            if (a == CA_FULL && in2) { second_window_fullscreen(); settings_save(); break; }
            if (a >= 0) hotkey(a);
            break;
        }
        case SDL_CONTROLLERBUTTONDOWN:
            if (g_cap_action >= 0) capture_pad(e.cbutton.button);
            break;
        case SDL_CONTROLLERAXISMOTION:
            if (g_cap_action >= 0 && e.caxis.value > 16000 && (e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT || e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT))
                capture_pad(e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT ? CTL_PAD_LT : CTL_PAD_RT);
            break;
        case SDL_MOUSEBUTTONDOWN:
            /* fullscreen: a double click outside the touch screen (the top screen, the
             * console, the edges) goes back to the window; on the touch screen
             * clicks are the stylus */
            if (e.button.button == SDL_BUTTON_LEFT && e.button.clicks == 2) {
                int tx, ty, in2 = g_win2 && e.button.windowID == SDL_GetWindowID(g_win2);
                if (in2 && g_win2_full && !to_touch_in(g_win2, e.button.x, e.button.y, &tx, &ty, 0)) { second_window_fullscreen(); settings_save(); }
                else if (!in2 && g_fullscreen && !to_touch(e.button.x, e.button.y, &tx, &ty, 0)) do_action(MI_FULL);
            }
            break;
        case SDL_MOUSEMOTION:
            /* fullscreen: the menu bar appears while the mouse is at the top edge */
            if (g_win2 && g_win2_full && e.motion.windowID == SDL_GetWindowID(g_win2)) {   /* the second window's bar, the same way */
                static int peek2;
                if (!peek2 && e.motion.y <= 1) { peek2 = 1; menu_show_second(1); }
                else if (peek2 && e.motion.y > 80) { peek2 = 0; menu_show_second(0); }
            }
            if (g_fullscreen && e.motion.windowID == SDL_GetWindowID(g_win)) {
                g_menu_peek = menu_strip_shown();                 /* (it also hides itself after a menu closes) */
                if (!g_menu_peek && e.motion.y <= 1) { g_menu_peek = 1; menu_strip(1); }   /* over the picture, which keeps its size */
                else if (g_menu_peek && e.motion.y > 80) { menu_strip(0); g_menu_peek = menu_strip_shown(); }
            }
            break;
        case SDL_WINDOWEVENT:
            if (e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED && !g_headless && !g_hidden && g_frame > 120)   /* (outfit files edited outside; */
                { outfits_check(); transmog_reload_if_changed(); }                                                  /*  not at the start: read then) */
            if (e.window.event == SDL_WINDOWEVENT_CLOSE) {           /* two windows: closing the second one goes back to one */
                if (g_win2 && e.window.windowID == SDL_GetWindowID(g_win2)) do_action(MI_STACKED);
                else quit_ask();
                break;
            }
            if (g_win2 && e.window.windowID == SDL_GetWindowID(g_win2)) {
                if ((e.window.event == SDL_WINDOWEVENT_MOVED || e.window.event == SDL_WINDOWEVENT_RESIZED) && !g_win2_full) second_window_keep_rect();
                break;
            }
            if (e.window.event == SDL_WINDOWEVENT_DISPLAY_CHANGED && g_opt.actual) { update_actual(); if (!g_fullscreen) layout_window(); }
            break;
        case SDL_CONTROLLERDEVICEADDED:
            if (!g_pad) g_pad = SDL_GameControllerOpen(e.cdevice.which);
            break;
        case SDL_CONTROLLERDEVICEREMOVED:
            if (g_pad && SDL_GameControllerGetJoystick(g_pad) == SDL_JoystickFromInstanceID(e.cdevice.which)) { SDL_GameControllerClose(g_pad); g_pad = NULL; }
            break;
        }
    }
}

/* The lists of cheats and codes (mod_cheatmenu.c, from DQIX-Enhanced-AR by mogelpeter) in the in-game menu: what they
 * need from the window, as function pointers (the other players' consoles, dqixcore, have no window). */
static void mu_open(void) { ingame_menu_open(); }
static void mu_list(const char* title, const char* const* items, const char* const* rights, int n, int sel, const char* foot) { ingame_list_begin(title, items, rights, n, sel, foot); }
static int mu_list_result(void) { return ingame_list_result(); }
static void mu_text(const char* title, const char* prompt, const char* initial, int max) { ingame_text_begin(title, prompt, initial, max); SDL_StartTextInput(); }
static int mu_text_result(char* out, size_t n) {
    int r = ingame_text_result(out, n);
    if (r != -2) SDL_StopTextInput();
    return r;
}
static void mu_dialog(const char* title, const char* text, const char* const* buttons, int n, int def, int cancel) { ingame_dialog_begin(title, text, buttons, n, def, cancel, NULL, 0); }
static int mu_dialog_result(void) { return ingame_dialog_result(NULL); }
static int mu_busy(void) { return ingame_dialog_is_on(); }
static void mu_clip_set(const char* text) { SDL_SetClipboardText(text); }
static char* mu_clip_get(void) {
    char* s = SDL_HasClipboardText() ? SDL_GetClipboardText() : NULL;
    char* out = s ? strdup(s) : NULL;
    if (s) SDL_free(s);
    return out;
}
static void mu_restart(void) { restart_with(NULL); }
static void mu_quit(void) { backup_flush(); settings_save(); exit(0); }
static void mod_ui_frame(void) {
    static const ModUi ui = { mu_open, mu_list, mu_list_result, mu_text, mu_text_result, mu_dialog, mu_dialog_result, mu_busy, mu_clip_set, mu_clip_get, mu_restart, mu_quit };
    if (!g_win || !g_gl) return;
    mod_ui_tick(&ui);
}

void frontend_frame(void) {
    if (g_count_done) { g_count_done = 0; settings_save(); }      /* (the player count: the day and number the relay gave) */
    if (g_hidden) { sound_discard(); return; }
    uint64_t t_start = SDL_GetPerformanceCounter();
    if (!g_perf_end) g_perf_end = t_start;
    PerfRec* pr = &g_perf[g_perf_pos % PERF_N];
    pr->frame = g_frame; pr->busy = (float)ticks_ms(t_start - g_perf_end);
    pr->gl = (float)g_gl_stats.render_ms; pr->upload = (float)g_gl_stats.upload_ms; pr->uploads = g_gl_stats.uploads; pr->polys = g_gl_stats.polys;
    memset(&g_gl_stats, 0, sizeof g_gl_stats);
    { extern double g_t2d_ms; static double last; pr->d2 = (float)(g_t2d_ms - last); last = g_t2d_ms; }
    pr->audio_ms = (int)(sound_buffered() * 1000 / 32768);
    handle_events();
    sn_frame();
    if (!g_headless) {                                          /* music packs (playing together: only the songs every player has, music.c) */
        static int was = -1; int want = g_mus_pack;
        if (want != was) { if (was >= 0 || !want) music_enable(want); was = want; }
        {   /* the music pack store's download: how far, then used at once */
            static unsigned long long last; char t[300]; int ok = 0;
            int st = modstore_poll(t, sizeof t, &ok);
            if (st == 1 && g_frame - last >= 120) { last = g_frame; notice("%s", t); }
            else if (st == 0) {
                if (ok) {
                    char folder[48]; int k = modstore_last(folder, sizeof folder);
                    snprintf(g_mus_in_use, sizeof g_mus_in_use, "%s", folder);
                    char md[300]; modstore_folder(g_mus_in_use, md, sizeof md); music_set_folder(md);
                    music_reload(); if (!g_mus_pack) { g_mus_pack = 1; music_enable(1); was = 1; }
                    settings_save();
                    notice("Music pack %s: %d recordings, in use (from the next time each song starts)", folder, k);
                } else info_box(SDL_MESSAGEBOX_INFORMATION, "Music pack store", t, g_win);
            }
        }
        transmog_block(session_running());                     /* transmog: the same (it changes what the game loads) */
        cheats_block(session_running());                       /* cheats: the same (they change the game's memory) */
        char nm[64]; if (music_now(nm, sizeof nm) && g_mus_names && g_win) notice("Music: %s", nm);   /* Mods > Show each song's name */
        music_export_poll();
        const char* cm = cheats_frame();                       /* the cheats that work every frame; the enemies' HP, if chosen */
        if (cm && g_win) notice("%s", cm);
        battle_log_frame();                                    /* Mods: battle log (every frame, also when frames aren't drawn) */
        enemy_info_frame();                                    /* Mods: enemy info (the drops of a battle just won) */
    }
    if (g_win) {
        const Uint8* ks = SDL_GetKeyboardState(NULL);
        chat_frame();
        rced_frame(); rced_requests(); share_poll();
        int ed_keys = rced_shown() && !rced_folded();
        g_fe_keys = (chat_typing() || ed_keys ? 0 : key_bits(ks)) | pad_bits();   /* (typing in the chat: the keys are the chat's) */
        if (ed_keys) g_fe_keys = 0, g_fe_stick_keys = 0, g_fe_stick_x = g_fe_stick_y = 0;   /* (the re-creator's screen: keys and controller are its own) */
        static int always_fast = -1; if (always_fast < 0) always_fast = getenv("DQIX_FAST") != NULL;   /* tests */
        g_fast = (g_ff_hold && (controls_key_held(CA_FAST, ks) || controls_pad_held(CA_FAST, g_pad))) || always_fast || g_turbo;
        {   /* the controller's own shortcuts (stick clicks, triggers...): when pressed */
            static uint8_t was[CA_N];
            for (int a = CA_N_DS; a < CA_N; a++) {
                int now = (a != CA_FAST || !g_ff_hold) && controls_pad_held(a, g_pad);
                if (now && !was[a] && !g_pad_resync) hotkey(a);
                was[a] = (uint8_t)now;
            }
            g_pad_resync = 0;
            /* widescreen: the other screen shows while the swap button is held */
            if (g_peek && !controls_key_held(CA_SWAP, ks) && !controls_pad_held(CA_SWAP, g_pad)) g_peek = 0;
            g_tex_compare = controls_key_held(CA_COMPARE, ks) || controls_pad_held(CA_COMPARE, g_pad);
            if (!wide_now()) g_peek = 0;
            { static int tp = -1; if (tp < 0) tp = getenv("DQIX_TEST_PEEK") != NULL; if (tp && wide_now()) g_peek = 1; }   /* tests */
            /* reset: Start + Select + L + R held for a second on the controller (wherever they are mapped) */
            static int held_for;
            int combo = g_pad && controls_pad_held(CA_START, g_pad) && controls_pad_held(CA_SELECT, g_pad) &&
                        controls_pad_held(CA_L, g_pad) && controls_pad_held(CA_R, g_pad) && !session_requested();
            if (combo) {
                if (++held_for == 1) notice("Resetting... (keep holding Start + Select + L + R)");
                if (held_for >= 60) { held_for = 0; restart_with(NULL); }
            } else if (held_for) { if (held_for < 60) notice("Reset cancelled"); held_for = 0; }
            int ca, cw;                                           /* Game > Controls asked for a new key */
            if (controls_window_request(&ca, &cw) && ca >= 0 && ca < CA_N) {
                if (cw == 2 && !g_pad) notice("No controller found: connect one, then try again");
                else { g_cap_action = ca; g_cap_what = cw; capture_wait(); }
            }
        }
        int mx, my;
        Uint32 mb = SDL_GetMouseState(&mx, &my);
        if (g_frame < g_test_click_until) { mx = g_test_cx; my = g_test_cy; mb |= SDL_BUTTON(SDL_BUTTON_LEFT); }   /* (tests) */
        int tx, ty;
        static int dragging;                                  /* the press began on the touch screen */
        int held = (mb & SDL_BUTTON(SDL_BUTTON_LEFT)) != 0;
        {   /* a press that began on the chat box isn't the stylus */
            static int on_chat; int dw, dh, ww, wh; SDL_GL_GetDrawableSize(g_win, &dw, &dh); SDL_GetWindowSize(g_win, &ww, &wh);
            if (held && !dragging && SDL_GetMouseFocus() == g_win) on_chat = ww > 0 && wh > 0 && (chat_contains(mx * dw / ww, my * dh / wh) || rced_contains(mx * dw / ww, my * dh / wh));
            if (!held) on_chat = 0;
            if (on_chat) held = 0;
        }
        g_fe_touch = held && to_touch_in(SDL_GetMouseFocus(), mx, my, &tx, &ty, dragging);
        dragging = g_fe_touch;
        if (g_fe_touch) { g_fe_tx = tx; g_fe_ty = ty; }
        uint64_t tp = SDL_GetPerformanceCounter();
        present();
        pr->present = (float)ticks_ms(SDL_GetPerformanceCounter() - tp);
        {   /* the in-game menu: Select + Start together also opens it (a controller without a Home button) */
            static int was_combo = 1;
            int combo = g_pad && g_gl && controls_pad_held(CA_START, g_pad) && controls_pad_held(CA_SELECT, g_pad) &&
                        !controls_pad_held(CA_L, g_pad) && !controls_pad_held(CA_R, g_pad);   /* (+ L + R: reset) */
            if (combo && !was_combo && !ingame_menu_is_open()) ingame_menu_open();
            was_combo = combo;
        }
        {   /* DQIX_MENU_TEST=frame:keys (tests): the in-game menu opened then, the keys pressed one by one
             * (U up, D down, E enter, B back, R right, L left), the window saved after each as menuNN.ppm */
            static long long at = -2; static char keys[200];
            if (at == -2) { const char* e = getenv("DQIX_MENU_TEST"); at = -1; if (e) { at = atoll(e); const char* c = strchr(e, ':'); snprintf(keys, sizeof keys, "%s", c ? c + 1 : ""); } }
            if (at >= 0 && g_frame == (uint64_t)at && g_gl) {
                ingame_menu_open();
                int w, h; SDL_GL_GetDrawableSize(g_win, &w, &h);
                for (int i = 0; ; i++) {
                    present();
                    { uint8_t* rgb = gl_read_window(w, h); char path[32]; snprintf(path, sizeof path, "menu%02d.ppm", i);
                      FILE* f = fopen(path, "wb"); if (f) { fprintf(f, "P6\n%d %d\n255\n", w, h); fwrite(rgb, 1, (size_t)w * h * 3, f); fclose(f); } free(rgb); }
                    if (!keys[i] || !ingame_menu_is_open()) break;
                    char k = keys[i]; int act = 0;
                    SDL_Scancode sc = k == 'U' ? SDL_SCANCODE_UP : k == 'D' ? SDL_SCANCODE_DOWN : k == 'E' ? SDL_SCANCODE_RETURN :
                                      k == 'B' ? SDL_SCANCODE_ESCAPE : k == 'R' ? SDL_SCANCODE_RIGHT : SDL_SCANCODE_LEFT;
                    ingame_menu_key(sc, &act);
                    if (act) do_action(act);
                }
                ingame_menu_close();
            }
        }
        {   /* DQIX_RCED_TEST=frame:keys (tests): the re-creator's screen opened then; every 45 frames the window saved
             * (rcedNN.ppm) and the next key pressed (U D L R up down left right, E enter, B back, N renamed "Tester") */
            static long long at = -2; static char keys[200]; static int i;
            if (at == -2) { const char* e = getenv("DQIX_RCED_TEST"); at = -1; if (e) { at = atoll(e); const char* c = strchr(e, ':'); snprintf(keys, sizeof keys, "%s", c ? c + 1 : ""); } }
            if (at >= 0 && g_gl && g_frame >= (uint64_t)at + 45u * (uint64_t)i) {
                if (i == 0) { const char* why = rced_open(); fprintf(stderr, "rced test: open: %s\n", why ? why : "ok"); }
                present();
                int w, h; SDL_GL_GetDrawableSize(g_win, &w, &h);
                { uint8_t* rgb = gl_read_window(w, h); char path[32]; snprintf(path, sizeof path, "rced%02d.ppm", i);
                  FILE* f = fopen(path, "wb"); if (f) { fprintf(f, "P6\n%d %d\n255\n", w, h); fwrite(rgb, 1, (size_t)w * h * 3, f); fclose(f); } free(rgb); }
                char k = keys[i];
                if (!k) at = -1;
                else if (k == 'N') rced_set_name("Tester");
                else if (k == 'H') rced_fold(!rced_folded());
                else rced_input(k == 'U' ? RCED_UP : k == 'D' ? RCED_DOWN : k == 'L' ? RCED_LEFT : k == 'R' ? RCED_RIGHT : k == 'E' ? RCED_OK : RCED_BACK);
                RcLook l; if (recreate_read(rced_member(), &l))
                    fprintf(stderr, "rced test f%llu key %c: shown %d member %d face %d hair %d colour %d eyes %d skin %d woman %d h %d w %d name %s | %s\n",
                            (unsigned long long)g_frame, k ? k : '-', rced_shown(), rced_member(), l.face, l.hair, l.hair_colour, l.eye_colour, l.skin, l.woman,
                            l.height, l.width, (const char*)l.name, rced_last_note());
                i++;
            }
        }
        mod_ui_frame();                                       /* the lists of cheats and codes: their screens */
        research_frame();                                     /* research mode: asked once */
        if (ingame_menu_is_open()) {                          /* the game waits while it is open (playing with friends: it goes on) */
            int alone = !session_requested();
            do {
                int act = 0;
                handle_events();
                ingame_menu_pad(g_pad, &act, SDL_GetTicks());
                if (act) do_action(act);
                mod_ui_frame();
                if (alone && ingame_menu_is_open()) { present(); SDL_Delay(15); }
            } while (alone && ingame_menu_is_open());
            g_fe_keys = 0; g_fe_touch = 0;                        /* nothing of it reaches the game */
            g_menu_release = 1;
            if (alone) { g_next_frame = SDL_GetPerformanceCounter(); g_fps_t0 = 0; }
        }
        if (g_menu_release) {                                 /* after the menu: the game gets the buttons once they are let go */
            if (g_fe_keys || g_fe_touch) { g_fe_keys = 0; g_fe_touch = 0; }
            else g_menu_release = 0;
        }
        if (g_paused) {                                       /* Game > Pause: keep the window alive, the game waits */
            update_title(0);
            while (g_paused) { handle_events(); present(); SDL_Delay(15); }
            g_next_frame = SDL_GetPerformanceCounter();
            g_fps_t0 = 0;
        }
    } else g_fe_keys = pad_bits();
    uint64_t t_wait = SDL_GetPerformanceCounter();

    /* pacing */
    uint64_t now = SDL_GetPerformanceCounter();
    uint64_t period = (uint64_t)(g_perf_freq / DS_FPS);
    if (g_fast) {
        sound_discard();
        g_next_frame = now;
    } else {
        /* An even beat of one frame per 1/59.83 s from the PC's precise clock.
         * The sound card's clock drifts slightly from it, so the amount of sound
         * queued (averaged, since the card takes it in ~31 ms chunks) nudges the
         * beat by at most 0.5%: too much queued -> slightly slower, too little ->
         * slightly faster. Pacing by the queue directly released frames in pairs. */
        double adjust = 1.0;
        if (g_audio) {
            static double avg = -1;
            double q = (double)sound_buffered();
            avg = avg < 0 ? q : avg + (q - avg) * 0.02;
            double err = (avg - (double)AUDIO_TARGET) / (double)AUDIO_TARGET;
            adjust = 1.0 + fmax(-0.005, fmin(0.005, err * 0.02));
        }
        g_next_frame += (uint64_t)((double)period * adjust);
        if (now > g_next_frame + period * 6) g_next_frame = now;          /* fell far behind: don't try to catch up */
        else {
            while ((now = SDL_GetPerformanceCounter()) < g_next_frame) {
                uint64_t left_us = (g_next_frame - now) * 1000000 / g_perf_freq;
                if (left_us > 2500) SDL_Delay((Uint32)(left_us / 1000 - 2));   /* sleep, then wait out the last ~2 ms precisely */
            }
        }
    }
    if (!g_audio) sound_discard();
    g_perf_end = SDL_GetPerformanceCounter();
    pr->wait = (float)ticks_ms(g_perf_end - t_wait); pr->fast = (uint8_t)g_fast;
    g_perf_pos++;
    g_fps_frames++;
    if (g_win && now - g_fps_t0 > g_perf_freq) {
        update_title(g_fps_frames * (double)g_perf_freq / (double)(now - g_fps_t0));
        g_fps_frames = 0; g_fps_t0 = now;
    }
}

void frontend_shutdown(void) {}
