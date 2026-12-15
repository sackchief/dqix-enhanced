/* Trade: a last entry in the game's own Misc. menu (X on the field: Items, Equip, ... Misc.: Heal All, Tactics, ..., Quick Save, Trade).
 *
 * The Misc. list is made from a list of entry numbers (func_ov002_02156080: the numbers 0..8 the game knows, some left out, written to
 * a list and a count). Every caller of it works with that list alone: the menu that is drawn (func_ov002_0215f4e8, one line of text
 * "<N=index>name</N>" for each entry, the name from message 0xFA1 + number), the window's height (0215be90), the help text of the entry
 * under the cursor (0215f644: message 0xFB4 + number), the cursor (02162114) and the choice (02166324: a jump table over 0..8; any other
 * number does nothing). So the list gets one more number, 9, and the lines that would come from the game's messages for it are written
 * here. The game's messages have no text for 9, so the name and the help text are put into the menu's own text buffers: the same
 * "<N=..>" line the game would have written, and the same append the game does (func_02042058 is sprintf(buffer + strlen(buffer), text)).
 * A choice of 9 is the player picking Trade: trade_choose() (the window's list of the other players and of the bag).
 *
 * Overlay 2 sits at the same addresses on the European ROM, the main code's functions are hooked through wrap.txt (moved by the build).
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu.h"
#include "nds.h"
#include "air.h"
#include "session.h"
#include "mod_ui.h"
#include "transmog.h"
#include "trade.h"

/* the game's memory as the game sees it (the lists are on a stack, which need not be in main RAM) */
static uint16_t r16(uint32_t a) { return mem_read16(a); }
static void w16(uint32_t a, uint16_t v) { mem_write16(a, v); }
static int in_ram(uint32_t a) { return a >= 0x02000000u && a < 0x02000000u + MAIN_RAM_SIZE; }      /* (the menu's own buffers are: main RAM) */

#define TRADE_ENTRY 9                                   /* the number of the new entry in the Misc. list (the game's are 0..8) */
#define LR_BUILD_NAME   0x0215F5F4u                     /* return address of the game's call that adds an entry's line (0215f4e8) */
#define LR_BUILD_HELP   0x0215F69Cu                     /* ... of the append of the help text (0215f644) */
#define LR_HELP_LIST    0x0215F664u                     /* ... of the help text's call to the list */
#define LR_CHOICE_LIST  0x02166328u                     /* ... of the choice's call to the list (02166324) */
#define MENU_CURSOR     0x1BFEu                         /* the menu object's cursor (an index into the list), at object + 0x1b00 + 0xfe */

static uint32_t g_help_obj, g_help_list;                /* the help text's list, kept until the append that follows */

/* the end of the text in a buffer of the game, and the text put after it; the length now, as the game's functions return it */
static uint32_t guest_append(uint32_t buf, const char* s) {
    if (!in_ram(buf)) return 0;
    uint32_t n = 0;
    while (mem_read8(buf + n)) n++;
    for (size_t i = 0; s[i]; i++) mem_write8(buf + n + (uint32_t)i, (uint8_t)s[i]);
    uint32_t end = n + (uint32_t)strlen(s);
    mem_write8(buf + end, 0);
    return end;
}

/* func_ov002_02156080(menu, list, count): the Misc. entries that apply now */
void wrap_tradelist_orig(Cpu* c);
void wrap_tradelist(Cpu* c) {
    uint32_t lr = c->r[14], obj = c->r[0], list = c->r[1], count = c->r[2];
    wrap_tradelist_orig(c);
    if (!list || !count) return;
    int n = (int16_t)r16(count);
    if (n < 0 || n > 8) return;                         /* the callers' lists hold nine */
    w16(list + 2u * (uint32_t)n, TRADE_ENTRY);
    w16(count, (uint16_t)(n + 1));
    if (lr == LR_HELP_LIST) { g_help_obj = obj; g_help_list = list; }
    if (lr == LR_CHOICE_LIST) {          /* the player chose: A on the entry under the cursor */
        int at = (int16_t)r16(obj + 0x1B00u + 0xFEu);
        if (at >= 0 && at <= n && r16(list + 2u * (uint32_t)at) == TRADE_ENTRY) trade_choose();
    }
}

