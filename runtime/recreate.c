/* The character re-creator (recreate.h). A party member's look and name live in their character
 * record (at the same addresses in the USA and the European game: data after the code doesn't move):
 *   +0x03c  the name, the game's text (0x30 bytes, cleared after it)
 *   +0x488  the equipment, int16 items in the look order (torso, legs, face, hairstyle, arms, feet,
 *           head, weapon, shield, accessory): the face is item 9020-9033, the hairstyle 9000-9013
 *           (the creator's ten each, then four it doesn't offer; past them the part is missing)
 *   +0x49c  bit 0 a woman, bits 1-3 the skin (0-7), bits 4-7 the eyes (0-9)
 *   +0x49d  bits 0-3 the hair colour (0-9; 10 and up: a white blob; the four extra hairstyles have their own:
 *           0, else a white blob); bits 4-7 left as they are
 *   +0x4a0  the body's width, +0x4a2 its height (uint16, 1.0 = 4096)
 * Found by changing each on the field and looking (frame dumps), checked against asa-o's DQIX save
 * editor's labels and Exaltys's preview sheets (hair 40-53 and face 60-73 there = items 8960 + n).
 * The model is made again as transmog does it (transmog_refresh: the game's own forced rebuild). */
#include "recreate.h"
#include "research.h"
#include "transmog.h"
#include "session.h"
#include "cpu.h"
#include "nds.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GAMESTATE    0x020f33d8u      /* the same in the European ROM */
#define OBJ_CHARDATA 0x150u
#define REC_NAME     0x3cu
#define NAME_AREA    0x30u
#define REC_LOOK     0x194u           /* the look cache: 11 entries of 0x20, +0x10 the models (bits 0-9 a man's, 10-19 a woman's) */
#define REC_EQUIP    0x488u
#define EQ_FACE      (REC_EQUIP + 2 * 2)
#define EQ_HAIR      (REC_EQUIP + 3 * 2)
#define EQ_BODY      (REC_EQUIP + 0x14)
#define EQ_HAIRCOL   (REC_EQUIP + 0x15)
#define EQ_WIDTH     (REC_EQUIP + 0x18)
#define EQ_HEIGHT    (REC_EQUIP + 0x1a)
#define FACE_ITEM    9019             /* face n (1-14) = item 9019 + n */
#define HAIR_ITEM    8999             /* hairstyle n (1-14) = item 8999 + n */

static unsigned long long g_party_at = ~0ull;   /* the last frame the party was on the field */

static uint32_t member_record(int k) {
    if (k < 0 || k > 3) return 0;
    uint32_t obj = mem_read32(GAMESTATE + 8 + 4u * (uint32_t)k);
    if ((obj >> 24) != 0x02) return 0;
    uint32_t d = mem_read32(obj + OBJ_CHARDATA);
    return (d >> 24) == 0x02 ? d : 0;
}

static int part_model(uint32_t d, int k, int woman);
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

int recreate_read(int member, RcLook* out) {
    uint32_t d = member_record(member);
    if (!d) return 0;
    memset(out, 0, sizeof *out);
    uint8_t b = mem_read8(d + EQ_BODY), h = mem_read8(d + EQ_HAIRCOL);
    out->woman = b & 1;
    out->skin = (b >> 1) & 7;
    out->eye_colour = b >> 4;
    out->hair_colour = h & 15;
    out->face = (int16_t)mem_read16(d + EQ_FACE) - FACE_ITEM;
    out->hair = (int16_t)mem_read16(d + EQ_HAIR) - HAIR_ITEM;
    out->width = mem_read16(d + EQ_WIDTH);
    out->height = mem_read16(d + EQ_HEIGHT);
    for (int i = 0; i < RC_NAME_MAX; i++) { out->name[i] = mem_read8(d + REC_NAME + (uint32_t)i); if (!out->name[i]) break; }
    out->name[RC_NAME_MAX] = 0;
    return 1;
}

