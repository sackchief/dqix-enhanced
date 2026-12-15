/* Cheats (cheats.c): the Cheats menu. From Duwang2's Cheats menu (#40), which
 * patched them into the exe; here they're part of the runtime. The USA
 * version only (the game's memory map is the USA one), and never while
 * playing together (every DS's memory must stay the same). */
#pragma once

/* its menu items (menu_items.c) */
enum {
    MI_CH_FIRST = 400,
    MI_CH_INF_HP = 400, MI_CH_INF_MP, MI_CH_MAXSTATS, MI_CH_HEAL, MI_CH_GOLD, MI_CH_BANK, MI_CH_MEDALS, MI_CH_ITEMS99,
    MI_CH_FS0 = 410,                          /* first strike: + 0 as usual, 1 the party, 2 the enemies */
    MI_CH_INFO = 413, MI_CH_COUP, MI_CH_TENSION, MI_CH_PERM_BUFFS, MI_CH_CRIT, MI_CH_COMBO, MI_CH_PKJ, MI_CH_GEM, MI_CH_NO_FLEE,
    MI_CH_ALLOFF, MI_CH_HELP,
    MI_CH_XP0 = 424,                          /* experience: + 0 as usual, 1 x2, 2 x3, 3 x4, 4 x8 */
    MI_CH_LAST = MI_CH_XP0 + 4,
    /* the lists of cheats and codes from DQIX-Enhanced-AR (mod_cheatmenu.c): both versions, and while playing together */
    MI_AR_ALL = 460, MI_AR_BATTLE, MI_AR_OVERLAY, MI_AR_GROTTO_OVL, MI_AR_ALCH_OVL,
};

void cheats_load(const char* path);          /* cheats.ini: the cheats chosen last time */
void cheats_block(int blocked);              /* playing together (or a replay): every cheat off for now */
int  cheats_available(void);                 /* the USA version, not blocked */
/* A Cheats menu item (MI_CH_*): 1 if it was one. *msg: what to say in the notice (or NULL). */
int  cheats_action(int id, const char** msg);
int  cheats_checked(int id);                 /* its tick */
/* Once a frame, between the game's frames: what to show in the notice (the
 * enemies' HP during battles, if chosen), or NULL. */
const char* cheats_frame(void);
