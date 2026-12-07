/* Enemy info (Mods > Enemy info in battles): a panel during battles with each
 * enemy's HP and MP, its weaknesses and resistances to the elements and to
 * status effects, while the battle's Examine message is open (or always, if
 * chosen). What it shows is learned: each element and status effect once it
 * has been tried on that monster (an attack, spell or skill of that element or
 * effect, which hit or was resisted; once is enough; a weapon's own extra
 * effects too, and an attack under an
 * Armamentalist's Fource counts for its element; Eye for Trouble teaches
 * more at random), per monster and kept for
 * all save files in enemy_info_learned.txt; the HP, MP, EXP and gold after 3
 * defeats (the Defeated Monster List's count); each of its
 * two drops once it has dropped it (or the game's own list knows it: obtained
 * before, dropped or stolen, or Eye for Trouble used on it), with its chance.
 * enemy_info.ini sets the defeats and how much Eye for Trouble teaches; reveal_all = 1 (a cheat, off by
 * default) shows everything at once, without trying, defeats or drops.
 * Nothing about the monsters is kept in this project: everything comes from
 * the player's ROM and the game's memory.
 *
 * The ROM (see dq9_rom_modding, docs/formats/monsters.md):
 *   data/prm/mon_btldata.nat: a word (bits 0-11 the number of monsters), then
 *     132 bytes a monster: +0 its ID (bits 0-11), +92 HP, MP, attack, defence,
 *     agility (halfwords), +108 22 resistances, each the percent of the damage
 *     or the effect it takes (100 as usual, 125 weak, 50 half, 0 immune):
 *     fire, ice, wind, blast, earth, dark, light, non-elemental (always 100,
 *     not shown), Dazzle, Snooze, Whack, Drain Magic, Fuddle, Fizzle, Stun, Poison, Paralysis, Blunt,
 *     Sap, Decelerate, Spooky Aura, Charm.
 *   data/prm/mon_data.gp2, mon_data_<lang>.nat: a word (the number), then 28
 *     bytes a monster: +0 the offset of its name in the texts that follow,
 *     +8 its ID, +10 bits 7-10 its family (0 Slime, 1 Beast, 2 Dragon, 3 Bug,
 *     4 Bird, 5 Plant, 6 Material, 7 Machine, 8 Zombie, 9 Demon, 10 Elemental,
 *     11 Humanoid, 12 Aquatic, 13 the bosses' ???), +16 its number in the
 *     Defeated Monster List.
 * The game's memory (the same in the USA and the European version):
 *   GameState 0x020F33D8: +8 the game objects (cheats.c); a monster in a
 *     battle: flags 0x80 and not 0x800, +2 its ID, +0x138 its current stats
 *     (HP, MP, max HP, max MP).
 *   GameState + 0x75F0: the Defeated Monster List, a word a monster in the
 *     list's order: bits 0-9 how often it was defeated.
 *   0x02184290 (overlay 0, the battle): the battle menu; +0x18c which menu
 *     is open (4 Fight/Examine/Flee/Misc., 6 a character's actions, 9 the
 *     spells, 16 the items; a target list also says 4), +0x1a8 its cursor
 *     (in menu 4: 1 Examine), +0x346 1 while a list (spells, items,
 *     targets) is open, +0x349 bit 0x40 while a battle message is open
 *     (Examine's among them). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "enemy_info.h"
#include "nds.h"
#include "romfs.h"
#include "text.h"
#include "cpu.h"

uint64_t overlays_loaded_mask(void);          /* dispatch.c: bit n = overlay n is in memory */

static int g_on = 1;
static int g_need_hp = 3, g_always;                                  /* enemy_info.ini: defeats for HP, MP, EXP and gold */
static int g_eye = 8;                                                /* enemy_info.ini: what Eye for Trouble teaches */
static int g_follow = 1;                                             /* enemy_info.ini: the background as see-through as the small screen */
static float g_opacity = 1.0f;                                       /* ...that (widescreen's small screen, O), 0.1-1 */
static int g_reveal_all;                                             /* the cheat: everything shown at once */
static char g_ini_path[1024];                                        /* enemy_info.ini (enemy_info_load) */
static char g_learned_path[1024] = "mods/enemy_info/enemy_info_learned.txt";   /* (enemy_info_load sets it from the ini's folder) */

void enemy_info_set(int on) { g_on = on; }
void enemy_info_opacity(float a) { g_opacity = a < 0.1f ? 0.1f : a > 1 ? 1 : a; }

static const char* const INI_TEXT =
    "# DQIX enemy info (Mods > Enemy info in battles): the panel with the enemies' HP, weaknesses and resistances.\n"
    "# Each element and status effect is learned by trying it on that monster once (hit or resisted), each drop\n"
    "# once it has dropped; per monster, for all save files (enemy_info_learned.txt).\n"
    "# How many times a monster must have been defeated before its HP, MP, EXP and gold show\n"
    "defeats_hp_mp = %d\n"
    "# How many of a monster's elements, status effects and drops not known yet Eye for Trouble teaches, at random\n"
    "# (when it works on that monster; 0: none)\n"
    "eye_for_trouble = %d\n"
    "# When it shows: examine (while the battle's Examine message is open) or always (the whole battle)\n"
    "show = %s\n"
    "# The panel's background as see-through as widescreen's small screen (O, or small_screen_opacity in\n"
    "# settings.ini: 100, 75, 50 or 25%%; the text stays as it is): 1 or 0 (0: always the same)\n"
    "follow_small_screen_opacity = %d\n"
    "# Cheat: show everything of every monster at once, without trying or defeats: 1 or 0\n"
    "# (what was learned stays; set it back to 0 and the panel shows only that again)\n"
    "reveal_all = %d\n"
    "# (this file's version, for updates of the defaults)\n"
    "version = 7\n";

static void learned_load(void);
static void learned_save(void);
static int g_tried_dirty;

void enemy_info_load(const char* path) {
    snprintf(g_ini_path, sizeof g_ini_path, "%s", path);
    {   /* enemy_info_learned.txt in the ini's folder */
        const char* sl = strrchr(path, '/'); const char* bs = strrchr(path, '\\'); if (bs > sl) sl = bs;
        int n = sl ? (int)(sl - path + 1) : 0;
        snprintf(g_learned_path, sizeof g_learned_path, "%.*senemy_info_learned.txt", n, path);
    }
    FILE* f = fopen(path, "r");
    if (!f) {                                                   /* not there yet: write it with the defaults */
        f = fopen(path, "w");
        if (f) { fprintf(f, INI_TEXT, g_need_hp, g_eye, g_always ? "always" : "examine", g_follow, g_reveal_all); fclose(f); }
        learned_load();
        return;
    }
    char line[256];
    int hp = g_need_hp;
    while (fgets(line, sizeof line, f)) {
        char key[64], val[64];
        if (line[0] == '#' || sscanf(line, " %63[a-z_] = %63s", key, val) != 2) continue;
        int v = atoi(val); if (v < 0) v = 0;
        if (!strcmp(key, "defeats_hp_mp")) hp = v;
        else if (!strcmp(key, "show")) g_always = !strcmp(val, "always");
        else if (!strcmp(key, "reveal_all")) g_reveal_all = v != 0;
        else if (!strcmp(key, "eye_for_trouble")) g_eye = v;
        else if (!strcmp(key, "follow_small_screen_opacity")) g_follow = v != 0;
    }
    fclose(f);
    g_need_hp = hp;
    learned_load();
}
int enemy_info_reveal_all(void) { return g_reveal_all; }
/* The cheat (Cheats > Enemy info: show everything), kept in enemy_info.ini as reveal_all. */
void enemy_info_set_reveal_all(int on) {
    g_reveal_all = on != 0;
    if (!g_ini_path[0]) return;
    FILE* f = fopen(g_ini_path, "w");
    if (f) { fprintf(f, INI_TEXT, g_need_hp, g_eye, g_always ? "always" : "examine", g_follow, g_reveal_all); fclose(f); }
}