/* func_02041b70(buffer, index, name): adds "<N=index>name</N>" to the menu's text */
void wrap_listadd_orig(Cpu* c);
void wrap_listadd(Cpu* c) {
    if (c->r[14] == LR_BUILD_NAME && c->r[8] == TRADE_ENTRY) {
        char line[48];
        snprintf(line, sizeof line, "<N=%u>Trade</N>", c->r[1]);
        c->r[0] = guest_append(c->r[0], line);
        return;
    }
    wrap_listadd_orig(c);
}

/* func_02042058(buffer, text): appends the text to the buffer; here the help text of the entry under the cursor */
void wrap_textadd_orig(Cpu* c);
void wrap_textadd(Cpu* c) {
    if (c->r[14] == LR_BUILD_HELP && g_help_obj && g_help_list) {
        int at = (int16_t)r16(g_help_obj + 0x1B00u + 0xFEu);
        if (at >= 0 && at <= 8 && r16(g_help_list + 2u * (uint32_t)at) == TRADE_ENTRY) {
            c->r[0] = guest_append(c->r[0], "Trade items and gear with the other players in your world.");
            return;
        }
    }
    wrap_textadd_orig(c);
}


/* ================================================================ the trade itself
 *
 * Every PC of a session runs every player's console, and a console only ever gets the input of its own player, so a trade between two
 * players is made of words in their two input streams (mod_cheats.c carries 16 bits a frame in them, the same for every PC). A message
 * of type 6 has three words:  op<<12 | a<<8 | b,  the item number,  a number that tells one offer from the next.
 *   OFFER   (a: to, b: how many)   a player offers some of one item to another
 *   ACCEPT  (a: from)              the other takes it: the offering console's bag gives it up now
 *   CONFIRM (b: 1 given, 0 not)    the offering player says it was given; only then does the other console's bag take it in
 *   CANCEL                         the offering player takes the offer back
 *   DECLINE (a: from)              the other says no
 * Every copy of every console reads every console's word of the frame (air_input_get: it waits until it is there, so the answer does not
 * depend on timing) and keeps the same table of open offers; each console's bag is changed only by the copies of that console, in the frame
 * the word is read. A player's own program sends the words (mod_cheats_post, as the cheats do) and sends CONFIRM when its console has given.
 * Nothing the game keeps apart (the equipment worn, the important items) can be offered: only what lies in the bag's own lists, never the
 * list of important items; a message that asks for anything else is ignored by every copy alike.
 */
#define TR_TYPE 6
enum { OP_OFFER = 1, OP_ACCEPT, OP_CONFIRM, OP_CANCEL, OP_DECLINE };
#define TR_NCON 4
#define TR_MAXN 99
#define TR_ACCEPT_WAIT 1800            /* frames the offerer has to confirm (30 s) */
#define TR_OFFER_LIFE  36000           /* frames an offer stays open (10 min) */

/* the bag: u16 item numbers then u8 numbers, 0xFFFF / 0 for a free slot (the game leaves holes) */
static const struct { uint32_t ids; int n; } SEC[] = {
    { 0x020F5DE8u, 152 }, { 0x020F5FB0u, 272 }, { 0x020F62E0u, 48 }, { 0x020F6370u, 192 }, { 0x020F65B0u, 96 },
    { 0x020F66D0u, 144 }, { 0x020F6880u, 80 }, { 0x020F6970u, 112 }, { 0x020F6AC0u, 64 }, { 0x020F6BECu, 94 } };
#define SEC_N 9                        /* the lists that can be traded: everyday items, weapons, shields, torso, legs, head, arms, feet, accessories */
#define SEC_KEY 9                      /* the list of important items (Items > Important Items): never */

