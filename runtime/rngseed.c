/* DQIX Enhanced: the random number seed (Cheats > Seed).
 *
 * The game has two random number generators, both started from the console's clock when it boots.
 *   - A 32-bit one (main 02003d14, state at 020EEF30): state = state * 0x41C64E6D + 0x3039, the number is (state >> 16) & 0x7FFF. srand (main
 *     02003d48) puts a new state in: at the start, and where the game builds something from a seed of its own (a grotto's floors).
 *   - A 64-bit one, an object at 02108DDC (the Nitro SDK's: state, multiplier and increment, 8 bytes each, drawn from by main 020742fc): the
 *     Alchemiracle roll (ov006 0215e754) takes its number from it.
 * Everything else only takes numbers; each one moves the state on.
 *
 * "Set the seed" writes the three words of its ops into the two generators once. The cheat travels in the input stream like every live cheat and is
 * applied in the frame it arrives in (mod_seed_frame, before the game runs that frame), so every console of a session gets the same states in the
 * same frame and stays in step. (A lock that put them back every frame was tried and left out: the game's chances then come out the same on every
 * frame, so things always or never happen, and the cheats that decide those already exist.)
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu.h"
#include "nds.h"
#include "mod_ui.h"

extern uint64_t g_frame;
uint64_t overlays_loaded_mask(void);

#define RNG32 0x020EEF30u
#define RNG64 0x02108DDCu

static uint32_t ram32(uint32_t a) { uint32_t v; memcpy(&v, &g_main_ram[a & (MAIN_RAM_SIZE - 1)], 4); return v; }
static void put32(uint32_t a, uint32_t v) { memcpy(&g_main_ram[a & (MAIN_RAM_SIZE - 1)], &v, 4); }

/* "Set the seed": the same three words, written into the generators once (in the frame its last word arrives, the same on every console) */
static uint32_t g_s32, g_slo, g_shi; static int g_set_pending;
void mod_seed_set_write(uint32_t off, uint32_t w) {
    if (off == 0) g_s32 = w; else if (off == 4) g_slo = w; else if (off == 8) { g_shi = w; g_set_pending = 1; }
}

/* once a frame, before the game runs it (mod_cheats.c) */
void mod_seed_frame(void) {
    if (getenv("DQIX_MODLOG") && !(g_frame & 15)) {       /* tests: what the overlays and the Seed page would show, logged when it changes */
        static char last[160]; char now[160]; ModGrotto g; ModAlchemy a;
        if (mod_alchemy_now(&a)) snprintf(now, sizeof now, "alchemy chance %d", a.chance);
        else if (mod_grotto_now(&g)) snprintf(now, sizeof now, "grotto %04X rank %d byte %02X type %d floors %d mrank %d boss %d level %d", g.seed, g.rank, g.rankbyte, g.type, g.floors, g.mrank, g.boss, g.level);
        else if ((overlays_loaded_mask() >> 6) & 1) snprintf(now, sizeof now, "alchemy none");
        else now[0] = 0;
        if (strcmp(now, last)) { snprintf(last, sizeof last, "%s", now); if (now[0]) fprintf(stderr, "mod: %s at frame %llu\n", now, (unsigned long long)g_frame); }
    }
    if (!g_set_pending) return;
    g_set_pending = 0;
    put32(RNG32, g_s32); put32(RNG64, g_slo); put32(RNG64 + 4, g_shi);
    if (getenv("DQIX_MODLOG")) fprintf(stderr, "mod: seed set to %08X %08X%08X at frame %llu\n", g_s32, g_shi, g_slo, (unsigned long long)g_frame);
}

/* The grotto the party is in: the game keeps the record it made from the map's seed and rank byte (DetailedTreasureMapData::RegularMapData, 0xE4 bytes
 * at 020FD828: seed u16, rank byte, type, floors, monster rank (the lowest), boss, ..., level at +0x19, the name at +0x1B); the loaded map (u16 at 020FB3F0)
 * is one of 0xA08D..0xA221 in a grotto (forcebtl.c). Read only, from the menu's thread: nothing here runs the game's code or touches its generators, so it does the same on
 * every PC and on both ROMs (data is not moved on the European one). The rank number is the map rank of the grotto lists: the byte is somewhere in a
 * range that starts at 02, 38, 3D, 4C, 51, 65, 79, 8D, A1, B5, C9, DD (ranks 1..12). */
#define GROTTO_REC 0x020FD828u
#define GROTTO_MAP 0x020FB3F0u
static const uint8_t g_rank_from[12] = { 0x02, 0x38, 0x3D, 0x4C, 0x51, 0x65, 0x79, 0x8D, 0xA1, 0xB5, 0xC9, 0xDD };
int mod_rank_of(int b) { int k = 0; for (int i = 0; i < 12; i++) if (b >= g_rank_from[i]) k = i + 1; return k; }
int mod_grotto_now(ModGrotto* g) {
    const uint8_t* r = &g_main_ram[GROTTO_REC & (MAIN_RAM_SIZE - 1)];
    memset(g, 0, sizeof *g);
    uint32_t map = ram32(GROTTO_MAP) & 0xFFFFu;
    if (map < 0xA08Du || map > 0xA221u) return 0;
    g->seed = (uint16_t)(r[0] | r[1] << 8); g->rankbyte = r[2];
    g->type = r[4]; g->floors = r[5]; g->mrank = r[6]; g->boss = r[7]; g->level = r[0x19];
    if (!g->seed || g->type < 1 || g->type > 5 || !g->floors || g->floors > 30 || g->boss < 1 || g->boss > 12) return 0;
    g->rank = mod_rank_of(r[2]);
    for (int i = 0; i < 39 && r[0x1B + i]; i++) g->name[i] = (char)r[0x1B + i];
    g->ok = 1;
    return 1;
}