/* What the player can't change now, or NULL. */
const char* recreate_blocked(void) {
    if (session_requested()) return "Not while playing together: every player's game has to stay the same.";
    if (getenv("DQIX_INPUT_FILE") && !getenv("DQIX_RECREATE_IN_REPLAYS")) return "Not in a replay.";
    if (g_party_at == ~0ull || g_frame - g_party_at > 10) return "Only while walking around (not in a battle, a menu or a scene).";
    if (!member_record(0)) return "There is no party yet: load your adventure first.";
    return NULL;
}

/* a man's or a woman's model of look part k (0-10), from the game's own cache: 999 = none */
static int part_model(uint32_t d, int k, int woman) {
    uint32_t w = mem_read32(d + REC_LOOK + 0x20u * (uint32_t)k + 0x10);
    return woman ? (int)((w >> 10) & 0x3ff) : (int)(w & 0x3ff);
}
int recreate_gear_blocks(int member, int woman, char* why, int n) {
    /* the look cache's parts: 0 torso, 1 legs, 2 face, 3 hair, 4 arms, 5 feet, 6 head, 7 weapon, 8 shield, 9 accessory */
    static const int parts[] = { 0, 1, 4, 5, 6, 7, 8 };
    static const char* names[] = { "body armour", "leg armour", "arm armour", "footwear", "headgear", "weapon", "shield" };
    uint32_t d = member_record(member);
    if (!d) return 0;
    for (int i = 0; i < 7; i++)
        if (part_model(d, parts[i], !woman) != 999 && part_model(d, parts[i], woman) == 999) {
            snprintf(why, (size_t)n, "The %s worn can't be worn by a %s. Take it off first (Equip), then try again.", names[i], woman ? "woman" : "man");
            return 1;
        }
    return 0;
}

/* Faces 9020-9029 and hairstyles 9000-9009 have a man's and a woman's model; of the extras (9030-9033,
 * 9010-9013) the first is a man's only, the other three a woman's only: on the other body none is drawn. */
int recreate_fits(int woman, int n) { return n >= 1 && n <= RC_CREATOR ? 1 : n == RC_CREATOR + 1 ? !woman : n > RC_CREATOR + 1 && n <= RC_FACES ? woman : 0; }
int recreate_fix(int woman, int n) {
    if (recreate_fits(woman, n)) return n;
    if (n > RC_CREATOR) return woman ? RC_CREATOR + 2 : RC_CREATOR + 1;
    return 1;
}
int recreate_choices(int woman, int* out) {
    int k = 0;
    for (int n = 1; n <= RC_FACES; n++) if (recreate_fits(woman, n)) out[k++] = n;
    return k;
}

static int name_char_ok(uint8_t c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ' || c == '.' || c == '-' || c == '\'';
}
int recreate_name_ok(const uint8_t* name) {
    int n = 0;
    for (; name[n]; n++) if (n >= RC_NAME_MAX || !name_char_ok(name[n])) return 0;
    return n > 0 && name[0] != ' ';
}

/* The look as it was when the member was first changed (recreate_undo), per member. */
static struct { int on; uint8_t equip[0x20]; uint8_t name[NAME_AREA]; } g_undo[4];
static void keep_undo(int k, uint32_t d) {
    if (g_undo[k].on) return;
    for (uint32_t i = 0; i < 0x20; i++) g_undo[k].equip[i] = mem_read8(d + REC_EQUIP + i);
    for (uint32_t i = 0; i < NAME_AREA; i++) g_undo[k].name[i] = mem_read8(d + REC_NAME + i);
    g_undo[k].on = 1;
}