static uint8_t ram8(uint32_t a) { return g_main_ram[a & (MAIN_RAM_SIZE - 1)]; }
static uint16_t ram16(uint32_t a) { uint16_t v; memcpy(&v, &g_main_ram[a & (MAIN_RAM_SIZE - 1)], 2); return v; }
static void put8(uint32_t a, uint8_t v) { g_main_ram[a & (MAIN_RAM_SIZE - 1)] = v; }
static void put16(uint32_t a, uint16_t v) { memcpy(&g_main_ram[a & (MAIN_RAM_SIZE - 1)], &v, 2); }
static uint32_t cnt_at(int s, int i) { return SEC[s].ids + 2u * (uint32_t)SEC[s].n + (uint32_t)i; }

/* which list an item number is kept in (its thousands), or -1 */
static int sec_of(int id) {
    switch (id / 1000) {
    case 22: return 0;
    case 19: case 20: return 1;
    case 21: return 2;
    case 13: return 3;
    case 16: return 4;
    case 12: return 5;
    case 15: return 6;
    case 17: return 7;
    case 18: return 8;
    }
    return -1;
}
static int is_key_item(int id) {
    for (int i = 0; i < SEC[SEC_KEY].n; i++) if (ram16(SEC[SEC_KEY].ids + 2u * (uint32_t)i) == id && ram8(cnt_at(SEC_KEY, i))) return 1;
    return 0;
}
static int tradable(int id) { return id > 0 && id < 0xFFFF && sec_of(id) >= 0 && !is_key_item(id); }
static int bag_count(int id) {
    int s = sec_of(id), n = 0;
    if (s < 0) return 0;
    for (int i = 0; i < SEC[s].n; i++) if (ram16(SEC[s].ids + 2u * (uint32_t)i) == id) n += ram8(cnt_at(s, i));
    return n;
}
static int bag_room(int id, int n) {
    int s = sec_of(id), room = 0;
    if (s < 0) return 0;
    for (int i = 0; i < SEC[s].n; i++) {
        int c = ram8(cnt_at(s, i));
        if (!c) room += TR_MAXN;
        else if (ram16(SEC[s].ids + 2u * (uint32_t)i) == id) room += TR_MAXN - c;
    }
    return room >= n;
}
static int bag_take(int id, int n) {
    int s = sec_of(id);
    if (s < 0 || n < 1 || bag_count(id) < n) return 0;
    for (int i = SEC[s].n - 1; i >= 0 && n > 0; i--) {              /* the last slots first: a stack that was started is kept */
        if (ram16(SEC[s].ids + 2u * (uint32_t)i) != id) continue;
        int c = ram8(cnt_at(s, i)), t = c < n ? c : n;
        if (!c) continue;
        put8(cnt_at(s, i), (uint8_t)(c - t)); n -= t;
        if (c == t) put16(SEC[s].ids + 2u * (uint32_t)i, 0xFFFF);
    }
    return 1;
}
static int bag_add(int id, int n) {
    int s = sec_of(id);
    if (s < 0 || n < 1 || !bag_room(id, n)) return 0;
    for (int i = 0; i < SEC[s].n && n > 0; i++) {                    /* a started stack first */
        int c = ram8(cnt_at(s, i));
        if (!c || ram16(SEC[s].ids + 2u * (uint32_t)i) != id) continue;
        int t = TR_MAXN - c; if (t > n) t = n;
        put8(cnt_at(s, i), (uint8_t)(c + t)); n -= t;
    }
    for (int i = 0; i < SEC[s].n && n > 0; i++) {
        if (ram8(cnt_at(s, i))) continue;
        int t = n < TR_MAXN ? n : TR_MAXN;
        put16(SEC[s].ids + 2u * (uint32_t)i, (uint16_t)id); put8(cnt_at(s, i), (uint8_t)t); n -= t;
    }
    return 1;
}

