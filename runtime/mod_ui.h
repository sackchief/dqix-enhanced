/* DQIX Enhanced mods: what the Linux cheat menu (mod_cheatmenu.c) needs from the game's window. The game's side of it
 * is mod_ui_sdl.h (included by frontend_sdl.c, it uses the in-game menu); the tests have a scripted one
 * (tests/test_cheatmenu.c). Function pointers, so the copies of the game for the other players (dqixcore.so, which has
 * no window) link without any of it. */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* who is really there (mod_cheats.c mod_roster): the party members and, in a battle, the enemies */
typedef struct { int inbattle; uint8_t party[4], enemy[6]; char name[4][12]; int enemy_hp[6]; int hp[4], mp[4], hpmax[4], mpmax[4], enemy_max_hp[6], enemy_max_mp[6]; } ModRoster;

/* the game's random generators (rngseed.c): the states now */
typedef struct { uint32_t s32; uint64_t s64; } ModSeed;
void mod_seed_info(ModSeed* s);

/* the grotto in use (rngseed.c mod_grotto_now): what the game worked out from the map's seed and rank byte */
typedef struct { int ok; uint16_t seed; uint8_t rankbyte; int rank, type, floors, mrank, boss, level; char name[40]; } ModGrotto;
int mod_grotto_now(ModGrotto* g);
const char* mod_grotto_kind(int type);       /* "Ice" */
const char* mod_grotto_boss(int boss);       /* "Elusid" */
char mod_rank_letter(int rank);              /* map or monster rank 1..12 -> K J I H G F E D C B A S, '?' else */

/* the Krak Pot (rngseed.c mod_alchemy_now): the Alchemiracle chance (in %) the game worked out for the last mix it was asked about while the pot is open */
typedef struct { int ok, chance; } ModAlchemy;
int mod_alchemy_now(ModAlchemy* a);
/* the party's treasure maps (rngseed.c mod_maps_now): the normal ones of the list in the bag (the legacy bosses' maps are left out). idx: the map's place in the list
 * (0 = the first), status 9 new / 0xA discovered / 0xC cleared (+0x20: the map being followed), fq: the byte the grotto's rank comes from, loc: where it lies */
typedef struct { int n, total; struct { int idx; uint8_t status, loc, fq; uint16_t seed; } m[99]; } ModMaps;
void mod_maps_now(ModMaps* mm);
int mod_rank_of(int rankbyte);               /* the rank byte of a map -> 1..12 (0: none) */
int mod_overlay_field(int which);            /* frontend_sdl.c: 1 the grotto overlay is on, 2 the alchemy overlay (Cheats menu, settings.ini) */
int mod_alchemy_pot_open(void);              /* frontend_sdl.c: the Krak Pot is open (not the recipe book or Stella's screen) */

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
} ModUi;

void mod_ui_tick(const ModUi* ui);
void mod_cheatwin_show(void);                /* the menu's entries: Cheats > All cheats and codes..., Battle cheats... */
void mod_battle_show(void);           /* once per frame of the window, also while the in-game menu is open */