/* for the menu */
void mod_seed_info(ModSeed* s) {
    s->s32 = ram32(RNG32); s->s64 = (uint64_t)ram32(RNG64 + 4) << 32 | ram32(RNG64);
}

const char* mod_grotto_kind(int t) { static const char* const k[6] = { "?", "Caves", "Ruins", "Ice", "Water", "Fire" }; return t >= 0 && t < 6 ? k[t] : "?"; }
const char* mod_grotto_boss(int b) {
    static const char* const n[13] = { "?", "Equinox", "Nemean", "Shogum", "Trauminator", "Elusid", "Sir Sanguinus", "Atlas", "Hammibal", "Fowleye", "Excalipurr",
                                       "Tyrannosaurus Wrecks", "Greygnarl" };
    return b >= 0 && b < 13 ? n[b] : "?";
}
char mod_rank_letter(int r) { static const char l[13] = "?KJIHGFEDCBAS"; return r >= 1 && r <= 12 ? l[r] : '?'; }

/* The Krak Pot (ov006): fn 02153f24 works out the Alchemiracle chance in percent, with r0 = the pot object + 0x74. "Try your luck" asks it as soon as the ingredients in the pot
 * make a recipe (fn 0215fd60 looks the recipe up, 0 = none; the call at 0215ccc8) and again when the mix starts (0215cebc), where the roll follows: rand64(10000) % 100 < the chance
 * (0215cef0); the chance is kept at the object + 0x382. So the number is known while the ingredients are chosen. A mix with "Use a recipe" works none out.
 * wrap.txt wraps both functions to keep what they answered; it is the game's own number, so it is right whatever the ingredients and the party are. It counts only while the
 * ingredients make a recipe, and is forgotten when the overlay (overlay 6) is unloaded. Same overlay address on both ROMs. */
uint32_t lp_active_word(uint32_t addr);
void wrap_alchchance_orig(Cpu* c);
void wrap_alchmatch_orig(Cpu* c);
static int g_alch_have, g_alch_chance, g_alch_match; static uint32_t g_alch_obj;
void wrap_alchchance(Cpu* c) {
    wrap_alchchance_orig(c);
    g_alch_chance = (int)(int16_t)(c->r[0] & 0xFFFF); g_alch_have = 1;
}
void wrap_alchmatch(Cpu* c) {
    g_alch_obj = c->r[0];                                 /* (the pot object) */
    wrap_alchmatch_orig(c);
    g_alch_match = c->r[0] != 0;
}
int mod_alchemy_now(ModAlchemy* a) {
    a->ok = a->chance = 0;
    if (!((overlays_loaded_mask() >> 6) & 1)) { g_alch_have = g_alch_match = 0; return 0; }
    uint32_t st = g_main_ram[(g_alch_obj + 0x390u) & (MAIN_RAM_SIZE - 1)];   /* the pot's step: 102/103 = the ingredients make a recipe, on to the mix; back to choosing (1, 3) or idle (0): the chance is gone */
    if (!g_alch_match || st < 100 || st >= 150) return 0;   /* the ingredients in the pot make no recipe (yet): no chance */
    uint32_t patch = lp_active_word(0x0215CCC8u) | lp_active_word(0x0215CEBCu) | lp_active_word(0x0215E720u);   /* "Alchemiracle: every time / never": the call is replaced by mov r0,#100 / mov r0,#0 (only while its function runs, so ask the live patches) */
    if (patch == 0xE3A00064u || patch == 0xE3A00000u) { a->ok = 1; a->chance = patch == 0xE3A00064u ? 100 : 0; return 1; }
    if (!g_alch_have) return 0;
    a->ok = 1; a->chance = g_alch_chance < 0 ? 0 : g_alch_chance > 100 ? 100 : g_alch_chance;
    return 1;
}

/* The treasure maps in the bag (the save's data, in RAM): a count at 020F98CC (0..99) and the entries from 020F98CE, 0x1C bytes each: +0 status (9 new, 0xA discovered, 0xC cleared;
 * 0x11.. are the legacy bosses' maps; +0x20 while the map is being followed), +1 and +0xB the names of who found it and who cleared it, +0x15 the location, +0x16 the drops
 * found, +0x17 the byte the rank comes from, +0x18 a legacy boss's level, +0x1A the map's seed (u16). Read only. */
#define MAPS_COUNT 0x020F98CCu
#define MAPS_BASE 0x020F98CEu
void mod_maps_now(ModMaps* mm) {
    memset(mm, 0, sizeof *mm);
    uint32_t n = g_main_ram[MAPS_COUNT & (MAIN_RAM_SIZE - 1)];
    mm->total = (int)n;
    if (n > 99) return;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t* e = &g_main_ram[(MAPS_BASE + 0x1C * i) & (MAIN_RAM_SIZE - 1)];
        int st = e[0] & 0x1F;
        if (st != 9 && st != 0xA && st != 0xC) continue;
        int k = mm->n++;
        mm->m[k].idx = (int)i; mm->m[k].status = e[0]; mm->m[k].loc = e[0x15]; mm->m[k].fq = e[0x17]; mm->m[k].seed = (uint16_t)(e[0x1A] | e[0x1B] << 8);
    }
}