/* ---- the table of offers: the same in every copy of every console */
typedef struct { uint8_t state, to, count; uint16_t item, seq; uint64_t at; } Offer;     /* state: 0 none, 1 offered, 2 accepted (waiting for CONFIRM) */
static Offer g_off[TR_NCON];
typedef struct { int type, len, got; uint16_t w[4]; } Asm;
static Asm g_asm[TR_NCON];
static int g_me = -1, g_n;
static uint8_t g_ended[TR_NCON];                    /* a console that left (its input says so at one frame, and nothing after it): never read again */
typedef struct { int pending; uint16_t seq; uint8_t from, to, ok; } Confirm;
static Confirm g_conf;                 /* this console gave (or could not): its program sends CONFIRM */
typedef struct { uint16_t item; uint8_t count, from; } Take;
static Take g_take[8]; static int g_ntake;           /* items coming in, waiting for a free moment and room */
typedef struct { int kind; uint8_t who, count; uint16_t item; } Note;
static Note g_notes[16]; static unsigned g_note_w, g_note_r;   /* for this player: what happened (kind: 1 offered to me, 2 given, 3 received, 4 declined, 5 cancelled, 6 could not) */

static void note(int kind, int who, int item, int count) {
    Note* n = &g_notes[g_note_w++ % 16];
    n->kind = kind; n->who = (uint8_t)who; n->item = (uint16_t)item; n->count = (uint8_t)count;
}

/* a battle is on: the party's records (0x020F54B4, the next ones 0x964 lower) hold a battle copy at +0x58 / +0x5C while it lasts. (The battle
 * overlay says nothing: in a grotto it stays loaded all the time.) */
static int in_battle(void) {
    for (uint32_t i = 0; i < 4; i++) { uint32_t rec = 0x020F54B4u - i * 0x964u; if (ram16(rec + 0x58u) || ram16(rec + 0x5Cu)) return 1; }
    return 0;
}
static int human(void) { return !session_hidden() && !rt_hosted(); }
#define TLOG(...) do { if (human() && getenv("DQIX_MODLOG")) fprintf(stderr, __VA_ARGS__); } while (0)
static void send_words(int op, int a, int b, int item, int seq);

static void handle(int k, const uint16_t* w) {
    int op = w[0] >> 12, a = (w[0] >> 8) & 15, b = w[0] & 255, item = w[1], seq = w[2];
    if (k < 0 || k >= TR_NCON || k >= g_n) return;
    Offer* o = &g_off[k];
    switch (op) {
    case OP_OFFER:
        if (o->state || a >= g_n || a == k || b < 1 || b > TR_MAXN || !tradable(item)) {
            if (g_me == k && !o->state && !(a >= g_n || a == k || b < 1 || b > TR_MAXN)) note(6, a, item, b);
            return;
        }
        if (g_me == k && bag_count(item) < b) { note(6, a, item, b); return; }       /* (every copy of this console says the same) */
        o->state = 1; o->to = (uint8_t)a; o->count = (uint8_t)b; o->item = (uint16_t)item; o->seq = (uint16_t)seq; o->at = g_frame;
        if (g_me == a) note(1, k, item, b);
        break;
    case OP_CANCEL:
        if (o->state == 1 && o->seq == seq) { if (g_me == o->to) note(5, k, o->item, o->count); o->state = 0; }
        break;
    case OP_DECLINE: {                                         /* k is the one it was offered to */
        if (a >= g_n) return;
        Offer* p = &g_off[a];
        if (p->state == 1 && p->to == k && p->seq == seq) { if (g_me == a) note(4, k, p->item, p->count); p->state = 0; }
        break;
    }
    case OP_ACCEPT: {
        if (a >= g_n) return;
        Offer* p = &g_off[a];
        if (p->state != 1 || p->to != k || p->seq != seq) return;
        p->state = 2; p->at = g_frame;
        if (g_me == a) {                                       /* the offering console gives it up now (all or nothing) */
            int ok = !in_battle() && tradable(p->item) && bag_take(p->item, p->count);
            g_conf.pending = 1; g_conf.seq = p->seq; g_conf.from = (uint8_t)a; g_conf.to = p->to; g_conf.ok = (uint8_t)ok;
            if (ok) note(2, k, p->item, p->count); else note(6, k, p->item, p->count);
            TLOG("mod: trade gave %d x %d to console %d: %s (frame %llu)\n", p->count, p->item, k, ok ? "done" : "refused", (unsigned long long)g_frame);
        }
        break;
    }
    case OP_CONFIRM:
        if (o->state != 2 || o->seq != seq) return;
        TLOG("mod: trade confirmed by console %d: %s (frame %llu)\n", k, b ? "given" : "not given", (unsigned long long)g_frame);
        if (b && g_me == o->to && tradable(o->item)) {
            if (g_ntake < 8) { g_take[g_ntake].item = o->item; g_take[g_ntake].count = o->count; g_take[g_ntake].from = (uint8_t)k; g_ntake++; }
        } else if (!b && g_me == o->to) note(6, k, o->item, o->count);
        o->state = 0;
        break;
    }
}

