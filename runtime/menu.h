/* The window's menu bar (Windows; macOS: menu_macos.m): every setting in one place. The frontend
 * owns the settings; this file only builds the menu, reports which item was
 * chosen, and shows check marks. Elsewhere the functions do nothing (Linux:
 * the in-game menu has every setting). */
#pragma once
#include "SDL.h"
#include "cheats.h"                  /* the Cheats menu's items (MI_CH_*) */
#include <stddef.h>

enum {
    MI_PAUSE = 100, MI_TURBO, MI_SHOT, MI_REPORT, MI_EXIT, MI_DLC,
    MI_CLASSIC = 110, MI_ENHANCED, MI_RES1, MI_RES2, MI_RES3, MI_RES4,
    MI_LCD = 120, MI_LCDCOL, MI_GRID, MI_GHOST, MI_BL1, MI_BL2, MI_BL3, MI_BL4, MI_LCDTEST,
    MI_SHELL = 130, MI_GAP, MI_ACTUAL, MI_SHELLC0,                      /* MI_SHELLC0 + colour index */
    MI_STACKED = 150, MI_SIDE, MI_SIZE1, MI_SIZE2, MI_SIZE3, MI_SIZE4, MI_INTEGER, MI_FULL,
    MI_CONTROLS = 170, MI_ABOUT, MI_UPDATE, MI_UPDATE_AUTO,
    MI_NET = 180, MI_SRV_ALTWFC, MI_SRV_WIIMMFI, MI_SRV_CUSTOM, MI_NET_HELP, MI_SRV_BUILTIN,
    MI_SES_HOST = 190, MI_SES_JOIN, MI_SES_START, MI_SES_LEAVE, MI_SES_NAME, MI_SES_HELP, MI_SES_FIND, MI_SES_CHAT_TYPE, MI_SES_CHAT_QUICK, MI_SES_CHAT_FOLD,
    MI_ANALOG = 200, MI_CORNER, MI_MODERN_HELP, MI_WIDE, MI_SWAP, MI_TWO,
    MI_FULL2 = 230, MI_POPOUT, MI_RES6, MI_RES8, MI_RES_AUTO, MI_SMOOTH,
    MI_OPACITY1 = 220,                                                  /* 100, 75, 50, 25% (+0..3) */
    MI_WIDE_DYN = 240, MI_SINGLE, MI_RESET, MI_VOLUME, MI_MUTE, MI_CONTROLS_EDIT,
    MI_CORNER0 = 250,                                                   /* + 0..3: top left, top right, bottom right, bottom left */
    MI_OUTLINE0 = 260,                                                  /* + 0..2: thin, medium, like the DS */
    MI_SCENE_BARS = 263, MI_SAVE_EXPORT, MI_SAVE_IMPORT, MI_SAVE_SLOTS,
    MI_SOFT_SHADOWS = 270, MI_SMOOTH_SHADE, MI_HD_TEXT,
    MI_DISCORD = 340, MI_JOIN_DISCORD, MI_COUNT_ME, MI_SES_KICK, MI_SES_BROWSE, MI_RESEARCH, MI_RESEARCH_ABOUT,
    MI_MUSPACK = 350, MI_MUSRELOAD, MI_MUSFOLDER, MI_MUSNAMES, MI_MUSEXPORT, MI_MUSSTORE, MI_MUSUSE,   /* Mods: music packs; the store, using one */
    MI_TRANSMOG = 360, MI_TMEDIT, MI_TMRELOAD, MI_TMITEMS, MI_ENEMYINFO, MI_BATTLELOG, MI_BLOGFILE, MI_EIREVEAL,
    MI_TEXPACK = 330, MI_TEXUP, MI_TEXDUMP, MI_TEXRELOAD, MI_TEXFOLDER, MI_MODS_HELP,
    MI_LANG1 = 300,                                                     /* English, French, German, Italian, Spanish (+0..4) */
    MI_SSIZE0 = 254,                                                    /* + 0..2: small, medium, large */
    MI_SEND_REPORT = 210,
    MI_HUD = 320,                                                       /* widescreen battles: the HUD over the 3D */
    MI_TMOUTFITS = 369,                                                 /* Mods > Transmog > Outfits */
    MI_TMREADME = 368,                                                  /* Mods > How transmog works (README.txt) */
    /* Presets (v34.2): one choice sets the graphics and the layout together; the one that
     * matches the settings is ticked */
    MI_P_BASIC = 370, MI_P_BASIC_DUAL, MI_P_DYN,
    MI_P_CL_STACKED, MI_P_CL_SHOWDS, MI_P_CL_SIDE, MI_P_CL_CORNER, MI_P_CL_TWO,
    MI_RC_WHO = 390, MI_RC_SEX, MI_RC_FACE, MI_RC_HAIR, MI_RC_HAIRCOL, MI_RC_EYES, MI_RC_SKIN,   /* Mods > Recreate a character */
    MI_RC_HEIGHT, MI_RC_WIDTH, MI_RC_NAME, MI_RC_UNDO, MI_RC_HELP,
    MI_SNAP_SAVE = 380, MI_SNAP_LOAD, MI_SNAPS, MI_SNAP_UNDO, MI_SNAP_AUTO, MI_SNAP_HELP,   /* Game > Snapshots */
    /* the Cheats menu: 400.. (cheats.h) */
};

