/* DQIX Enhanced mods: what the Linux cheat menu (mod_cheatmenu.c) needs from the game's window. The game's side of it
 * is mod_ui_sdl.h (included by frontend_sdl.c, it uses the in-game menu); the tests have a scripted one
 * (tests/test_cheatmenu.c). Function pointers, so the copies of the game for the other players (dqixcore.so, which has
 * no window) link without any of it. */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* who is really there (mod_cheats.c mod_roster): the party members and, in a battle, the enemies */
typedef struct { int inbattle; uint8_t party[4], enemy[6]; char name[4][12]; int enemy_hp[6]; int hp[4], mp[4], hpmax[4], mpmax[4], enemy_max_hp[6], enemy_max_mp[6]; } ModRoster;

typedef struct ModUi {
    void  (*menu_open)(void);                /* the in-game menu stays open under the cheat menu (the controller needs it) */
    void  (*list)(const char* title, const char* const* items, const char* const* rights, int n, int sel, const char* foot);
    int   (*list_result)(void);              /* -2 still open, -1 back, else the row */
    void  (*text)(const char* title, const char* prompt, const char* initial, int max);
    int   (*text_result)(char* out, size_t n);      /* -2 still typing, 0 cancelled, 1 done */
    void  (*dialog)(const char* title, const char* text, const char* const* buttons, int n, int def, int cancel);
    int   (*dialog_result)(void);            /* -1 still open, else the button */
    int   (*busy)(void);                     /* a message of the game's own is showing: wait for it */
    void  (*clip_set)(const char* text);
    char* (*clip_get)(void);                 /* malloc'ed, or NULL */
    void  (*restart)(void);                  /* save, then start the game again */
    void  (*quit)(void);                     /* save and end the game (a script starts it again) */
    void  (*menu_close)(void);               /* the in-game menu goes away (the trade's lists, opened from the game's own menu; NULL: the caller never needs it) */
} ModUi;

void mod_ui_tick(const ModUi* ui);
void mod_cheatwin_show(void);                /* the menu's entries: Cheats > All cheats and codes..., Battle cheats... */
void mod_battle_show(void);           /* once per frame of the window, also while the in-game menu is open */