static void feed(int k, uint16_t w) {
    Asm* a = &g_asm[k];
    if (!a->type) {
        int t = w >> 12;
        if (t < 1 || t > TR_TYPE) return;                      /* not a header: skip it (mod_cheats.c reads the other types) */
        a->type = t; a->len = w & 0xFFF; a->got = 0;
        if (!a->len) a->type = 0;
        return;
    }
    if (a->type == TR_TYPE && a->got < 4) a->w[a->got] = w;
    if (++a->got == a->len) {
        if (a->type == TR_TYPE && a->len == 3) handle(k, a->w);
        a->type = 0;
    }
}

/* A console left at this frame (every copy of every console reads the same frame): its offers end, and what it had been promised is
 * not waited for. An offer of ours that this console had accepted but not yet confirmed (its program left before the CONFIRM) is
 * given back to us. */
static void console_left(int k) {
    g_ended[k] = 1;
    memset(&g_asm[k], 0, sizeof g_asm[k]);
    g_off[k].state = 0;
    for (int j = 0; j < g_n; j++) {
        Offer* o = &g_off[j];
        if (!o->state || o->to != k) continue;
        if (o->state == 2 && g_me == j && g_ntake < 8) { g_take[g_ntake].item = o->item; g_take[g_ntake].count = o->count; g_take[g_ntake].from = (uint8_t)j; g_ntake++; }
        o->state = 0;
    }
}

/* mod_cheats.c, every frame of every copy of every console: `own` is this console's input of the frame */
void trade_frame(uint32_t own) {
    static uint64_t last;
    if (g_frame < last) g_ntake = 0;                                   /* the game started again: what waited was for another game */
    last = g_frame;
    if (g_ntake && !in_battle()) {                                     /* what came in goes into the bag when there is room (not in a battle), session or not */
        for (int i = 0; i < g_ntake; ) {
            if (bag_add(g_take[i].item, g_take[i].count)) { TLOG("mod: trade got %d x %d from console %d (frame %llu)\n", g_take[i].count, g_take[i].item, g_take[i].from, (unsigned long long)g_frame); note(3, g_take[i].from, g_take[i].item, g_take[i].count); memmove(&g_take[i], &g_take[i + 1], sizeof(Take) * (size_t)(g_ntake - i - 1)); g_ntake--; }
            else i++;
        }
    }
    if (!session_running() || !air_active()) { if (g_me >= 0) { memset(g_off, 0, sizeof g_off); memset(g_asm, 0, sizeof g_asm); memset(g_ended, 0, sizeof g_ended); g_me = -1; } return; }
    if (g_me < 0) { g_me = air_index(); g_n = air_count(); if (g_n > TR_NCON) g_n = TR_NCON; }
    for (int k = 0; k < g_n; k++) {
        if (g_ended[k]) continue;
        uint32_t v = k == g_me ? own : air_input_get(k, g_frame);        /* (waits for the frame: after the last one of a console that left it never comes) */
        if (v == AIR_INPUT_END) { console_left(k); continue; }
        if (v & (1u << 30)) feed(k, (uint16_t)(v >> 14));
    }
    for (int k = 0; k < g_n; k++)                                      /* an offer that nobody finished does not stay for ever */
        if (g_off[k].state && g_frame - g_off[k].at > (g_off[k].state == 2 ? TR_ACCEPT_WAIT : TR_OFFER_LIFE)) g_off[k].state = 0;
    if (g_conf.pending && human()) { g_conf.pending = 0; send_words(OP_CONFIRM, g_conf.to, g_conf.ok, g_off[g_conf.from].item, g_conf.seq); }   /* only this player's own program sends */
}