int recreate_write(int member, const RcLook* l) {
    uint32_t d = member_record(member);
    if (!d || recreate_blocked()) return 0;
    RcLook now; recreate_read(member, &now);
    char why[160];
    if (l->woman != now.woman && recreate_gear_blocks(member, l->woman, why, sizeof why)) return 0;
    keep_undo(member, d);
    uint8_t h = mem_read8(d + EQ_HAIRCOL);
    uint8_t b = (uint8_t)((l->woman & 1) | (clampi(l->skin, 0, RC_SKINS - 1) << 1) | (clampi(l->eye_colour, 0, RC_EYES - 1) << 4));
    int woman = l->woman & 1;
    int face = recreate_fix(woman, clampi(l->face, 1, RC_FACES)), hair = recreate_fix(woman, clampi(l->hair, 1, RC_HAIRS));
    int colour = hair > RC_CREATOR ? 0 : clampi(l->hair_colour, 0, RC_HAIR_COLOURS - 1);   /* the extras: their own colours (others: a white blob) */
    h = (uint8_t)((h & 0xf0) | colour);
    mem_write8(d + EQ_BODY, b);
    mem_write8(d + EQ_HAIRCOL, h);
    mem_write16(d + EQ_FACE, (uint16_t)(FACE_ITEM + face));
    mem_write16(d + EQ_HAIR, (uint16_t)(HAIR_ITEM + hair));
    mem_write16(d + EQ_WIDTH, (uint16_t)clampi(l->width, RC_BODY_MIN, RC_BODY_MAX));
    mem_write16(d + EQ_HEIGHT, (uint16_t)clampi(l->height, RC_BODY_MIN, RC_BODY_MAX));
    if (memcmp(l->name, now.name, sizeof now.name) && recreate_name_ok(l->name)) {
        for (uint32_t i = 0; i < NAME_AREA; i++) mem_write8(d + REC_NAME + i, 0);
        for (uint32_t i = 0; l->name[i]; i++) mem_write8(d + REC_NAME + i, l->name[i]);
    }
    transmog_refresh();
    research_note("recreate_change");
    return 1;
}

int recreate_undo(int member) {
    uint32_t d = member_record(member);
    if (member < 0 || member > 3 || !g_undo[member].on || !d || recreate_blocked()) return 0;
    for (uint32_t i = 0; i < 0x20; i++) mem_write8(d + REC_EQUIP + i, g_undo[member].equip[i]);
    for (uint32_t i = 0; i < NAME_AREA; i++) mem_write8(d + REC_NAME + i, g_undo[member].name[i]);
    g_undo[member].on = 0;
    transmog_refresh();
    return 1;
}
int recreate_can_undo(int member) { return member >= 0 && member <= 3 && g_undo[member].on; }

/* (test) DQIX_RECREATE_POKE=frame:member:offset:bytes:value[,...]: a byte, halfword or word of a
 * party member's record changed at the first field frame from that frame on, the models made again */
static void test_pokes(void) {
    static int n = -1; static unsigned long long fr[16]; static unsigned mb[16], off[16], len[16], val[16]; static int done[16];
    if (n < 0) {
        n = 0; const char* e = getenv("DQIX_RECREATE_POKE");
        while (e && *e && n < 16) {
            if (sscanf(e, "%llu:%u:%x:%u:%x", &fr[n], &mb[n], &off[n], &len[n], &val[n]) == 5) n++;
            e = strchr(e, ','); if (e) e++;
        }
    }
    int any = 0;
    for (int i = 0; i < n; i++) {
        if (done[i] || g_frame < (unsigned long long)fr[i]) continue;
        done[i] = 1;
        uint32_t d = member_record((int)mb[i]);
        if (!d) { fprintf(stderr, "recreate: poke f%llu: no member %u\n", (unsigned long long)g_frame, mb[i]); continue; }
        uint32_t a = d + off[i];
        if (len[i] == 1) mem_write8(a, (uint8_t)val[i]); else if (len[i] == 2) mem_write16(a, (uint16_t)val[i]); else mem_write32(a, val[i]);
        fprintf(stderr, "recreate: poke f%llu member %u +%x = %x\n", (unsigned long long)g_frame, mb[i], off[i], val[i]);
        any = 1;
    }
    if (any) transmog_refresh();
}

/* (test) DQIX_RECREATE_TEST=frame:member:face:hair:haircolour:eyes:skin:woman[:name]: recreate_write at
 * that frame (the menu's way), its result in the log */