/* ---------------------------------------------------------------- the game's memory */
static int valid(uint32_t a) { return (a >> 22) == (0x02000000u >> 22); }
static const uint8_t* ram(uint32_t a) { return g_main_ram + ((a - 0x02000000u) & (MAIN_RAM_SIZE - 1)); }
static uint32_t r32(uint32_t a) { const uint8_t* p = ram(a); return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t r16(uint32_t a) { const uint8_t* p = ram(a); return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
#define GAMESTATE 0x020F33D8u
#define N_OBJ 0xE9
#define DEFEATED (GAMESTATE + 0x75F0u)
#define BATTLE_MENU 0x02184290u

/* The battle's Examine message is open: the command cursor on Examine and a message shown. */
static int examining(void) {
    uint32_t m = r32(BATTLE_MENU);
    if (!valid(m)) return 0;
    return ram(m + 0x18C)[0] == 4 && ram(m + 0x1A8)[0] == 1 && (ram(m + 0x349)[0] & 0x40)
        && !ram(m + 0x346)[0];                                  /* (no list open: a target list is menu 4 too) */
}

/* ---------------------------------------------------------------- the ROM's monster data */
#define MAX_ID 1024
#define N_RES 22
typedef struct {
    char name[64]; uint8_t res[N_RES]; uint16_t list; uint8_t have, fam;   /* fam: 0-12, 13 the game's ??? */
    uint16_t drop[2]; uint8_t dcls[2]; char dname[2][48];               /* the two drops: item, chance class 0-7, name */
    uint32_t exp; uint16_t gold;                                        /* what defeating it earns */
} Mon;
static Mon* g_mon;
static int g_mon_lang = -1;

static uint32_t rd32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t rd16(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }

/* The game's own words (load_words): the status effects' names (by resistance byte), the families, HP and MP. */
static char g_st[N_RES][48], g_fam[13][48], g_hpw[16] = "?", g_mpw[16] = "?", g_expw[16] = "Exp.", g_goldw[8] = "G";

/* One of the game's text tables (str_*.nat, strstd_*.nat): a word (bits 0-11 the number of entries),
 * then (number, offset) word pairs, then the texts; entry `id` decoded into out ("" if not there). */
static void nat_text(const uint8_t* d, uint32_t len, uint32_t id, char* out, size_t cap) {
    out[0] = 0;
    if (!d || len < 4) return;
    uint32_t n = rd32(d) & 0xFFF, base = 4 + 8 * n;
    for (uint32_t i = 0; i < n && 12 + 8 * i <= len; i++) {
        if (rd32(d + 4 + 8 * i) != id) continue;
        uint32_t a = base + rd32(d + 8 + 8 * i);
        if (a < len && memchr(d + a, 0, len - a)) decode_name((const char*)d + a, out, cap);
        return;
    }
}

/* One of the game's string files (bm_*.bin: script ops, see dq9_rom_modding docs/formats/text.md): four words
 * (the number of ops, where the texts start, ...), then ops from +16; op 0x67 with 2 words is (number, offset of
 * its text from that start); entry `id` copied raw (a tag such as <G> kept), "" if not there. */
static void bin_text(const uint8_t* d, uint32_t len, uint32_t id, char* out, size_t cap) {
    out[0] = 0;
    if (!d || len < 16) return;
    uint32_t start = rd32(d + 4);
    for (uint32_t p = 16; p + 4 <= start && p + 4 <= len; ) {
        uint32_t op = rd16(d + p), n = d[p + 2], hdr = (3 + (n + 3) / 4 + 3) / 4 * 4;
        if (op == 0xFFFF) break;
        if (op == 0x67 && n == 2 && p + hdr + 8 <= len && rd32(d + p + hdr) == id) {
            int32_t off = (int32_t)rd32(d + p + hdr + 4);
            uint32_t a = start + (uint32_t)off;
            if (off >= 0 && a < len && memchr(d + a, 0, len - a)) snprintf(out, cap, "%s", (const char*)d + a);
            return;
        }
        p += hdr + 4 * n;
    }
}

/* The game's own words the panel uses, from the ROM in the game's language (code: en, fr, ...):
 *   the families: data/bin/menu/str_sml.gp2, str_sml_<lang>.nat, entries 0-12 (the Defeated
 *     Monster List's "Slime Family" ...; 13 is its ???);
 *   HP and MP: data/bin/strstd.gp2, strstd_<lang>.nat, entries 201 and 202;
 *   EXP: data/bin/menu/bm_tuyo.gp2, bm_tuyo_<lang>.bin, entry 15 ("Exp.", "Ep"...); gold: the coin
 *     after a price, data/bin/menu/bm_shop.gp2, bm_shop_<lang>.bin, entry 2 (the tag <G> or <O>: its letter);
 *   the status effects with a spell or skill of their own: that action's name, data/prm/actdt_a.gp2
 *     and actdt_b.gp2, actdt_<a|b>_<lang>.nat (0x3C bytes an action: +0 its name's offset in the
 *     texts after the records, +4 bits 0-11 its number). See dq9_rom_modding docs/formats/actions.md. */
static uint32_t g_chance[8];                   /* drop chance class -> "1 in N" (0: never), from overlay 23 */
const uint8_t* overlay_image(int id, uint32_t* base, uint32_t* size);   /* dispatch.c */

static void load_words(const char* code) {
    static const int ACTION[N_RES] = { [8] = 59, [9] = 53, [10] = 24, [11] = 469, [12] = 51, [13] = 58,
                                       [17] = 50, [18] = 43, [19] = 47, [20] = 155 };
    char file[40]; uint32_t glen, len;
    memset(g_st, 0, sizeof g_st); memset(g_fam, 0, sizeof g_fam);
    snprintf(g_hpw, sizeof g_hpw, "?"); snprintf(g_mpw, sizeof g_mpw, "?");
    const uint8_t* g = rom_file("data/bin/menu/str_sml.gp2", &glen);
    snprintf(file, sizeof file, "str_sml_%s.nat", code);
    uint8_t* d = g ? gpc_file(g, glen, file, &len) : NULL;
    for (int f = 0; d && f < 13; f++) nat_text(d, len, (uint32_t)f, g_fam[f], sizeof g_fam[f]);
    free(d);
    g = rom_file("data/bin/strstd.gp2", &glen);
    snprintf(file, sizeof file, "strstd_%s.nat", code);
    d = g ? gpc_file(g, glen, file, &len) : NULL;
    if (d) { nat_text(d, len, 201, g_hpw, sizeof g_hpw); nat_text(d, len, 202, g_mpw, sizeof g_mpw); }
    if (!g_hpw[0]) snprintf(g_hpw, sizeof g_hpw, "?");
    if (!g_mpw[0]) snprintf(g_mpw, sizeof g_mpw, "?");
    free(d);
    {   char raw[48];
        g = rom_file("data/bin/menu/bm_tuyo.gp2", &glen);
        snprintf(file, sizeof file, "bm_tuyo_%s.bin", code);
        d = g ? gpc_file(g, glen, file, &len) : NULL;
        bin_text(d, len, 15, raw, sizeof raw);
        if (raw[0] && !strchr(raw, '<')) decode_name(raw, g_expw, sizeof g_expw); else snprintf(g_expw, sizeof g_expw, "Exp.");
        free(d);
        g = rom_file("data/bin/menu/bm_shop.gp2", &glen);
        snprintf(file, sizeof file, "bm_shop_%s.bin", code);
        d = g ? gpc_file(g, glen, file, &len) : NULL;
        bin_text(d, len, 2, raw, sizeof raw);
        if (raw[0] == '<' && raw[1] > ' ' && raw[2] == '>') snprintf(g_goldw, sizeof g_goldw, "%c", raw[1]); else snprintf(g_goldw, sizeof g_goldw, "G");
        free(d);
    }
    /* the drops' item names: data/prm/itemname.gp2, itemname_<lang>.nat (16 bytes an item: +0 its
     * name's offset in the texts after the records, +12 its number) */
    g = rom_file("data/prm/itemname.gp2", &glen);
    snprintf(file, sizeof file, "itemname_%s.nat", code);
    d = g ? gpc_file(g, glen, file, &len) : NULL;
    for (int id = 0; id < MAX_ID; id++) g_mon[id].dname[0][0] = g_mon[id].dname[1][0] = 0;
    if (d && len >= 4) {
        uint32_t n = rd32(d) & 0xFFF, base = 4 + 16 * n;
        for (uint32_t i = 0; i < n && 4 + 16 * (i + 1) <= len; i++) {
            uint32_t item = rd32(d + 4 + 16 * i + 12), a = base + rd32(d + 4 + 16 * i);
            if (!item || a >= len || !memchr(d + a, 0, len - a)) continue;
            for (int id = 0; id < MAX_ID; id++)
                for (int k = 0; k < 2; k++)
                    if (g_mon[id].have && g_mon[id].drop[k] == item && !g_mon[id].dname[k][0])
                        decode_name((const char*)d + a, g_mon[id].dname[k], sizeof g_mon[id].dname[k]);
        }
    }
    free(d);
    /* the chance classes: the battle code's table at 021fd888 in overlay 23 (its drop code), as
     * in this ROM (DQ9 mod v4 changes it): 1 in N per class, 0 never */
    {
        uint32_t ob, os; const uint8_t* ov = overlay_image(23, &ob, &os);
        for (int c = 0; c < 8; c++)
            g_chance[c] = ov && 0x021FD888u >= ob && 0x021FD888u + 32 <= ob + os ? rd32(ov + (0x021FD888u - ob) + 4 * c) : 0;
    }
    for (int part = 0; part < 2; part++) {
        char gp[32]; snprintf(gp, sizeof gp, "data/prm/actdt_%c.gp2", 'a' + part);
        g = rom_file(gp, &glen);
        snprintf(file, sizeof file, "actdt_%c_%s.nat", 'a' + part, code);
        d = g ? gpc_file(g, glen, file, &len) : NULL;
        if (!d || len < 4) { free(d); continue; }
        uint32_t n = rd32(d) & 0xFFF, base = 4 + 0x3C * n;
        for (uint32_t i = 0; i < n && 4 + 0x3C * (i + 1) <= len; i++) {
            const uint8_t* r = d + 4 + 0x3C * i;
            int num = (int)(rd32(r + 4) & 0xFFF);
            for (int e = 8; e < N_RES; e++) {
                if (ACTION[e] != num || g_st[e][0]) continue;
                uint32_t a = base + rd32(r);
                if (a < len && memchr(d + a, 0, len - a)) decode_name((const char*)d + a, g_st[e], sizeof g_st[e]);
            }
        }
        free(d);
    }
}

static void load(int language) {
    static const char* const CODE[] = { "en", "en", "fr", "de", "it", "es" };
    if (language < 1 || language > 5) language = 1;
    if (g_rom_size >= 16 && g_rom[15] == 'E' && (language == 3 || language == 4)) language = 1;   /* the USA game: English, French, Spanish */
    if (g_mon && g_mon_lang == language) return;
    if (!g_mon) g_mon = calloc(MAX_ID, sizeof(Mon));
    if (!g_mon) return;
    memset(g_mon, 0, MAX_ID * sizeof(Mon));
    g_mon_lang = language;
    uint32_t blen;
    const uint8_t* b = rom_file("data/prm/mon_btldata.nat", &blen);
    if (b && blen >= 4) {
        uint32_t n = rd32(b) & 0xFFF;
        for (uint32_t i = 0; i < n && 4 + 132 * (i + 1) <= blen; i++) {
            const uint8_t* r = b + 4 + 132 * i;
            uint32_t id = rd16(r) & 0xFFF;
            if (id && id < MAX_ID && !g_mon[id].have) {
                memcpy(g_mon[id].res, r + 108, N_RES); g_mon[id].have = 1;
                g_mon[id].drop[0] = (uint16_t)rd16(r + 4); g_mon[id].drop[1] = (uint16_t)rd16(r + 6);   /* +4, +6: the drops */
                g_mon[id].dcls[0] = r[2] & 7; g_mon[id].dcls[1] = r[3] & 7;                           /* +2, +3: their chance classes */
                g_mon[id].exp = rd32(r + 8); g_mon[id].gold = (uint16_t)rd16(r + 12);                   /* +8 EXP, +12 gold */
            }
        }
    }
    uint32_t glen, len;
    const uint8_t* g = rom_file("data/prm/mon_data.gp2", &glen);
    char file[32]; snprintf(file, sizeof file, "mon_data_%s.nat", CODE[language]);
    uint8_t* d = g ? gpc_file(g, glen, file, &len) : NULL;
    if (!d && g) d = gpc_file(g, glen, "mon_data_en.nat", &len);
    if (d && len >= 4) {
        uint32_t n = rd32(d) & 0xFFF, pool = 4 + 28 * n;
        for (uint32_t i = 0; i < n && pool <= len; i++) {
            const uint8_t* r = d + 4 + 28 * i;
            uint32_t id = rd16(r + 8) & 0xFFF, a = rd32(r);
            if (!id || id >= MAX_ID || g_mon[id].name[0]) continue;
            g_mon[id].list = (uint16_t)rd16(r + 16);
            g_mon[id].fam = (uint8_t)((rd16(r + 10) >> 7) & 0xF);
            if (pool + a < len && memchr(d + pool + a, 0, len - pool - a)) decode_name((const char*)d + pool + a, g_mon[id].name, sizeof g_mon[id].name);
        }
    }
    free(d);
    load_words(CODE[language]);
}


/* ---------------------------------------------------------------- the panel's words, in the game's language */
/* The elements', status effects' and HP/MP words are the game's own (its battle lines, descriptions
 * and the spells' names, see dq9_rom_modding data/battle_terms.csv); Stun has no spell of its own,
 * so its words are a choice; the rest of the panel's lines are this project's. */
typedef struct {
    const char* cell[7];                        /* the elements (short): plain words, the game has no names for them */
    const char* plain[4];                       /* Stun, Poison, Paralysis, Charm: plain words (no spell of their own) */
    const char *dmg_head, *st_head;             /* in each card: above the elements (x damage), above the status effects (x chance) */
    const char *immune, *imm, *none;
    const char* count;                          /* the defeats, in each monster's top right corner */
    const char *untried, *hp_need;              /* the status effects not tried yet; HP, MP, EXP and gold still to learn (after them) */
    const char* unknown_family;                 /* the family the game calls ??? (every boss) */
    const char *drops, *pct; int dec_comma;     /* the drops' label; the percent sign as written; 8,3 or 8.3 */
} Words;
static const Words W_EN = {
    { "Fire", "Ice", "Wind", "Blast", "Earth", "Dark", "Light" },
    { "Stun", "Poison", "Paralysis", "Charm" },
    "Element damage: \xc3\x97" "1 as usual, \xc3\x97" "0.5 half, \xc3\x97" "2 double, \xc3\x97" "0 none",
    "Status effects: \xc3\x97 the spell's or skill's own chance (\xc3\x97" "0 immune)",
    "immune", "imm.",
    "Status effects: no resistance",
    "defeated %d",
    "Not tried yet: %s", "(defeated %d of %d times)",
    "Unknown",
    "Drops:", "%", 0,
};
static const Words W_DE = {
    { "Feuer", "Eis", "Wind", "Explos.", "Erde", "Dunkel", "Licht" },
    { "Bet\xc3\xa4ubung", "Gift", "L\xc3\xa4hmung", "Charme" },
    "Elementschaden: \xc3\x97" "1 normal, \xc3\x97" "0.5 halb, \xc3\x97" "2 doppelt, \xc3\x97" "0 keiner",
    "Statuseffekte: \xc3\x97 die Chance des Zaubers/der F\xc3\xa4higkeit (\xc3\x97" "0 immun)",
    "immun", "imm.",
    "Statuseffekte: kein Widerstand",
    "%d\xc3\x97 besiegt",
    "Noch nicht ausprobiert: %s", "(%d von %d Mal besiegt)",
    "Unbekannt",
    "Beute:", "%", 1,
};
static const Words W_FR = {
    { "Feu", "Glace", "Vent", "Explos.", "Terre", "T\xc3\xa9n\xc3\xa8" "b.", "Lumi\xc3\xa8re" },
    { "\xc3\x89tourdissement", "Poison", "Paralysie", "Charme" },
    "D\xc3\xa9g\xc3\xa2ts par \xc3\xa9l\xc3\xa9ment : \xc3\x97" "1 normal, \xc3\x97" "0.5 moiti\xc3\xa9, \xc3\x97" "2 double, \xc3\x97" "0 aucun",
    "Alt\xc3\xa9rations : \xc3\x97 la chance du sort ou de la technique (\xc3\x97" "0 immunis\xc3\xa9)",
    "immunis\xc3\xa9", "imm.",
    "Alt\xc3\xa9rations : aucune r\xc3\xa9sistance",
    "vaincu %d fois",
    "Pas encore essay\xc3\xa9" "s : %s", "(vaincu %d fois sur %d)",
    "Inconnu",
    "Butin :", "\xc2\xa0%", 1,
};
static const Words W_ES = {
    { "Fuego", "Hielo", "Viento", "Explos.", "Tierra", "Oscur.", "Luz" },
    { "Aturdimiento", "Veneno", "Par\xc3\xa1lisis", "Encanto" },
    "Da\xc3\xb1o por elemento: \xc3\x97" "1 normal, \xc3\x97" "0.5 la mitad, \xc3\x97" "2 el doble, \xc3\x97" "0 ninguno",
    "Estados: \xc3\x97 la probabilidad del hechizo o habilidad (\xc3\x97" "0 inmune)",
    "inmune", "inm.",
    "Estados: sin resistencia",
    "derrotado %d veces",
    "A\xc3\xban sin probar: %s", "(derrotado %d de %d veces)",
    "Desconocido",
    "Bot\xc3\xadn:", "%", 1,
};
static const Words W_IT = {
    { "Fuoco", "Ghiaccio", "Vento", "Esplos.", "Terra", "Oscur.", "Luce" },
    { "Stordimento", "Veleno", "Paralisi", "Charme" },
    "Danni per elemento: \xc3\x97" "1 normale, \xc3\x97" "0.5 met\xc3\xa0, \xc3\x97" "2 doppio, \xc3\x97" "0 nessuno",
    "Stati: \xc3\x97 la probabilit\xc3\xa0 della magia o abilit\xc3\xa0 (\xc3\x97" "0 immune)",
    "immune", "imm.",
    "Stati: nessuna resistenza",
    "sconfitto %d volte",
    "Non ancora provati: %s", "(sconfitto %d volte su %d)",
    "Sconosciuto",
    "Bottino:", "%", 1,
};
/* g_mon_lang: 1 English, 2 French, 3 German, 4 Italian, 5 Spanish (the game's own numbers) */
static const Words* words(void) {
    switch (g_mon_lang) { case 2: return &W_FR; case 3: return &W_DE; case 4: return &W_IT; case 5: return &W_ES; default: return &W_EN; }
}

/* ---------------------------------------------------------------- the battle */
/* The 22 resistances' names in the game's language: the elements and the four status effects with
 * no spell of their own in plain words (words()), the others the names of the game's own spells and
 * skills for them, read from the ROM (load()); byte 7 (non-elemental, always 100) has none. */
static const char* res_name(int e) {
    const Words* L = words();
    if (e < 0 || e >= N_RES || e == 7) return NULL;
    if (e < 7) return L->cell[e];
    switch (e) { case 14: return L->plain[0]; case 15: return L->plain[1]; case 16: return L->plain[2]; case 21: return L->plain[3]; }
    return g_st[e][0] ? g_st[e] : "?";
}
#define RES_NAME(e) res_name(e)

typedef struct { int id, n, hp[8], maxhp[8], mp, maxmp; } Group;

static int collect(Group* gr, int max) {
    int ng = 0;
    for (int i = 4; i < N_OBJ; i++) {
        uint32_t o = r32(GAMESTATE + 8 + 4 * i);
        if (!valid(o)) continue;
        uint32_t fl = r16(o);
        if (!(fl & 0x80) || (fl & 0x800)) continue;            /* in the battle, not the party */
        uint32_t c = r32(o + 0x138);
        if (!valid(c) || !r16(c)) continue;                     /* defeated */
        int id = (int)(r16(o + 2) & 0xFFF), k;
        for (k = 0; k < ng && gr[k].id != id; k++) {}
        if (k == ng) { if (ng == max) continue; memset(&gr[ng], 0, sizeof gr[ng]); gr[ng].id = id; ng++; }
        if (gr[k].n < 8) { gr[k].hp[gr[k].n] = (int)r16(c); gr[k].maxhp[gr[k].n] = (int)r16(c + 4); gr[k].n++; }
        gr[k].mp = (int)r16(c + 2); gr[k].maxmp = (int)r16(c + 6);
    }
    return ng;
}

/* The names of the kinds of monster in the battle now (the ROM's, in the game's language, as the battle's lines
 * write them); for the battle log's colours. How many, at most max. */
int enemy_info_battle_names(char (*out)[64], int max) {
    if (!g_rom || !(overlays_loaded_mask() & 1) || !valid(r32(GAMESTATE + 8))) return 0;
    load(g_fw_language);
    if (!g_mon) return 0;
    Group gr[8]; int ng = collect(gr, 8), n = 0;
    for (int k = 0; k < ng && n < max; k++)
        if (gr[k].id > 0 && gr[k].id < MAX_ID && g_mon[gr[k].id].have && g_mon[gr[k].id].name[0]) snprintf(out[n++], 64, "%s", g_mon[gr[k].id].name);
    return n;
}

/* The monster's word in the Defeated Monster List (0 if it has none): bits 0-9 how often it was defeated,
 * bit 10 Eye for Trouble was used on it (the list then shows both drops), bits 11-17 / 18-24 how often its
 * first / second drop was obtained (dropped or stolen; up to 99). See dq9_rom_modding docs/formats/monsters.md. */
static uint32_t list_word(int id) {
    if (!g_mon || id <= 0 || id >= MAX_ID || !g_mon[id].list) return 0;
    return r32(DEFEATED + 4u * (g_mon[id].list - 1u));
}
static int defeats(int id) { return (int)(list_word(id) & 0x3FF); }
/* A drop (0 / 1) the game's own list knows: obtained at least once, or Eye for Trouble used. */
static int list_knows_drop(int id, int k) { uint32_t w = list_word(id); return (w & 0x400) || ((w >> (11 + 7 * k)) & 0x7F); }

/* One kind (0 weak, 1 resists, 2 immune) over a range of resistances, grouped by how much:
 * "Weak +50%: Blast" or "Resists 50%: Dazzle, Snooze · 25%: Fuddle, Fizzle"; "" if none. */
/* ---------------------------------------------------------------- learning by trying */
/* How often each resistance was tried on each monster, for all save files: enemy_info_learned.txt,
 * a line "<monster ID> <type> <count>" each (type 1-22: the resistance byte + 1, as the game counts). */
#define N_TYPE (N_RES + 1)
#define DROP_SLOT N_TYPE                       /* + 0 / 1: the first / second drop seen */
#define N_SLOT (N_TYPE + 2)
static uint8_t (*g_tried)[N_SLOT];                /* 1: known (tried once, or dropped once) */

/* enemy_info_learned.txt: a line a monster, "<monster ID>: <what is known>", e.g. "52: 4 8 16 24   # sluggernaut"
 * (the name after # only for reading; it is ignored). The numbers: 1-7 the elements (fire, ice, wind, blast,
 * earth, dark, light), 8 non-elemental (never shown), 9-22 the status effects (the resistance byte + 1),
 * 23 / 24 the monster's first / second drop. */
static void learned_load(void) {
    if (!g_tried) g_tried = calloc(MAX_ID, sizeof *g_tried);
    if (!g_tried) return;
    FILE* f = fopen(g_learned_path, "r");
    if (!f) return;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        char* h = strchr(line, '#'); if (h) *h = 0;              /* (a comment: the monster's name) */
        char* colon = strchr(line, ':');
        if (!colon) continue;
        int id = atoi(line);
        if (id <= 0 || id >= MAX_ID) continue;
        for (char* p = colon + 1; *p; ) {
            char* e; long t = strtol(p, &e, 10);
            if (e == p) { p++; continue; }
            if (t > 0 && t < N_SLOT) g_tried[id][t] = 1;
            p = e;
        }
    }
    fclose(f);
}

static void learned_save(void) {
    if (!g_tried || !g_tried_dirty) return;
    char tmp[1040]; snprintf(tmp, sizeof tmp, "%s.tmp", g_learned_path);
    FILE* f = fopen(tmp, "w");
    if (!f) return;
    fprintf(f, "# DQIX enemy info: what is known of each monster (all save files); the name after # is only a reminder.\n"
               "# <monster ID>: 1 fire, 2 ice, 3 wind, 4 blast, 5 earth, 6 dark, 7 light (8 non-elemental, not shown),\n"
               "#   9 Dazzle, 10 Snooze, 11 Whack, 12 Drain Magic, 13 Fuddle, 14 Fizzle, 15 Stun, 16 Poison, 17 Paralysis,\n"
               "#   18 Blunt, 19 Sap, 20 Decelerate, 21 Spooky Aura, 22 Charm, 23 its first drop, 24 its second drop\n");
    for (int id = 1; id < MAX_ID; id++) {
        int any = 0;
        for (int t = 1; t < N_SLOT; t++) {
            if (!g_tried[id][t]) continue;
            fprintf(f, any ? " %d" : "%d: %d", any ? t : id, t);
            if (!any) any = 1;
        }
        if (any) {
            if (g_mon && g_mon[id].have && g_mon[id].name[0]) fprintf(f, "   # %s", g_mon[id].name);
            fprintf(f, "\n");
        }
    }
    if (fclose(f) != 0) { remove(tmp); return; }
    remove(g_learned_path);                                     /* (Windows' rename doesn't replace) */
    if (rename(tmp, g_learned_path) == 0) g_tried_dirty = 0;
}

static int tried(int id, int type) { return g_tried && id > 0 && id < MAX_ID && type > 0 && type < N_SLOT ? g_tried[id][type] : 0; }
static void learn(int id, int type) {
    if (!g_tried) { learned_load(); if (!g_tried) return; }
    if (id > 0 && id < MAX_ID && type > 0 && type < N_SLOT && !g_tried[id][type]) { g_tried[id][type] = 1; g_tried_dirty = 1; }
}
/* The drops the game's own Defeated Monster List knows (obtained before, or Eye for Trouble): learned too,
 * so they are kept for the other save files as well. */
static void sync_list(const Group* gr, int ng) {
    for (int k = 0; k < ng; k++)
        for (int j = 0; j < 2; j++)
            if (list_knows_drop(gr[k].id, j) && !tried(gr[k].id, DROP_SLOT + j)) learn(gr[k].id, DROP_SLOT + j);
}


/* func_ov000_02156b38(battle, r1 combatant, r2 type): every resistance check of the battle code.
 * Counted when the combatant is a monster (flags 0x80, not 0x800: the party has 0x800) and the
 * check comes from carrying out an action: the damage code func_ov024_021e6a90 or the status
 * effects' func_ov000_02156648 (other callers may only weigh up a choice). The game's own
 * answer is left as it is. */
void wrap_res_factor_orig(Cpu* c);
void wrap_res_factor(Cpu* c) {
    static int log = -1;
    if (log < 0) log = getenv("DQIX_ENEMYINFO") != NULL;
    uint32_t idx = c->r[1], type = c->r[2], lr = c->r[14];
    wrap_res_factor_orig(c);
    if (idx >= N_OBJ || type < 1 || type >= N_TYPE) return;
    uint32_t o = r32(GAMESTATE + 8 + 4 * idx);
    if (!valid(o)) return;
    uint32_t fl = r16(o);
    int id = (int)(r16(o + 2) & 0xFFF);
    int acting = (lr >= 0x021e6a90u && lr < 0x021e7ba8u) || (lr >= 0x02156648u && lr < 0x02156af0u);
    if (log) fprintf(stderr, "resfactor f%llu idx %u type %u id %d flags %04x lr %08x%s\n", (unsigned long long)g_frame, idx, type, id, fl, lr, acting ? "" : " (not counted)");
    if (!(fl & 0x80) || (fl & 0x800) || !acting || !id || id >= MAX_ID) return;
    if (!g_tried) { learned_load(); if (!g_tried) return; }   /* (the file read first, never lost) */
    if (!g_tried[id][type]) { g_tried[id][type] = 1; g_tried_dirty = 1; }
}

/* The extra status effects' handlers (wrap.txt, overlay 24): (battle, r1 attacker, r2 target, r3 action);
 * each reads its own resistance byte of the target. A call on a monster counts as a try. */
static void tried_effect(Cpu* c, int type) {
    uint32_t idx = c->r[2];
    if (idx >= N_OBJ) return;
    uint32_t o = r32(GAMESTATE + 8 + 4 * idx);
    if (!valid(o)) return;
    uint32_t fl = r16(o);
    int id = (int)(r16(o + 2) & 0xFFF);
    static int log = -1; if (log < 0) log = getenv("DQIX_ENEMYINFO") != NULL;
    if (log) fprintf(stderr, "reseffect f%llu idx %u type %d id %d flags %04x attacker %u\n", (unsigned long long)g_frame, idx, type, id, fl, c->r[1]);
    if (!(fl & 0x80) || (fl & 0x800) || !id || id >= MAX_ID) return;
    if (!g_tried) { learned_load(); if (!g_tried) return; }   /* (the file read first, never lost) */
    if (!g_tried[id][type]) { g_tried[id][type] = 1; g_tried_dirty = 1; }
}
#define EFFECT(name, type) \
    void wrap_res_##name##_orig(Cpu* c); \
    void wrap_res_##name(Cpu* c) { tried_effect(c, type); wrap_res_##name##_orig(c); }
EFFECT(stun, 15)   /* func_ov024_021e2bd0 */
EFFECT(blunt, 18)   /* func_ov024_021e2ebc */
EFFECT(poison, 16)   /* func_ov024_021e303c */
EFFECT(snooze, 10)   /* func_ov024_021e33a4 */
EFFECT(sap, 19)   /* func_ov024_021e3594 */
EFFECT(fuddle, 13)   /* func_ov024_021e386c */
EFFECT(paralysis, 17)   /* func_ov024_021e3a34 */
EFFECT(spooky, 21)   /* func_ov024_021e3d88 */
EFFECT(dazzle, 9)   /* func_ov024_021e43e0 */
EFFECT(whack, 11)   /* func_ov024_021e4604 */
EFFECT(whack2, 11)   /* func_ov024_021e05fc */

/* A monster's ID from its combatant number (r1/r2 of the battle's functions), 0 if not a monster. */
static int monster_id(uint32_t idx) {
    if (idx >= N_OBJ) return 0;
    uint32_t o = r32(GAMESTATE + 8 + 4 * idx);
    if (!valid(o)) return 0;
    uint32_t fl = r16(o);
    int id = (int)(r16(o + 2) & 0xFFF);
    return (fl & 0x80) && !(fl & 0x800) && id > 0 && id < MAX_ID ? id : 0;
}

/* func_ov024_021e4c04 (wrap.txt, "weapon"): a weapon's own extra effects after a hit, (battle, r1 attacker,
 * r2 target, r3 the action's record), for the party (0-3) and an action whose +0x10 has bit 0x80000 (a
 * normal attack). Each effect the attacker's weapon has (its character data, [object + 0x150]: a weapon
 * equipped, +0x2ac above 0; the effects as bits of +0x2f4 and +0x2f8, the checks func_02085654 ...
 * func_020857fc) reads the target's resistance byte itself and rolls: a knife that "paralyses part of the
 * time" never reaches res_factor or the effect handlers. Counts as trying each of them on the target.
 * See dq9_rom_modding docs/formats/monsters.md. */
void wrap_weapon_orig(Cpu* c);
void wrap_weapon(Cpu* c) {
    uint32_t att = c->r[1], act = c->r[3];
    int id = monster_id(c->r[2]);
    if (id && att <= 3 && valid(act) && valid(act + 0x10) && (r32(act + 0x10) & 0x80000)) {
        uint32_t o = r32(GAMESTATE + 8 + 4 * att), ch = valid(o) ? r32(o + 0x150) : 0;
        if (ch && valid(ch + 0x2fc) && (int16_t)r16(ch + 0x2ac) > 0) {
            static const struct { uint16_t off; uint8_t bit, type; } FX[] = {
                { 0x2f4, 26, 9 }, { 0x2f4, 27, 10 }, { 0x2f4, 28, 11 }, { 0x2f4, 29, 13 }, { 0x2f4, 30, 14 },
                { 0x2f4, 31, 15 }, { 0x2f8, 0, 16 }, { 0x2f8, 1, 17 }, { 0x2f8, 2, 18 }, { 0x2f8, 3, 19 } };
            static int log = -1; if (log < 0) log = getenv("DQIX_ENEMYINFO") != NULL;
            for (size_t k = 0; k < sizeof FX / sizeof FX[0]; k++)
                if ((r32(ch + FX[k].off) >> FX[k].bit) & 1) {
                    if (log) fprintf(stderr, "weaponfx f%llu attacker %u target id %d type %d\n", (unsigned long long)g_frame, att, id, FX[k].type);
                    learn(id, FX[k].type);
                }
        }
    }
    wrap_weapon_orig(c);
}

/* func_ov024_021e6a90, the damage code (hooked in cheats.c, wrap_damage, which calls this first): (battle,
 * r1 attacker, r2 target, r3 the action's record).
 * An attacker under an Armamentalist's Fource gives a non-elemental action (element 8, not actions 505 and
 * 517) an element: the damage code reads the target's resistance bytes itself, not through res_factor
 * (ov024 021e6fcc-021e71a8): Fire Fource fire, Frost Fource ice, Gale Fource wind and blast (the stronger),
 * Funereal Fource earth and dark (the stronger), Life Fource light. The Fource: the attacker's stats
 * ([object + 0x138]) +0x18 bit 0x80, its kind (1-5) in bits 9-11 of the halfword +0x22. Counts as trying
 * those elements on the target. See dq9_rom_modding docs/code/battle.md. */
void enemy_info_damage(const Cpu* c) {
    uint32_t att = c->r[1], act = c->r[3];
    int id = monster_id(c->r[2]);
    if (id && att < N_OBJ && valid(act) && valid(act + 8)) {
        uint32_t o = r32(GAMESTATE + 8 + 4 * att), st = valid(o) ? r32(o + 0x138) : 0;
        uint32_t num = r32(act + 4) & 0xFFF;
        if (st && valid(st + 0x22) && ((r32(act + 8) >> 22) & 0x1F) == 8 && num != 505 && num != 517
            && (r32(st + 0x18) & 0x80)) {
            static const int TYPES[6][2] = { { 0, 0 }, { 1, 0 }, { 2, 0 }, { 3, 4 }, { 5, 6 }, { 7, 0 } };
            int kind = (int)((r16(st + 0x22) >> 9) & 7);
            static int log = -1; if (log < 0) log = getenv("DQIX_ENEMYINFO") != NULL;
            if (log) fprintf(stderr, "fource f%llu attacker %u kind %d target id %d action %u\n", (unsigned long long)g_frame, att, kind, id, num);
            if (kind >= 1 && kind <= 5) for (int k = 0; k < 2; k++) if (TYPES[kind][k]) learn(id, TYPES[kind][k]);
        }
    }
}

/* func_ov024_021dfe9c (wrap.txt), Eye for Trouble (effect handler 45): (battle, r1 the user, r2 the target).
 * It returns 0 if it did nothing. When it works the panel learns more about that monster: eye_for_trouble
 * (enemy_info.ini, default 8) of what isn't known yet, chosen at random: its 7 elements, 14 status effects
 * and the drops it has (that can drop: as the panel shows them), up to 23. (The game itself also marks the
 * monster for its Defeated Monster List, which then knows both drops too, see list_word.) */
void wrap_eye_orig(Cpu* c);
void wrap_eye(Cpu* c) {
    int id = monster_id(c->r[2]);
    wrap_eye_orig(c);
    if (!id || !c->r[0] || g_reveal_all || g_eye <= 0) return;
    int pool[N_RES + 2], n = 0;
    for (int e = 0; e < N_RES; e++) if (RES_NAME(e) && e != 7 && !tried(id, e + 1)) pool[n++] = e + 1;
    for (int k = 0; k < 2; k++) {                               /* the drops (as the panel lists them) */
        const Mon* mo = g_mon && id < MAX_ID && g_mon[id].have ? &g_mon[id] : NULL;
        if (!mo || !mo->drop[k] || (g_chance[0] && g_chance[mo->dcls[k]] == 0)) continue;
        if (!tried(id, DROP_SLOT + k)) pool[n++] = DROP_SLOT + k;
    }
    static int log = -1; if (log < 0) log = getenv("DQIX_ENEMYINFO") != NULL;
    if (log) fprintf(stderr, "eye f%llu target id %d unknown %d teaches %d\n", (unsigned long long)g_frame, id, n, g_eye < n ? g_eye : n);
    uint32_t r = (uint32_t)(g_frame * 2654435761u) ^ (uint32_t)rand();
    for (int k = 0; k < g_eye && n > 0; k++) {                  /* g_eye of them, each picked from what is left */
        r = r * 1103515245u + 12345u;
        int p = (int)((r >> 8) % (uint32_t)n);
        learn(id, pool[p]);
        if (log) fprintf(stderr, "eye learned type %d\n", pool[p]);
        pool[p] = pool[--n];
    }
}

/* func_ov023_021f454c (wrap.txt): works out the battle's drops when it is won. Its object (r0) keeps
 * what it chose at +0x58D0, 6 bytes a drop (+0 the item, +2 bits 0-14 the monster, +4 which of the
 * monster's drops: 1 its first, 2 its second, 0 something else), the count at +0x5900. The hook only
 * notes the object; enemy_info_frame() reads the list two frames later (DQ9 mod v4 jumps out of this
 * function into its own code and back into its middle, and then it doesn't return through the hook;
 * the list stays until the chest is opened). A monster's drop counts as seen. */
static uint32_t g_drop_obj; static uint64_t g_drop_frame;
void wrap_drops_orig(Cpu* c);
void wrap_drops(Cpu* c) {
    g_drop_obj = c->r[0]; g_drop_frame = g_frame;
    wrap_drops_orig(c);
}

void enemy_info_frame(void) {
    if (!g_drop_obj || g_frame < g_drop_frame + 2) return;
    uint32_t obj = g_drop_obj; g_drop_obj = 0;
    if (!valid(obj) || !valid(obj + 0x5900)) return;
    int n = ram(obj + 0x5900)[0];
    static int log = -1; if (log < 0) log = getenv("DQIX_ENEMYINFO") != NULL;
    if (log) fprintf(stderr, "drops f%llu %d\n", (unsigned long long)g_frame, n);
    for (int i = 0; i < n && i < 8; i++) {
        uint32_t e = obj + 0x58D0 + 6 * (uint32_t)i;
        int item = (int)r16(e), id = (int)(r16(e + 2) & 0xFFF), which = ram(e + 4)[0];
        if (log) fprintf(stderr, "drop f%llu item %d monster %d which %d\n", (unsigned long long)g_frame, item, id, which);
        if (which < 1 || which > 2 || id <= 0 || id >= MAX_ID) continue;
        if (g_mon && g_mon[id].have && g_mon[id].drop[which - 1] != item) continue;   /* (not that monster's own drop) */
        if (!g_tried) { learned_load(); if (!g_tried) return; }   /* (the file read first, never lost) */
        int t = DROP_SLOT + which - 1;
        if (!g_tried[id][t]) { g_tried[id][t] = 1; g_tried_dirty = 1; }
    }
}

static void res_line(char* out, size_t cap, const char* label, const uint8_t* res, int from, int to, int kind) {
    size_t o = 0; int groups = 0, done[N_RES] = { 0 };
    out[0] = 0;
    for (;;) {
        int best = -1;                                          /* the strongest value not listed yet */
        for (int k = from; k <= to; k++) {
            if (!RES_NAME(k) || done[k]) continue;
            int v = res[k];
            int fits = kind == 0 ? v > 100 : kind == 1 ? (v < 100 && v > 0) : v == 0;
            if (!fits) { done[k] = 1; continue; }
            if (best < 0 || (kind == 0 ? v > res[best] : v < res[best])) best = k;
        }
        if (best < 0) break;
        int v = res[best], w;
        if (kind == 0) w = snprintf(out + o, cap - o, "%s+%d%%: ", groups ? "  \xc2\xb7  " : label, v - 100);
        else if (kind == 1) w = snprintf(out + o, cap - o, "%s%d%%: ", groups ? "  \xc2\xb7  " : label, 100 - v);
        else w = snprintf(out + o, cap - o, "%s", label);
        if (w < 0 || (size_t)w >= cap - o) break;
        o += (size_t)w;
        int first = 1;
        for (int k = from; k <= to; k++) {
            if (!RES_NAME(k) || done[k] || res[k] != v) continue;
            done[k] = 1;
            w = snprintf(out + o, cap - o, "%s%s", first ? "" : ", ", RES_NAME(k));
            if (w < 0 || (size_t)w >= cap - o) return;
            o += (size_t)w; first = 0;
        }
        groups++;
        if (kind == 2) break;
    }
}

/* Colours for a resistance value: weak red (brighter the weaker), resists light blue to
 * purple (darker the stronger), immune gold, normal grey; fg the text and frame, bg the cell. */
static void res_colors(int v, uint32_t* fg, uint32_t* bg) {
    if (v > 150)      { *fg = 0xFF5A5A; *bg = 0x3A1218; }
    else if (v > 100) { *fg = 0xFF9A88; *bg = 0x2E161C; }
    else if (v == 0)  { *fg = 0xF8D860; *bg = 0x2E2A10; }
    else if (v <= 25) { *fg = 0xC2A8FF; *bg = 0x241A50; }
    else if (v <= 50) { *fg = 0x78B8FF; *bg = 0x14305A; }
    else if (v < 100) { *fg = 0xA8DCFF; *bg = 0x162C40; }
    else              { *fg = 0x7A84A8; *bg = 0x161D36; }
}
/* The factor the game multiplies the damage or the effect's chance by: "×1.5", "×0.5", "×0" (immune),
 * "×1" (as usual); the value is the percent taken (100 as usual). */
static void res_value(int v, char* out, size_t cap, int pct) {
    (void)pct;
    if (v % 100 == 0) snprintf(out, cap, "\xc3\x97%d", v / 100);
    else if (v % 10 == 0) snprintf(out, cap, "\xc3\x97%d.%d", v / 100, v / 10 % 10);
    else snprintf(out, cap, "\xc3\x97%d.%02d", v / 100, v % 100);
}

/* ---------------------------------------------------------------- the panel */
static uint32_t* g_rgb; static uint8_t* g_a; static uint8_t* g_out;
static uint32_t* g_base;                       /* the backgrounds' colours (fill): where g_rgb differs, text was drawn */
static int g_cap, LW, LH, g_rect[4], g_shown;
static char g_sig[2048];

static int grow(int w, int h) {
    if ((size_t)w * h > (size_t)g_cap) {
        free(g_rgb); free(g_a); free(g_out); free(g_base);
        g_cap = w * h; g_rgb = malloc((size_t)g_cap * 4); g_a = malloc((size_t)g_cap); g_out = malloc((size_t)g_cap * 4);
        g_base = malloc((size_t)g_cap * 4);
        if (!g_rgb || !g_a || !g_out || !g_base) { g_cap = 0; return 0; }
    }
    LW = w; LH = h;
    return 1;
}
static void fill(int x, int y, int w, int h, uint32_t c, int a) {
    for (int j = y < 0 ? 0 : y; j < y + h && j < LH; j++)
        for (int i = x < 0 ? 0 : x; i < x + w && i < LW; i++) { g_rgb[j * LW + i] = g_base[j * LW + i] = c; g_a[j * LW + i] = (uint8_t)a; }
}

/* Text drawn into g_rgb: the alpha where letters were drawn becomes solid. */
/* A 1-pixel frame around x, y, w, h. */
static void frame(int x, int y, int w, int h, uint32_t c) {
    fill(x, y, w, 1, c, 230); fill(x, y + h - 1, w, 1, c, 230); fill(x, y, 1, h, c, 230); fill(x + w - 1, y, 1, h, c, 230);
}

static int line(int x, int y, int max_w, float px, uint32_t c, const char* s) {
    int y2 = text_wrap(g_rgb, LW, LH, x, y, max_w, px, c, s);
    return y2;
}

static int g_left;                                          /* the panel stays right of this (enemy_info_left) */
void enemy_info_left(int x) { g_left = x; }

const uint8_t* enemy_info_draw(int ww, int wh, int* rect) {
    rect[0] = rect[1] = rect[2] = rect[3] = 0;
    {   /* what was tried, written down after the battle (no file written during one: it can take a frame's
         * time on a slow card); in a long battle once a minute at most */
        static uint64_t since;                                  /* the frame of the first try not written yet */
        if (!g_tried_dirty) since = 0;
        else {
            if (!since) since = g_frame ? g_frame : 1;
            int battle = (overlays_loaded_mask() & 1) && valid(r32(GAMESTATE + 8));
            if (!battle || g_frame - since >= 3600) { learned_save(); since = 0; }
        }
    }
    if (!g_on || !g_rom || !text_ready() || !(overlays_loaded_mask() & 1) || !valid(r32(GAMESTATE + 8))) { g_shown = 0; return NULL; }
    if (!g_always && !examining()) { g_shown = 0; return NULL; }
    load(g_fw_language);
    if (!g_mon) return NULL;
    const Words* L = words();
    Group gr[8];
    int ng = collect(gr, 8);
    if (!ng) { g_shown = 0; return NULL; }

    /* what it would show: if nothing changed (nor the window's size), the old layer stays */
    float op = g_follow ? g_opacity : 1.0f;                     /* the backgrounds' opacity (the text's stays) */
    char sig[2048]; size_t so = (size_t)snprintf(sig, sizeof sig, "%d %d %d %d %d %d|", ww, wh, g_left, g_need_hp, g_reveal_all, (int)(op * 100 + 0.5f));
    sync_list(gr, ng);
    for (int k = 0; k < ng && so < sizeof sig - 64; k++) {
        so += (size_t)snprintf(sig + so, sizeof sig - so, "%d:%u:%d:%d:", gr[k].id, (unsigned)list_word(gr[k].id), gr[k].mp, gr[k].n);
        for (int t = 1; t < N_TYPE && so < sizeof sig - 4; t++) sig[so++] = tried(gr[k].id, t) ? '1' : '0';
        for (int t = DROP_SLOT; t < N_SLOT && so < sizeof sig - 4; t++) sig[so++] = tried(gr[k].id, t) ? '1' : '0';
        for (int j = 0; j < gr[k].n && so < sizeof sig - 16; j++) so += (size_t)snprintf(sig + so, sizeof sig - so, ",%d", gr[k].hp[j]);
        if (so < sizeof sig - 2) sig[so++] = '|', sig[so] = 0;
    }
    if (g_shown && !strcmp(sig, g_sig)) { memcpy(rect, g_rect, sizeof g_rect); return NULL; }

    /* A card a kind of monster, from the window's top right corner: columns of two, the first card in the
     * corner and the second under it, the third left of the first and the fourth under that, ... (1-2 kinds:
     * one column, 3-4: two, 5-6: three); in each, what the numbers mean above the elements and the status effects. If it is too tall for the
     * window, everything again a little smaller. */
    int cols = (ng + 1) / 2, rows = ng < 2 ? ng : 2;
    const uint32_t BG = 0x0E1428, EDGE = 0x6A7CB8, WHITE = 0xFFFFFF, GREY = 0xB8C0D8, SOFT = 0xDDE2EE;
    float px = wh * 0.034f; if (px < 19) px = 19; if (px > 38) px = 38;
    {   /* as wide as the room right of the small screen (g_left): the cards narrower and their text smaller */
        int left = g_left > 0 && g_left < ww - 150 ? g_left : 0;
        float room = (float)(ww - left) - px * 1.6f;            /* (the margins: px * 0.8 each side) */
        float fit = room / (cols * 21.0f + (cols - 1) * 0.5f);  /* a card px * 21 wide, px * 0.5 between them */
        if (px > fit) px = fit;
        if (px < 9) px = 9;
    }
    int W = 0, H = 0, m = 0;
    for (int attempt = 0; attempt < 8; attempt++, px *= 0.9f) {
    float sp = px * 0.88f, cp = px * 0.8f;                     /* the smaller lines, the element cells */
    m = (int)(wh / 96.0f + 0.5f); if (m < 2) m = 2;            /* from the corner: as the small screen (2 DS pixels) */
    int pad = (int)(px * 0.6f), gapc = (int)(px * 0.5f);
    int pw = (int)(px * 21);                                    /* a card's width */
    W = cols * pw + (cols - 1) * gapc;
    int maxh = wh - 2 * m; if (maxh < 100) maxh = 100;
    if (!grow(W, maxh)) return NULL;
    int tw = pw - 2 * pad;
    fill(0, 0, W, maxh, 0, 0);
    int y = 0, ry = 0, over = 0;                                /* (what the numbers mean: in each card) */
    for (int row = 0; row < rows; row++) {                      /* a row of cards: card c * 2 + row in column c */
        int bottom = ry;
        #define CARD_X(c) (W - ((c) + 1) * pw - (c) * gapc)     /* column c, counted from the right */
        for (int c = 0; c < cols; c++) if (c * 2 + row < ng) fill(CARD_X(c), ry, pw, maxh - ry, BG, 210);
        for (int c = 0; c < cols; c++) {
        int k = c * 2 + row;
        if (k >= ng) continue;
        int X = CARD_X(c) + pad;                                /* the card's text starts here */
        y = ry;
        const Mon* mo = gr[k].id < MAX_ID ? &g_mon[gr[k].id] : NULL;
        int d = defeats(gr[k].id);
        int know_hp = g_reveal_all || d >= g_need_hp, need = g_need_hp;
        /* each element and status effect by itself, once tried (known[] by resistance byte) */
        int known[N_RES], n_known_st = 0, n_st = 0;
        for (int e = 0; e < N_RES; e++) {
            known[e] = g_reveal_all || tried(gr[k].id, e + 1);
            if (e >= 8 && RES_NAME(e)) { n_st++; n_known_st += known[e]; }
        }
        char t[512];
        y += pad / 2;
        {   /* the name, and in the top right corner how often it was defeated */
            char c[48]; snprintf(c, sizeof c, L->count, d);
            int cw = text_width(cp, c);
            text_draw(g_rgb, LW, LH, X + tw - cw, y + (int)(px - cp) / 2, cp, GREY, c);
            snprintf(t, sizeof t, gr[k].n > 1 ? "%s  \xc3\x97%d" : "%s", mo && mo->name[0] ? mo->name : "?", gr[k].n);
            const char* fam = !mo || !mo->have ? NULL : mo->fam == 13 ? L->unknown_family : mo->fam < 13 && g_fam[mo->fam][0] ? g_fam[mo->fam] : NULL;   /* the family: always shown */
            int nw = text_width(px, t), fw = fam ? text_width(cp, fam) : 0, room = tw - cw - pad, gap = (int)(px * 0.5f);
            if (fam && nw + gap + fw <= room) {                 /* after the name, smaller and grey */
                text_draw(g_rgb, LW, LH, X, y, px, WHITE, t);
                text_draw(g_rgb, LW, LH, X + nw + gap, y + (int)(px - cp) / 2, cp, GREY, fam);
                y += (int)(px * 1.15f + 0.5f);                  /* (text_wrap's line height) */
            } else {
                y = line(X, y, room, px, WHITE, t);
                if (fam) y = line(X, y, tw, cp, GREY, fam);
            }
        }
        if (!mo || !mo->have) { y = line(X, y, tw, sp, GREY, "(not in the ROM's monster data)"); if (y + pad > bottom) bottom = y + pad; continue; }
        if (know_hp) {
            size_t o = 0; t[0] = 0;
            for (int j = 0; j < gr[k].n; j++)
                o += (size_t)snprintf(t + o, sizeof t - o, "%s%s%s%d/%d", j ? "   " : g_hpw, j ? "" : " ", gr[k].n > 1 ? (char[]){ (char)('A' + j), ' ', 0 } : "", gr[k].hp[j], gr[k].maxhp[j]);
            if (gr[k].maxmp) o += (size_t)snprintf(t + o, sizeof t - o, "     %s %d/%d", g_mpw, gr[k].mp, gr[k].maxmp);
            if (o < sizeof t) snprintf(t + o, sizeof t - o, "     %s %u", g_expw, (unsigned)mo->exp);
            y = line(X, y, tw, sp, SOFT, t);
        } else {                                                /* not learned yet: the same line with ? */
            size_t o = 0; t[0] = 0;
            for (int j = 0; j < gr[k].n; j++)
                o += (size_t)snprintf(t + o, sizeof t - o, "%s%s%s?/?", j ? "   " : g_hpw, j ? "" : " ", gr[k].n > 1 ? (char[]){ (char)('A' + j), ' ', 0 } : "");
            o += (size_t)snprintf(t + o, sizeof t - o, "     %s ?/?", g_mpw);
            if (o < sizeof t) snprintf(t + o, sizeof t - o, "     %s ?", g_expw);
            char h[96]; snprintf(h, sizeof h, L->hp_need, d, need);            /* how many defeats are still missing */
            int w = text_width(sp, t), gap = (int)(px * 0.6f);
            if (w + gap + text_width(cp, h) <= tw) {                          /* after them, smaller, if it fits */
                text_draw(g_rgb, LW, LH, X, y, sp, GREY, t);
                text_draw(g_rgb, LW, LH, X + w + gap, y + (int)(sp - cp) / 2, cp, GREY, h);
                y += (int)(sp * 1.15f + 0.5f);                                /* (text_wrap's line height) */
            } else {
                y = line(X, y, tw, sp, GREY, t);
                y = line(X, y, tw, cp, GREY, h);
            }
        }
        {                                          /* the elements: 7 cells in a fixed order */
            int gap = (int)(px * 0.2f); if (gap < 2) gap = 2;
            int cw = (tw - 6 * gap) / 7, ch = (int)(cp * 2.5f);
            y += pad / 3;
            y = line(X, y, tw, cp, GREY, L->dmg_head) + pad / 4;   /* what their numbers mean: x damage */
            for (int e = 0; e < 7; e++) {
                int v = mo->res[e], x = X + e * (cw + gap);
                uint32_t fg, bg; res_colors(v, &fg, &bg);
                if (!known[e]) { fg = 0x8890B4; bg = 0x121831; }  /* not learned yet: grey cells with ? */
                fill(x, y, cw, ch, bg, 235);
                fill(x, y, cw, 1, fg, 160); fill(x, y + ch - 1, cw, 1, fg, 160); fill(x, y, 1, ch, fg, 160); fill(x + cw - 1, y, 1, ch, fg, 160);
                char nm[16]; snprintf(nm, sizeof nm, "%s", L->cell[e]);
                while (strlen(nm) > 2 && text_width(cp, nm) > cw - 4) nm[strlen(nm) - 1] = 0;   /* too narrow: shortened */
                text_draw(g_rgb, LW, LH, x + (cw - text_width(cp, nm)) / 2, y + (int)(cp * 0.15f), cp, fg, nm);
                char vt[16]; res_value(v, vt, sizeof vt, 0);
                if (!known[e]) snprintf(vt, sizeof vt, "?");
                text_draw(g_rgb, LW, LH, x + (cw - text_width(cp, vt)) / 2, y + (int)(cp * 1.25f), cp, fg, vt);
            }
            y += ch + pad / 2;
        }
        if (n_st) y = line(X, y, tw, cp, GREY, L->st_head) + pad / 4;   /* what their numbers mean: x chance */
        if (n_known_st > 0) {                                   /* the status effects tried: a row per strength */
            int done[N_RES] = { 0 }, any = 0, lw = text_width(sp, "\xc3\x97" "0.25") + pad;
            for (;;) {
                int best = -1;
                for (int e = 7; e < N_RES; e++) {
                    if (!RES_NAME(e) || done[e] || !known[e]) continue;
                    int v = mo->res[e], b = best < 0 ? 0 : mo->res[best];
                    /* immune first, then the strongest resistance, then the weaknesses (strongest first) */
                    int rank = v == 0 ? 0 : v < 100 ? 1 + v : 1000 - v, brank = best < 0 ? 99999 : (b == 0 ? 0 : b < 100 ? 1 + b : 1000 - b);
                    if (rank < brank) best = e;
                }
                if (best < 0) break;
                int v = mo->res[best];
                size_t o = 0; t[0] = 0;
                for (int e = 7; e < N_RES; e++) {
                    if (!RES_NAME(e) || done[e] || !known[e] || mo->res[e] != v) continue;
                    done[e] = 1;
                    o += (size_t)snprintf(t + o, sizeof t - o, "%s%s", o ? ", " : "", RES_NAME(e));
                    if (o >= sizeof t - 32) break;
                }
                uint32_t fg, bg; res_colors(v, &fg, &bg); (void)bg;
                char vt[16]; res_value(v, vt, sizeof vt, 1);
                text_draw(g_rgb, LW, LH, X, y, sp, fg, vt);
                y = line(X + lw, y, tw - lw, sp, WHITE, t);
                any = 1;
            }
            if (!any) y = line(X, y, tw, sp, GREY, L->none);
        }
        if (n_known_st < n_st) {                                /* the ones not tried yet, by name */
            int lw = text_width(sp, "\xc3\x97" "0.25") + pad;
            char names[400]; size_t o = 0; names[0] = 0;
            for (int e = 8; e < N_RES && o < sizeof names - 40; e++)
                if (RES_NAME(e) && !known[e]) o += (size_t)snprintf(names + o, sizeof names - o, "%s%s", o ? ", " : "", RES_NAME(e));
            snprintf(t, sizeof t, L->untried, names);
            text_draw(g_rgb, LW, LH, X, y, sp, GREY, "?");
            y = line(X + lw, y, tw - lw, sp, GREY, t);
        }
        {   /* the drops: "Drops: Wing of bat (8.3%), ? (2.1%)": each by name once that monster has dropped it
             * (reveal_all: all), every one with its chance */
            char dl[300]; size_t o = 0; int any = 0;
            for (int k2 = 0; k2 < 2; k2++) {
                int it = mo->drop[k2], cl = mo->dcls[k2];
                int table = g_chance[0] != 0;                           /* (the chance table was found) */
                if (!it || (table && g_chance[cl] == 0)) continue;      /* (none, or a class that never drops) */
                any = 1;
                int seen = g_reveal_all || tried(gr[k].id, DROP_SLOT + k2);
                char ch[24];
                if (!table) ch[0] = 0;
                else {                                          /* 1 in N as a percentage (100/N): 12.5%, 8.3%, 0.52% */
                    double pc = 100.0 / (double)g_chance[cl];
                    snprintf(ch, sizeof ch, pc >= 1 ? "%.1f" : "%.2f", pc);
                    size_t cn = strlen(ch);
                    if (cn > 2 && !strcmp(ch + cn - 2, ".0")) ch[cn -= 2] = 0;   /* (100, not 100.0) */
                    if (L->dec_comma) for (char* q = ch; *q; q++) if (*q == '.') *q = ',';
                    snprintf(ch + cn, sizeof ch - cn, "%s", L->pct);
                }
                const char* nm = seen && mo->dname[k2][0] ? mo->dname[k2] : "?";
                if (ch[0]) o += (size_t)snprintf(dl + o, sizeof dl - o, "%s%s (%s)", o ? ", " : "", nm, ch);
                else o += (size_t)snprintf(dl + o, sizeof dl - o, "%s%s", o ? ", " : "", nm);
                if (o >= sizeof dl) o = sizeof dl - 1;
            }
            {                                           /* the gold (after the same defeats as HP), then the drops */
                char gd[32];
                if (know_hp) snprintf(gd, sizeof gd, "%u %s", (unsigned)mo->gold, g_goldw); else snprintf(gd, sizeof gd, "? %s", g_goldw);
                char lbl[400]; if (any) snprintf(lbl, sizeof lbl, "%s %s, %s", L->drops, gd, dl); else snprintf(lbl, sizeof lbl, "%s %s", L->drops, gd);
                y = line(X, y, tw, sp, WHITE, lbl);
            }
        }
            if (y + pad > bottom) bottom = y + pad;
        }
        if (bottom > maxh) { bottom = maxh; over = 1; }
        for (int c = 0; c < cols; c++) if (c * 2 + row < ng) frame(CARD_X(c), ry, pw, bottom - ry, EDGE);
        #undef CARD_X
        if (bottom < maxh) fill(0, bottom, W, maxh - bottom, 0, 0);
        H = bottom;
        ry = bottom + gapc;
    }
    if (!over || px * 0.9f < 9) break;
    }
    for (int i = 0; i < W * H; i++) {
        uint32_t c = g_rgb[i];
        int a = g_a[i];
        if (op < 1.0f && c == g_base[i]) {                      /* background (not text): see-through as set, */
            int x = i % W, y = i / W, by_text = 0;                 /* but a pixel's outline around the letters stays */
            for (int dy = -1; dy <= 1 && !by_text; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    int xx = x + dx, yy = y + dy;
                    if (xx >= 0 && yy >= 0 && xx < W && yy < H && g_rgb[yy * W + xx] != g_base[yy * W + xx]) { by_text = 1; break; }
                }
            if (!by_text) a = (int)(a * op + 0.5f);
        }
        g_out[i * 4] = (uint8_t)(c >> 16); g_out[i * 4 + 1] = (uint8_t)(c >> 8); g_out[i * 4 + 2] = (uint8_t)c; g_out[i * 4 + 3] = (uint8_t)a;
    }
    LH = H;
    g_rect[0] = ww - m - W; if (g_rect[0] < 0) g_rect[0] = 0;   /* in the top right corner */
    g_rect[1] = m; g_rect[2] = W; g_rect[3] = H;
    memcpy(rect, g_rect, sizeof g_rect);
    strcpy(g_sig, sig); g_shown = 1;
    return g_out;
}

void enemy_info_save(void) { learned_save(); }

void enemy_info_layer_size(int* w, int* h) { *w = LW; *h = LH; }

/* Tests (DQIX_ENEMYINFO=1): what the panel would say, as text, once a second while a battle runs. */
void enemy_info_log(void) {
    static int on = -1; static int tick;
    if (on < 0) on = getenv("DQIX_ENEMYINFO") != NULL;
    if (on && g_tried_dirty && tick % 120 == 0) learned_save();
    if (!on || ++tick % 30 || !g_rom || !(overlays_loaded_mask() & 1) || !valid(r32(GAMESTATE + 8))) return;
    load(g_fw_language);
    if (!g_mon) return;
    Group gr[8]; int ng = collect(gr, 8);
    sync_list(gr, ng);
    for (int k = 0; k < ng; k++) {
        const Mon* mo = gr[k].id < MAX_ID ? &g_mon[gr[k].id] : NULL;
        char w[256], r[256], i[256], sw[256], sr[256], si[256];
        if (!mo) continue;
        res_line(w, sizeof w, "weak ", mo->res, 0, 6, 0); res_line(r, sizeof r, "resists ", mo->res, 0, 6, 1); res_line(i, sizeof i, "immune ", mo->res, 0, 6, 2);
        res_line(sw, sizeof sw, "s-weak ", mo->res, 7, N_RES - 1, 0); res_line(sr, sizeof sr, "s-resists ", mo->res, 7, N_RES - 1, 1); res_line(si, sizeof si, "s-immune ", mo->res, 7, N_RES - 1, 2);
        fprintf(stderr, "enemyinfo f%llu id %d list word %08x exp %u gold %u (%s, %s)\n", (unsigned long long)g_frame, gr[k].id, (unsigned)list_word(gr[k].id), (unsigned)mo->exp, (unsigned)mo->gold, g_expw, g_goldw);
        fprintf(stderr, "enemyinfo f%llu id %d drops: %s (class %d, 1/%u, seen %d) / %s (class %d, 1/%u, seen %d)\n", (unsigned long long)g_frame, gr[k].id,
                mo->dname[0], mo->dcls[0], (unsigned)g_chance[mo->dcls[0]], tried(gr[k].id, DROP_SLOT), mo->dname[1], mo->dcls[1], (unsigned)g_chance[mo->dcls[1]], tried(gr[k].id, DROP_SLOT + 1));
        char tr[N_TYPE + 1]; for (int t = 1; t < N_TYPE; t++) tr[t - 1] = tried(gr[k].id, t) ? (char)('0' + (tried(gr[k].id, t) > 9 ? 9 : tried(gr[k].id, t))) : '.'; tr[N_TYPE - 1] = 0;
        fprintf(stderr, "enemyinfo f%llu examine %d id %d \"%s\" (%s) x%d HP %d/%d defeated %d list %d tried %s | %s | %s | %s | %s | %s | %s\n", (unsigned long long)g_frame, examining(),
                gr[k].id, mo->name, mo->fam == 13 ? "???" : mo->fam < 13 ? g_fam[mo->fam] : "?", gr[k].n, gr[k].hp[0], gr[k].maxhp[0], defeats(gr[k].id), mo->list, tr, w, r, i, sw, sr, si);
    }
}