/* ================================================================ the player's side: the lists in the in-game menu */
static int g_want;
void trade_choose(void) { g_want = 1; if (getenv("DQIX_MODLOG")) fprintf(stderr, "trade: chosen in the Misc. menu\n"); }

enum { W_NONE, W_MAIN, W_PICK, W_COUNT, W_ASK, W_REPLY, W_INFO };
static int g_wait, g_target;                                       /* what the menu waits for; the player an offer goes to */
typedef struct { int id, count; } BagRow;
static BagRow* g_rows; static int g_nrows, g_pick_item, g_pick_count;
static char** g_txt; static char** g_right; static int g_ntxt;   /* the strings of the list shown */
static int g_kind[40], g_arg[40];
static unsigned g_seq;

static void txt_free(void) {
    for (int i = 0; i < g_ntxt; i++) { free(g_txt[i]); free(g_right[i]); }
    free(g_txt); free(g_right); g_txt = g_right = NULL; g_ntxt = 0;
}
static int txt_add(const char* a, const char* b) {
    char** t = realloc(g_txt, sizeof *t * (size_t)(g_ntxt + 1)); if (!t) return 0; g_txt = t;
    char** r = realloc(g_right, sizeof *r * (size_t)(g_ntxt + 1)); if (!r) return 0; g_right = r;
    g_txt[g_ntxt] = strdup(a); g_right[g_ntxt] = strdup(b ? b : ""); g_ntxt++;
    return 1;
}
static const char* iname(int id, char* buf, size_t n) { if (!item_name_get(id, buf, n)) snprintf(buf, n, "Item %d", id); return buf; }
static void send_words(int op, int a, int b, int item, int seq) {
    uint16_t w[4] = { (uint16_t)(TR_TYPE << 12 | 3), (uint16_t)(op << 12 | (a & 15) << 8 | (b & 255)), (uint16_t)item, (uint16_t)seq };
    int mod_cheats_post(const uint16_t* w, int n);
    mod_cheats_post(w, 4);
}
static void done(const ModUi* ui) {                                 /* the player is through: the menu goes away */
    g_wait = W_NONE; txt_free();
    if (ui->menu_close) ui->menu_close();
}
static void info(const ModUi* ui, const char* title, const char* text) {
    static const char* const ok[] = { "OK" };
    ui->menu_open(); ui->dialog(title, text, ok, 1, 0, 0); g_wait = W_INFO;
}

/* the things in the bag that can be offered */
static void bag_rows(void) {
    free(g_rows); g_rows = NULL; g_nrows = 0; int cap = 0;
    for (int s = 0; s < SEC_N; s++)
        for (int i = 0; i < SEC[s].n; i++) {
            int c = ram8(cnt_at(s, i)), id = ram16(SEC[s].ids + 2u * (uint32_t)i);
            if (!c || id == 0xFFFF || !tradable(id)) continue;
            if (g_nrows == cap) { cap = cap ? cap * 2 : 64; BagRow* r = realloc(g_rows, sizeof *r * (size_t)cap); if (!r) return; g_rows = r; }
            g_rows[g_nrows].id = id; g_rows[g_nrows].count = c; g_nrows++;
        }
}