/* Every option, once (menu_items.c): the menu bar and the in-game menu are
 * built from this list. A submenu runs from MK_SUB to its MK_END; MK_SHELLS
 * stands for the console colours (MI_SHELLC0 + i); MK_STOP ends the list. */
enum { MK_STOP, MK_SUB, MK_END, MK_ITEM, MK_SEP, MK_SHELLS };
enum { MF_WINDOWS = 1,                        /* opens a window of Windows' own (not in the in-game menu elsewhere yet) */
       MF_VALUE = 2 };                         /* in the in-game menu: a value changed with left / right (the volume) */
typedef struct { unsigned char kind; int id; const char* label; const char* key; int flags; } MenuItem;
extern const MenuItem g_menu_items[];
int menu_is_checked(int id);
int menu_is_enabled(int id);
unsigned menu_generation(void);               /* changes whenever a tick or a grey changes */
void menu_plain_label(const char* in, char* out, size_t n);   /* "&Game" -> "Game" */

/* shell_names: the console colours, in order (MI_SHELLC0 + i) */
void menu_init(SDL_Window* win, const char* const* shell_names, int n_shells);
void menu_show(int on);                       /* hidden in fullscreen */
/* Fullscreen: the menu bar shown in a strip of its own over the top of the
 * screen (on the window itself it made Windows shrink the picture). */
void menu_strip(int on);
int menu_strip_shown(void);                  /* fullscreen: the menu strip is showing */
/* After leaving fullscreen: make sure the window has its frame back (title
 * bar, borders: it could come back as a bare popup stuck in the corner). */
void window_fix_frame(SDL_Window* win);
/* Put a file on the clipboard, as Explorer's Copy does: Ctrl+V in a browser
 * (GitHub) or Discord attaches it. 1 if done (Windows). */
int clipboard_set_file(const char* path);
/* Windows' Open / Save As box. filter: "Saves (*.sav;*.dsv)|*.sav;*.dsv|All files|*.*".
 * 1 with the chosen path in out (UTF-8), 0 if cancelled or not on Windows. */
int file_dialog(SDL_Window* win, int save, const char* title, const char* filter, const char* default_name, char* out, size_t n);
/* the second window (two windows): a bar with only Fullscreen (MI_FULL2) */
void menu_init_second(SDL_Window* win);
void menu_show_second(int on);
void menu_check(int id, int on);
void menu_enable(int id, int on);
int menu_command(const SDL_Event* e);         /* the chosen item, or 0 */

/* Size of one pixel of the monitor the window is on, in millimetres, from
 * the monitor's own description of itself (EDID). 0 if unknown. */
float display_mm_per_pixel(SDL_Window* win);

/* A box where the player types a description (bug reports). Returns the text
 * (UTF-8, caller frees) or NULL if the box was closed without saving or isn't
 * available on this system. */
char* ask_text(SDL_Window* win, const char* title, const char* prompt);

/* A message with buttons sized to their words (Windows), and optionally a
 * check box (check = its text, *checked = its state in and out). Returns the
 * chosen button (0..n-1), `cancel` when closed, or -1 when not available here
 * (the caller then shows an SDL message box). */
int choice_box(SDL_Window* win, const char* title, const char* text, const char* const* buttons, int n, int def, int cancel,
               const char* check, int* checked);

/* The session window (Windows): while players gather, a window of its own
 * with the address to give out (and a Copy button), who has joined, and
 * Start / Cancel. Elsewhere the lobby on the DS screens does it all. */
typedef struct {
    int host;                     /* this PC hosts */
    int can_start;                /* host: friends are in */
    int failed;                   /* the session couldn't start: only Back */
    char heading[96];             /* "Give your friends this address:" / "Connected to:" */
    char address[128];
    char hint[1000];
    char players[4][96];
    int n_players;
    char status[300];
} SessionWindow;
int session_window_open(SDL_Window* win);          /* 1 if it is showing */
void session_window_update(const SessionWindow* w);
int session_window_action(void);

/* Game > Volume...: a slider (0-100) and Mute, changing *volume / *mute live (Windows). */
void volume_window_open(SDL_Window* win, int* volume, int* mute);
void volume_window_refresh(void);                   /* the values changed elsewhere (keys) */
/* Game > Controls...: the list of actions and their keys (controls.h). When the
 * player asks to change one, controls_window_request() reports it once
 * (what: 0 key, 1 second key, 2 controller button); the game then waits for
 * the key in its own window (controls_window_capture(1, prompt): the game's
 * window gets the keyboard, the dialog says what to press) and afterwards
 * calls controls_window_capture(0, NULL) and controls_window_refresh(). */
void controls_window_open(SDL_Window* win);
int controls_window_request(int* action, int* what);
void controls_window_capture(int on, const char* prompt);
void controls_window_refresh(void);
void session_window_close(void);