static void test_write(void) {
    static int state = -1; static unsigned long long fr; static int v[7]; static char nm[RC_NAME_MAX + 1];
    if (state < 0) {
        state = 0; const char* e = getenv("DQIX_RECREATE_TEST");
        if (e && sscanf(e, "%llu:%d:%d:%d:%d:%d:%d:%d", &fr, &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6]) == 8) {
            state = 1;
            const char* p = e; for (int k = 0; k < 8 && p; k++) { p = strchr(p, ':'); if (p) p++; }
            if (p) snprintf(nm, sizeof nm, "%s", p);
        }
    }
    if (state != 1 || g_frame < fr) return;
    state = 2;
    RcLook l;
    if (!recreate_read(v[0], &l)) { fprintf(stderr, "recreate: test: no member %d\n", v[0]); return; }
    l.face = v[1]; l.hair = v[2]; l.hair_colour = v[3]; l.eye_colour = v[4]; l.skin = v[5]; l.woman = v[6];
    if (nm[0]) { memset(l.name, 0, sizeof l.name); memcpy(l.name, nm, strlen(nm)); }
    const char* b = recreate_blocked();
    int ok = recreate_write(v[0], &l);
    RcLook a; recreate_read(v[0], &a);
    fprintf(stderr, "recreate: test f%llu member %d -> %s%s (now face %d hair %d colour %d eyes %d skin %d woman %d name \"%s\")\n",
            (unsigned long long)g_frame, v[0], ok ? "written" : "not written: ", ok ? "" : b ? b : "(gear)",
            a.face, a.hair, a.hair_colour, a.eye_colour, a.skin, a.woman, (const char*)a.name);
}

/* (test) DQIX_RECREATE_SCAN=member:offset:from:to: from frame 1800, every 120 frames the next item (from..to)
 * at that equipment offset (0x48c face, 0x48e hair), the models made again; 100 frames later the look
 * cache's models for parts 2-4 (a man's / a woman's) and the object count of the member logged */
static void test_scan(void) {
    static int on = -1; static unsigned mb, off; static int from, to;
    if (on < 0) { on = 0; const char* e = getenv("DQIX_RECREATE_SCAN"); if (e && sscanf(e, "%u:%x:%d:%d", &mb, &off, &from, &to) == 4) on = 1; }
    if (!on || g_frame < 1800) return;
    unsigned long long t = g_frame - 1800; int step = (int)(t / 120), ph = (int)(t % 120);
    if (from + step > to) return;
    uint32_t d = member_record((int)mb); if (!d) return;
    static int wrote = -1, logged = -1;
    if (ph < 20 && wrote != step) { wrote = step; mem_write16(d + off, (uint16_t)(from + step)); transmog_refresh(); }
    if (ph >= 100 && logged != step) {
        logged = step;
        fprintf(stderr, "scan item %d woman %d:", from + step, mem_read8(d + EQ_BODY) & 1);
        for (int k = 2; k <= 4; k++) fprintf(stderr, " part%d man %d woman %d", k, part_model(d, k, 0), part_model(d, k, 1));
        fprintf(stderr, "\n");
    }
}

/* (test) DQIX_RECREATE_PARTS=frame:member: the look cache's models (a man's / a woman's) logged then */
static void test_parts(void) {
    static int on = -1; static unsigned long long at; static int mb;
    if (on < 0) { on = 0; const char* e = getenv("DQIX_RECREATE_PARTS"); if (e && sscanf(e, "%llu:%d", &at, &mb) == 2) on = 1; }
    if (on != 1 || g_frame < at) return;
    on = 2;
    uint32_t d = member_record(mb); if (!d) return;
    fprintf(stderr, "recreate: parts of member %d:", mb);
    for (int k = 0; k < 10; k++) fprintf(stderr, " %d=%d/%d", k, part_model(d, k, 0), part_model(d, k, 1));
    fprintf(stderr, "\n");
}

void recreate_frame(void) {
    g_party_at = g_frame;
    test_parts();
    test_pokes();
    test_write();
    test_scan();
}