static void show_main(const ModUi* ui) {
    SessionInfo si; session_info(&si);
    txt_free(); int n = 0; char a[160], b[80], nm[80];
    for (int k = 0; k < g_n && n < 38; k++) {
        if (k == g_me) continue;
        Offer* o = &g_off[k];
        if (o->state == 1 && o->to == g_me) {
            snprintf(a, sizeof a, "%s offers you something", si.names[k][0] ? si.names[k] : "A player");
            snprintf(b, sizeof b, "%dx %s", o->count, iname(o->item, nm, sizeof nm));
            txt_add(a, b); g_kind[n] = 3; g_arg[n++] = k;
        }
    }
    if (g_off[g_me].state == 1) {
        int k = g_off[g_me].to;
        snprintf(a, sizeof a, "Take back the offer to %s", si.names[k][0] ? si.names[k] : "the player");
        snprintf(b, sizeof b, "%dx %s", g_off[g_me].count, iname(g_off[g_me].item, nm, sizeof nm));
        txt_add(a, b); g_kind[n] = 2; g_arg[n++] = k;
    } else if (g_off[g_me].state == 2) { txt_add("A trade is going through...", ""); g_kind[n] = 0; g_arg[n++] = 0; }
    else for (int k = 0; k < g_n && n < 38; k++) {
        if (k == g_me || si.gone[k]) continue;
        snprintf(a, sizeof a, "Offer an item to %s", si.names[k][0] ? si.names[k] : "a player");
        txt_add(a, ""); g_kind[n] = 1; g_arg[n++] = k;
    }
    ui->menu_open();
    ui->list("Trade", (const char* const*)g_txt, (const char* const*)g_right, n, 0, "Items and gear in your bag; important items can't be traded.");
    g_wait = W_MAIN;
}

static void show_pick(const ModUi* ui) {
    bag_rows(); txt_free();
    if (!g_nrows) { info(ui, "Trade", "There is nothing in your bag that can be traded."); return; }
    char nm[80], r[16];
    for (int i = 0; i < g_nrows; i++) { snprintf(r, sizeof r, "x%d", g_rows[i].count); txt_add(iname(g_rows[i].id, nm, sizeof nm), r); }
    ui->menu_open();
    ui->list("Offer which item?", (const char* const*)g_txt, (const char* const*)g_right, g_nrows, 0, "Everyday items, weapons and armour in your bag.");
    g_wait = W_PICK;
}

static void ask_offer(const ModUi* ui) {
    static const char* const b[] = { "Offer", "Back" };
    SessionInfo si; session_info(&si); char t[240], nm[80];
    snprintf(t, sizeof t, "Offer %dx %s to %s? The offer stays open until they answer or you take it back.", g_pick_count, iname(g_pick_item, nm, sizeof nm),
             si.names[g_target][0] ? si.names[g_target] : "the player");
    ui->menu_open(); ui->dialog("Trade", t, b, 2, 0, 1); g_wait = W_ASK;
}

