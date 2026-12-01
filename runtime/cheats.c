/* Cheats: the Cheats menu (cheats.h).
 *
 * From Duwang2's Cheats menu (#40), which patched these into the exe; here
 * they're part of the runtime: the same research (the game's memory map, the
 * functions that decide first strikes, critical hits, combos, fleeing and
 * the monsters of a battle), the hooks through wrap.txt. Most of the memory
 * map is eidako2's "Hacking/Modding Memory Map (US)", as the original says.
 *
 * Everything reads and writes the DS's main RAM between the game's frames
 * (cheats_frame), or changes one answer of one of the game's functions
 * (the wrap_* below). Nothing happens unless a cheat is on. The USA version
 * only (these addresses are the USA one's); never while playing together. */
#include "cheats.h"
#include "cpu.h"
#include "nds.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint64_t overlays_loaded_mask(void);          /* dispatch.c: bit n = overlay n is in memory */

/* ---- the DS's memory */
static int valid(uint32_t a) { return (a >> 22) == (0x02000000u >> 22); }
static uint8_t* ram(uint32_t a) { return g_main_ram + ((a - 0x02000000u) & (MAIN_RAM_SIZE - 1)); }
static uint32_t r32(uint32_t a) { uint8_t* p = ram(a); return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t r16(uint32_t a) { uint8_t* p = ram(a); return (uint16_t)(p[0] | p[1] << 8); }
static uint8_t r8(uint32_t a) { return *ram(a); }
static void w32(uint32_t a, uint32_t v) { uint8_t* p = ram(a); p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void w16(uint32_t a, uint16_t v) { uint8_t* p = ram(a); p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void w8(uint32_t a, uint8_t v) { *ram(a) = v; }

/* GameState (0x020F33D8): +8 GameObject* objects[0xE9]. A GameObject's first halfword holds
 * flags (0x100 in use, 0x800 party member, 0x80 in a battle), +0x134 its base stats (their
 * PrimaryCombatStats at +0x2C), +0x138 its current stats (at +0). PrimaryCombatStats: HP, MP,
 * max HP, max MP, attack, defence, agility, deftness (halfwords), then charm, magical might,
 * magical mending (10 bits each). (Outside battles the HP and MP there are 0: the cheats on
 * them work in battles.) */
#define GAMESTATE 0x020F33D8u
#define N_OBJ 0xE9
static uint32_t object(int i) { uint32_t o = r32(GAMESTATE + 8 + 4 * i); return valid(o) ? o : 0; }
static uint32_t base_primary(uint32_t o) { uint32_t b = r32(o + 0x134); return valid(b) ? b + 0x2C : 0; }
static uint32_t cur_primary(uint32_t o) { uint32_t c = r32(o + 0x138); return valid(c) ? c : 0; }
/* A character's own struct: GameState + 0x474 + slot * 0x964; an object reaches it through +0x150 */
#define CHAR0 0x020F384Cu
#define CHAR_SIZE 0x964u
static uint32_t char_of(uint32_t o) {
    uint32_t c = r32(o + 0x150);
    for (uint32_t k = 0; k < 4; k++) if (c == CHAR0 + k * CHAR_SIZE) return c;
    return 0;
}
#define BATTLE_STATS 0x94u                    /* a member's current battle stats: char + 0x94 */
static int in_battle(void) { return (int)(overlays_loaded_mask() & 1); }   /* the battle overlay, ov000 */
static int party(uint32_t* out) {             /* the party members, in order (up to 4) */
    int n = 0;
    for (int i = 0; i < N_OBJ && n < 4; i++) {
        uint32_t o = object(i);
        if (!o || !(r16(o) & 0x100)) continue;
        uint32_t c = char_of(o); if (!c) continue;
        int dup = 0; for (int j = 0; j < n; j++) dup |= char_of(out[j]) == c;
        if (!dup) out[n++] = o;
    }
    return n;
}

/* stats: 0 max HP, 1 max MP, 2 attack, 3 defence, 4 agility, 5 deftness, 6 charm, 7 magical might, 8 magical mending */
#define N_STAT 9
static int stat_get(uint32_t p, int s) {
    switch (s) {
    case 0: return r16(p + 4);
    case 1: return r16(p + 6);
    case 2: case 3: case 4: case 5: return r16(p + 8 + 2 * (s - 2));
    default: return (int)((r32(p + 0x10) >> (10 * (s - 6))) & 0x3FF);
    }
}
static void stat_set(uint32_t p, int s, int v) {
    if (v < 0) v = 0;
    if (v > 999) v = 999;
    switch (s) {
    case 0: w16(p + 4, (uint16_t)v); if (r16(p) > v) w16(p, (uint16_t)v); break;
    case 1: w16(p + 6, (uint16_t)v); if (r16(p + 2) > v) w16(p + 2, (uint16_t)v); break;
    case 2: case 3: case 4: case 5: w16(p + 8 + 2 * (s - 2), (uint16_t)v); break;
    default: { int sh = 10 * (s - 6); w32(p + 0x10, (r32(p + 0x10) & ~(0x3FFu << sh)) | ((uint32_t)v << sh)); }
    }
}

/* ---- the choices (cheats.ini) */
#define PKJ_ID 242                            /* mon_list: platinum king jewel */
#define GEM_ID 185                            /* ...gem slime */
static struct {
    int inf_hp, inf_mp, max_stats, first, info;
    int coup, tension, perm_buffs, crit, combo, pkj, no_flee, xp;
} S;
static const int XP_MULT[5] = { 1, 2, 3, 4, 8 };
static char g_path[512] = "cheats.ini";
static int g_blocked;

int cheats_available(void) { return !g_blocked && g_rom && !rom_is_eur(); }
static int on(void) { return cheats_available(); }

static void save(void) {
    FILE* f = fopen(g_path, "w");
    if (!f) return;
    fprintf(f, "# DQIX cheats (the Cheats menu): 1 on, 0 off\n");
    fprintf(f, "infinite_hp=%d\ninfinite_mp=%d\nmax_stats=%d\n", S.inf_hp, S.inf_mp, S.max_stats);
    fprintf(f, "# 0 as usual, 1 the party first, 2 the enemies first\nfirst_strike=%d\n", S.first);
    fprintf(f, "# experience from battles: 0 as usual, 1 x2, 2 x3, 3 x4, 4 x8\nexperience=%d\n", S.xp);
    fprintf(f, "battle_info=%d\nalways_coup_de_grace=%d\nalways_max_tension=%d\npermanent_buffs=%d\n", S.info, S.coup, S.tension, S.perm_buffs);
    fprintf(f, "always_critical=%d\nalways_max_combo=%d\nenemies_cant_flee=%d\n", S.crit, S.combo, S.no_flee);
    fprintf(f, "# 242 platinum king jewels, 185 gem slimes, 0 as usual\nreplace_monsters_with=%d\n", S.pkj);
    fclose(f);
}
void cheats_load(const char* path) {
    if (path) snprintf(g_path, sizeof g_path, "%s", path);
    memset(&S, 0, sizeof S);
    FILE* f = fopen(g_path, "r");
    if (!f) return;
    char line[200];
    while (fgets(line, sizeof line, f)) {
        char key[64]; int v;
        if (line[0] == '#' || sscanf(line, " %63[^= ] = %d", key, &v) != 2) continue;
        if (!strcmp(key, "infinite_hp")) S.inf_hp = v != 0;
        else if (!strcmp(key, "infinite_mp")) S.inf_mp = v != 0;
        else if (!strcmp(key, "max_stats")) S.max_stats = v != 0;
        else if (!strcmp(key, "first_strike")) S.first = v >= 0 && v <= 2 ? v : 0;
        else if (!strcmp(key, "experience")) S.xp = v >= 0 && v <= 4 ? v : 0;
        else if (!strcmp(key, "battle_info")) S.info = v != 0;
        else if (!strcmp(key, "always_coup_de_grace")) S.coup = v != 0;
        else if (!strcmp(key, "always_max_tension")) S.tension = v != 0;
        else if (!strcmp(key, "permanent_buffs")) S.perm_buffs = v != 0;
        else if (!strcmp(key, "always_critical")) S.crit = v != 0;
        else if (!strcmp(key, "always_max_combo")) S.combo = v != 0;
        else if (!strcmp(key, "enemies_cant_flee")) S.no_flee = v != 0;
        else if (!strcmp(key, "replace_monsters_with")) S.pkj = v == PKJ_ID || v == GEM_ID ? v : 0;
    }
    fclose(f);
}
void cheats_block(int blocked) { g_blocked = blocked; }

/* ---- actions */
static const char* heal_all(void) {
    uint32_t p[4]; int n = party(p), healed = 0;
    for (int i = 0; i < n; i++) {
        uint32_t c = cur_primary(p[i]);
        if (!c || r16(c) == 0) continue;               /* the fallen stay fallen (a church or a spell) */
        w16(c, r16(c + 4)); w16(c + 2, r16(c + 6));
        uint32_t b = base_primary(p[i]);
        if (b && r16(b)) { w16(b, r16(b + 4)); w16(b + 2, r16(b + 6)); }
        healed++;
    }
    return healed ? "Party fully healed" : "Nothing to heal (outside battles the party's HP is the game's own)";
}
static const char* items99(void) {                    /* the bags: item ids (halfwords), then their counts (bytes) */
    static const uint32_t bags[] = {
        0x020F5DE8, 0x020F5F18, 152,   /* everyday items */
        0x020F5FB0, 0x020F61D0, 272,   /* weapons */
        0x020F62E0, 0x020F6340, 48,    /* shields */
        0x020F6370, 0x020F64F0, 192,   /* torso */
        0x020F65B0, 0x020F6670, 96,    /* legs */
        0x020F66D0, 0x020F67F0, 144,   /* head */
        0x020F6880, 0x020F6920, 80,    /* arms */
        0x020F6970, 0x020F6A50, 112,   /* feet */
        0x020F6AC0, 0x020F6B40, 64,    /* accessories */
    };
    static char msg[80];
    int changed = 0;
    for (int b = 0; b < 9; b++) {
        uint32_t ids = bags[3 * b], cnt = bags[3 * b + 1], n = bags[3 * b + 2];
        for (uint32_t i = 0; i < n; i++)
            if (r16(ids + 2 * i) && r8(cnt + i) && r8(cnt + i) < 99) { w8(cnt + i, 99); changed++; }
    }
    snprintf(msg, sizeof msg, "99 of every item you have (%d changed)", changed);
    return msg;
}

int cheats_checked(int id) {
    switch (id) {
    case MI_CH_INF_HP: return S.inf_hp;
    case MI_CH_INF_MP: return S.inf_mp;
    case MI_CH_MAXSTATS: return S.max_stats;
    case MI_CH_FS0: case MI_CH_FS0 + 1: case MI_CH_FS0 + 2: return S.first == id - MI_CH_FS0;
    case MI_CH_XP0: case MI_CH_XP0 + 1: case MI_CH_XP0 + 2: case MI_CH_XP0 + 3: case MI_CH_XP0 + 4: return S.xp == id - MI_CH_XP0;
    case MI_CH_INFO: return S.info;
    case MI_CH_COUP: return S.coup;
    case MI_CH_TENSION: return S.tension;
    case MI_CH_PERM_BUFFS: return S.perm_buffs;
    case MI_CH_CRIT: return S.crit;
    case MI_CH_COMBO: return S.combo;
    case MI_CH_PKJ: return S.pkj == PKJ_ID;
    case MI_CH_GEM: return S.pkj == GEM_ID;
    case MI_CH_NO_FLEE: return S.no_flee;
    }
    return 0;
}

int cheats_action(int id, const char** msg) {
    if (id < MI_CH_FIRST || id > MI_CH_LAST) return 0;
    *msg = NULL;
    if (!cheats_available()) {
        *msg = g_blocked ? "Cheats are off while playing together" : "Cheats work with the USA version of the game only";
        return 1;
    }
    switch (id) {
    case MI_CH_INF_HP: S.inf_hp = !S.inf_hp; *msg = S.inf_hp ? "Infinite HP in battles" : "Infinite HP off"; break;
    case MI_CH_INF_MP: S.inf_mp = !S.inf_mp; *msg = S.inf_mp ? "Infinite MP in battles" : "Infinite MP off"; break;
    case MI_CH_MAXSTATS: S.max_stats = !S.max_stats; *msg = S.max_stats ? "Every stat kept at 999" : "Stats back to normal at the next level-up or change of equipment"; break;
    case MI_CH_HEAL: *msg = heal_all(); return 1;
    case MI_CH_GOLD: w32(0x020F6D48, 9999999); *msg = "Gold: 9,999,999"; return 1;
    case MI_CH_BANK: w32(0x020F6D44, 9999999); *msg = "Gold in the bank: 9,999,999"; return 1;
    case MI_CH_MEDALS: w32(0x020F6D50, 999); *msg = "Mini medals: 999"; return 1;
    case MI_CH_ITEMS99: *msg = items99(); return 1;
    case MI_CH_XP0: case MI_CH_XP0 + 1: case MI_CH_XP0 + 2: case MI_CH_XP0 + 3: case MI_CH_XP0 + 4: {
        static char m[80];
        S.xp = id - MI_CH_XP0;
        if (S.xp) snprintf(m, sizeof m, "Experience from battles x%d", XP_MULT[S.xp]); else snprintf(m, sizeof m, "Experience as usual");
        *msg = m;
        break;
    }
    case MI_CH_FS0: case MI_CH_FS0 + 1: case MI_CH_FS0 + 2:
        S.first = id - MI_CH_FS0;
        *msg = S.first == 1 ? "The party always strikes first" : S.first == 2 ? "The enemies always strike first" : "First strikes as usual";
        break;
    case MI_CH_INFO: S.info = !S.info; *msg = S.info ? "The enemies' HP and MP show in the title bar during battles" : "Enemies' HP off"; break;
    case MI_CH_COUP: S.coup = !S.coup; *msg = S.coup ? "Coup de gr\xc3\xa2" "ce always ready in battles" : "Coup de gr\xc3\xa2" "ce as usual"; break;
    case MI_CH_TENSION: S.tension = !S.tension; *msg = S.tension ? "Tension always at 100 in battles" : "Tension as usual"; break;
    case MI_CH_PERM_BUFFS: S.perm_buffs = !S.perm_buffs; *msg = S.perm_buffs ? "Buffs and debuffs last the whole battle" : "Buffs and debuffs wear off as usual"; break;
    case MI_CH_CRIT: S.crit = !S.crit; *msg = S.crit ? "The party's attacks and spells are always critical" : "Critical hits as usual"; break;
    case MI_CH_COMBO: S.combo = !S.combo; *msg = S.combo ? "Every party attack gets the full combo bonus" : "Combos as usual"; break;
    case MI_CH_PKJ: S.pkj = S.pkj == PKJ_ID ? 0 : PKJ_ID; *msg = S.pkj ? "From the next battle on: platinum king jewels (not in boss battles)" : "Monsters as usual"; break;
    case MI_CH_GEM: S.pkj = S.pkj == GEM_ID ? 0 : GEM_ID; *msg = S.pkj ? "From the next battle on: gem slimes (not in boss battles)" : "Monsters as usual"; break;
    case MI_CH_NO_FLEE: S.no_flee = !S.no_flee; *msg = S.no_flee ? "Monsters can't run away" : "Monsters can run away again"; break;
    case MI_CH_ALLOFF: memset(&S, 0, sizeof S); *msg = "Every cheat off"; break;
    default: return 1;                                   /* (MI_CH_HELP: the frontend's) */
    }
    save();
    return 1;
}

/* ---- every frame */
static void apply_stats(uint32_t o) {
    uint32_t ps[2] = { base_primary(o), cur_primary(o) };
    for (int k = 0; k < 2; k++) {
        uint32_t p = ps[k]; if (!p) continue;
        if (S.max_stats) for (int s = 0; s < N_STAT; s++) if (stat_get(p, s) != 999) stat_set(p, s, 999);
        if (S.inf_hp && r16(p) && r16(p) != r16(p + 4)) w16(p, r16(p + 4));   /* (0: fallen, or outside a battle) */
        if (S.inf_mp && r16(p) && r16(p + 2) != r16(p + 6)) w16(p + 2, r16(p + 6));
    }
}
/* coup de grace and tension: in a member's current battle stats (char + 0x94): tension level at
 * +0x24 (4 = 100), "super high tension" bit 0x01 of the status byte +0x17, coup de grace bits
 * 0x98 of +0x3B; ORed in, so the other flags stay. */
static void battle_cheats(void) {
    if (!(S.coup || S.tension) || !in_battle()) return;
    uint32_t p[4]; int n = party(p);
    for (int m = 0; m < n; m++) {
        uint32_t c = char_of(p[m]); if (!c) continue;
        uint32_t b = c + BATTLE_STATS;
        if (r16(b) == 0) continue;                         /* the fallen can't use either */
        if (S.tension) {
            if (r8(b + 0x24) < 4) w8(b + 0x24, 4);
            if (!(r8(b + 0x17) & 0x01)) w8(b + 0x17, (uint8_t)(r8(b + 0x17) | 0x01));
        }
        if (S.coup && (r8(b + 0x3B) & 0x98) != 0x98) w8(b + 0x3B, (uint8_t)(r8(b + 0x3B) | 0x98));
    }
}
/* Buffs and debuffs that never wear off: a combatant's current stats hold, per effect, a flag
 * in the status word at +0x14 and a countdown at +0x83 + i; each round the battle takes 1 off
 * and ends the effect with a chance by the countdown (1, .875, .75, .625, ~0, 0, 0, 0): kept at
 * 6, it is 5 after the tick, where the chance is 0. The six stat levels (+0x6E..+0x73), magic
 * and breath resistance (+0x74, +0x75) and Bounce (+0x61); ailments aren't. */
static const uint8_t perm_slot[9] = { 0x6E, 0x6F, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x61 };
static const uint32_t perm_flag[9] = { 0x400, 0x800, 0x1000, 0x2000, 0x4000, 0x8000, 0x10000, 0x20000, 0x200 };
static void perm_buffs(void) {
    if (!S.perm_buffs || !in_battle()) return;
    for (int i = 0; i < N_OBJ; i++) {
        uint32_t o = object(i);
        if (!o || !(r16(o) & 0x80)) continue;             /* a combatant (as the game's own round tick: flag 0x80) */
        uint32_t st = cur_primary(o); if (!st) continue;
        uint32_t fl = r32(st + 0x14);
        for (int k = 0; k < 9; k++) {
            if (!(fl & perm_flag[k])) continue;
            uint32_t cd = st + perm_slot[k] + 0x23;
            uint8_t v = r8(cd);
            if (v >= 1 && v <= 5) w8(cd, 6);
        }
    }
}
static const char* battle_info(void) {
    static int tick; static char t[160];
    if (!in_battle() || ++tick % 20) return NULL;
    char* o = t; int k = 0;
    for (int i = 4; i < N_OBJ && k < 8; i++) {
        uint32_t ob = object(i);
        if (!ob || !(r16(ob) & 0x80) || (r16(ob) & 0x800)) continue;   /* in the battle, not the party */
        uint32_t c = cur_primary(ob); if (!c) continue;
        if (o - t > 120) break;
        o += sprintf(o, "%s%d) HP %d/%d", k ? "   " : "Enemies: ", k + 1, r16(c), r16(c + 4));
        if (r16(c + 6)) o += sprintf(o, " MP %d", r16(c + 2));
        k++;
    }
    return k ? t : NULL;
}
/* Experience x2..x8 (#70): each member keeps a row of experience, one number per vocation (char +
 * 0x134..0x167; the vocation played is the one that grows). During a battle (the battle overlay
 * loaded: the experience comes at its end), what a number gains is multiplied; outside battles
 * nothing is touched (loading a save, quests). Up to 9,999,999. */
#define XP_ROW 0x134u
#define XP_N 13
static void xp_mult(void) {
    static uint32_t who[4], seen[4][XP_N]; static int have;
    if (!S.xp || !in_battle()) { have = 0; return; }
    uint32_t p[4]; int n = party(p);
    for (int i = 0; i < n; i++) {
        uint32_t c = char_of(p[i]);
        if (!c || !valid(c + XP_ROW) || !valid(c + XP_ROW + 4 * XP_N - 1)) continue;
        if (!have || who[i] != c) {                            /* (the battle's first look, or another member here) */
            who[i] = c; for (int k = 0; k < XP_N; k++) seen[i][k] = r32(c + XP_ROW + 4 * k);
            continue;
        }
        for (int k = 0; k < XP_N; k++) {
            uint32_t a = c + XP_ROW + 4 * k, v = r32(a);
            if (v > seen[i][k] && v - seen[i][k] < 5000000u) {
                uint64_t more = (uint64_t)(v - seen[i][k]) * (uint64_t)(XP_MULT[S.xp] - 1), nv = v + more;
                if (nv > 9999999u) nv = v > 9999999u ? v : 9999999u;
                w32(a, (uint32_t)nv); v = (uint32_t)nv;
            }
            seen[i][k] = v;
        }
    }
    have = 1;
}

const char* cheats_frame(void) {
    if (!on()) return NULL;
    if (!valid(r32(GAMESTATE + 8)) && !valid(r32(GAMESTATE + 12))) return NULL;   /* no game objects yet */
    if (S.inf_hp || S.inf_mp || S.max_stats) {
        uint32_t p[4]; int n = party(p);
        for (int i = 0; i < n; i++) apply_stats(p[i]);
    }
    battle_cheats();
    perm_buffs();
    xp_mult();
    return S.info ? battle_info() : NULL;
}

/* ---- the game's functions (wrap.txt) */

/* First strike: func_ov017_021970a0 answers 0 as usual, 1 the party first, 2 the enemies first. */
void wrap_first_strike_orig(Cpu* c);
void wrap_first_strike(Cpu* c) {
    if (on() && S.first) c->r[0] = (uint32_t)S.first;
    else wrap_first_strike_orig(c);
}

/* Critical hits: func_ov000_02156cc4 (r1 the attacker's combatant index, 0..3 the party) answers
 * "is this hit critical?" for attacks and spells alike (its only callers are the damage code). */
void wrap_crit_roll_orig(Cpu* c);
void wrap_crit_roll(Cpu* c) {
    if (on() && S.crit && c->r[1] <= 3) c->r[0] = 1;
    else wrap_crit_roll_orig(c);
}

/* Combos: the damage code func_ov024_021e6a90 (r0 ctx, r1 the attacker's combatant index) reads
 * the combo so far (hits - 1) at [ctx + 0x10] + 0x8E83, once, caps it at 3 and multiplies by
 * {1, 1.2, 1.5, 2}. For the party: 3 for this call (what was there before comes back after). */
void wrap_damage_orig(Cpu* c);
void wrap_damage(Cpu* c) {
    uint32_t a = 0; uint8_t was = 0;
    if (on() && S.combo && c->r[1] <= 3) {                 /* (ctx is on the stack, in the DTCM: read through the memory map) */
        uint32_t b = mem_read32(c->r[0] + 0x10);
        if (valid(b) && valid(b + 0x8E83)) { a = b + 0x8E83; was = r8(a); w8(a, 3); }
    }
    wrap_damage_orig(c);
    if (a && r8(a) == 3) w8(a, was);
}

/* The monsters of a battle: func_ov000_02165490 (r0 = battle ctx) sets a battle up from the
 * battle object B = [ctx + 0x29C]: groups = bits 4..5 of B + 0x81B1, group k's species at
 * B + 0x81B4 + 24k. Each group becomes the species chosen, unless one is a boss (ids 300 up). */
void wrap_battle_setup_orig(Cpu* c);
void wrap_battle_setup(Cpu* c) {
    if (on() && S.pkj) {
        uint32_t b = mem_read32(c->r[0] + 0x29C);
        if (valid(b) && valid(b + 0x8200)) {
            int n = (r8(b + 0x81B1) >> 4) & 3, boss = !n;
            for (int k = 0; k < n; k++) { int id = r16(b + 0x81B4 + 24 * k); if (!id || id >= 300) boss = 1; }
            if (!boss) for (int k = 0; k < n; k++) w16(b + 0x81B4 + 24 * k, (uint16_t)S.pkj);
        }
    }
    wrap_battle_setup_orig(c);
}

/* Monsters running away: func_ov024_021da670 (r0 ctx, r1 actor, r2 target, r3 action) carries out
 * a few self-targeted actions, Flee among them (action 225, the monsters' 917). A monster
 * (combatant 4 and up) fleeing: r0 = 0, nothing happened. The party's own Flee isn't this. */
void wrap_self_action_orig(Cpu* c);
void wrap_self_action(Cpu* c) {
    if (on() && S.no_flee && c->r[1] >= 4 && c->r[3]) {
        int id = (int)(mem_read32(c->r[3] + 4) & 0xFFF);
        if (id == 225 || id == 917) { c->r[0] = 0; return; }
    }
    wrap_self_action_orig(c);
}