/* called every frame of the window (frontend_sdl.c): notices, and what the player does in the menu */
void trade_ui_tick(const ModUi* ui, void (*toast)(const char* title, const char* text)) {
    if (!human()) return;
    if (g_wait != W_NONE && (g_me < 0 || g_me >= g_n || !session_running())) { done(ui); return; }      /* the session ended under an open list: g_off[g_me] would be nothing */
    char t[240], a[80], nm[80]; SessionInfo si; session_info(&si);
    while (g_note_r != g_note_w) {                                  /* what happened */
        Note n = g_notes[g_note_r++ % 16]; if (g_note_w - g_note_r > 16) g_note_r = g_note_w - 16;
        const char* who = n.who < SESSION_MAX && si.names[n.who][0] ? si.names[n.who] : "A player";
        iname(n.item, nm, sizeof nm);
        switch (n.kind) {
        case 1: snprintf(t, sizeof t, "%s offers you %dx %s. Misc. > Trade", who, n.count, nm); break;
        case 2: snprintf(t, sizeof t, "You gave %dx %s to %s", n.count, nm, who); break;
        case 3: snprintf(t, sizeof t, "You got %dx %s from %s", n.count, nm, who); break;
        case 4: snprintf(t, sizeof t, "%s said no to %dx %s", who, n.count, nm); break;
        case 5: snprintf(t, sizeof t, "%s took the offer of %dx %s back", who, n.count, nm); break;
        default: snprintf(t, sizeof t, "The trade of %dx %s with %s did not happen", n.count, nm, who); break;
        }
        if (toast) toast("Trade", t);
    }
    if (g_want) {
        g_want = 0;
        if (!session_running() || g_me < 0 || g_n < 2) { info(ui, "Trade", "Trading is for a game with other players: start or join one (Wireless > Play with friends far away), then come back here."); return; }
        if (in_battle()) { info(ui, "Trade", "Not in a battle."); return; }
        show_main(ui); return;
    }
    if (g_wait == W_NONE) return;
    if (g_wait == W_INFO) { if (ui->dialog_result() < 0) { ui->menu_open(); return; } done(ui); return; }
    if (g_wait == W_ASK || g_wait == W_REPLY) {
        int r = ui->dialog_result();
        if (r < 0) { ui->menu_open(); return; }
        if (g_wait == W_ASK) {
            if (r == 0) {
                if (g_off[g_me].state || bag_count(g_pick_item) < g_pick_count || !tradable(g_pick_item)) { info(ui, "Trade", "That can't be offered now."); return; }
                g_seq = (g_seq + 1) & 0xFFF; send_words(OP_OFFER, g_target, g_pick_count, g_pick_item, (g_me + 1) << 12 | (int)g_seq);
                if (toast) { snprintf(t, sizeof t, "Offer sent to %s", si.names[g_target][0] ? si.names[g_target] : "the player"); toast("Trade", t); }
                done(ui); return;
            }
            show_pick(ui); return;
        }
        { int k = g_target; Offer* o = &g_off[k < 0 || k >= TR_NCON ? 0 : k];       /* W_REPLY: 0 accept, 1 decline, 2 later */
          if (o->state != 1 || o->to != g_me) { info(ui, "Trade", "That offer is gone."); return; }
          if (r == 0) {
              if (!bag_room(o->item, o->count)) { info(ui, "Trade", "Your bag has no room for that."); return; }
              send_words(OP_ACCEPT, k, 0, o->item, o->seq); done(ui); return;
          }
          if (r == 1) send_words(OP_DECLINE, k, 0, o->item, o->seq);
          done(ui); return; }
    }
    if (g_wait == W_COUNT) {
        char in[32] = ""; int r = ui->text_result(in, sizeof in);
        if (r == -2) { ui->menu_open(); return; }
        int n = r == 1 ? atoi(in) : 0;
        if (n < 1) { show_pick(ui); return; }
        if (n > bag_count(g_pick_item)) n = bag_count(g_pick_item);
        g_pick_count = n; ask_offer(ui); return;
    }
    int r = ui->list_result();
    if (r == -2) { ui->menu_open(); return; }
    if (g_wait == W_MAIN) {
        if (r < 0) { done(ui); return; }
        int kind = g_kind[r], arg = g_arg[r];
        if (kind == 1) { g_target = arg; show_pick(ui); return; }
        if (kind == 2) { Offer* o = &g_off[g_me]; if (o->state == 1) send_words(OP_CANCEL, 0, 0, o->item, o->seq); done(ui); return; }
        if (kind == 3) {
            static const char* const b[] = { "Accept", "Decline", "Later" };
            Offer* o = &g_off[arg]; g_target = arg;
            snprintf(t, sizeof t, "%s offers you %dx %s.", si.names[arg][0] ? si.names[arg] : "A player", o->count, iname(o->item, a, sizeof a));
            ui->menu_open(); ui->dialog("Trade", t, b, 3, 0, 2); g_wait = W_REPLY; return;
        }
        show_main(ui); return;
    }
    if (g_wait == W_PICK) {
        if (r < 0) { show_main(ui); return; }
        g_pick_item = g_rows[r].id; g_pick_count = 1;
        if (g_rows[r].count > 1) {
            snprintf(t, sizeof t, "How many? (1-%d)", g_rows[r].count);
            ui->menu_open(); ui->text("Trade", t, "1", 3); g_wait = W_COUNT; return;
        }
        ask_offer(ui); return;
    }
}
