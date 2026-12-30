/* From DQIX-Enhanced-AR by mogelpeter (GPL-3.0): the part of the cheat menu that is the same everywhere: the catalog, the state file, what is sent to the game, the rules of
 * a session, sharing and the search. Included by the Windows window (mod_cheatwin.c) and the Linux menu (mod_cheatmenu.c), one of which is built.
 * The includer gives before it: MAX_PATH, LONG, CRITICAL_SECTION with EnterCriticalSection / LeaveCriticalSection, CORE_UNSETENV; and
 * defines the functions declared right below. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include "session.h"
#include "mod_ui.h"

int mod_cheats_post(const uint16_t* w, int n);       /* mod_cheats.c: words into the mailbox's ring; 0 = full or no mailbox */
uint32_t mod_cheats_gen(void);                       /* goes up whenever the game forgot every cheat */
static int find_root(void);                          /* g_root = the game's project folder, g_statepath; 0 = no cheat list found */
static void post_words(const uint16_t* w, int n);    /* a whole message to the game */
static void refresh_ui(void);                        /* what is on changed by itself: show it */

typedef struct { char *id, *cat, *group, *kind, *status, *name, *option, *note, *mode, *keys, *env, *also, *file, *section, *who, *scope; int on, nops, undo; uint32_t* ops;
                 int gi; char* hay; char* about; } Ent;                        /* gi: index into g_g or -1; hay: the search text, lower case */
typedef struct { char *id, *cat, *title, *kind, *about; char* lt; int* mem; int nmem; } Grp;   /* lt: title lower case; mem: its entries */
typedef struct { char *cat, *title; } Sec;                                      /* a section of a page (folds open and shut), in the order shown */

static Ent* g_e; static int g_ne;
static Grp* g_g; static int g_ng;
static char** g_pg; static int g_npg;
static Sec* g_sec; static int g_nsec;
static char** g_st; static int g_nst;                /* the state file: lines "<kind> <id>" (live, code, launch, flag) */
static char g_root[MAX_PATH * 2], g_statepath[MAX_PATH * 2];
static CRITICAL_SECTION g_cs;
static int g_cs_init, g_loaded;
static int g_mode;                                  /* what is open: 0 the cheats, 1 the battle cheats */
/* who is really there (mod_cheats.c mod_roster), polled while the menu is open: a cheat for party member 2..4 or for an enemy is shown only
 * while that member / enemy exists; the live battle cheats only in a battle */

void mod_roster(ModRoster* r);
static ModRoster g_ro;
static int who_ok(const Ent* e) {
    if (!strcmp(e->cat, "Live battle") && !g_ro.inbattle) return 0;
    if (!e->who[0]) return 1;
    int n = e->who[1] - '1';
    if (e->who[0] == 'p') {
        if (!(n >= 0 && n < 4 && g_ro.party[n])) return 0;
        if (strstr(e->id, ":revive")) return g_ro.inbattle && g_ro.hpmax[n] > 0 && g_ro.hp[n] == 0;      /* only for a fallen member */
        return 1;
    }
    if (e->who[0] == 'e') return g_ro.inbattle && n >= 0 && n < 6 && g_ro.enemy[n];
    return 1;
}
static int face_id(const char* id) { return !strncmp(id, "live:battle:", 12) || !strncmp(id, "now:live:battle:", 16); }

static char* xdup(const char* s, size_t n) { char* p = (char*)malloc(n + 1); if (!p) return NULL; memcpy(p, s, n); p[n] = 0; return p; }

static char* slurp(const char* path, size_t* len) {
    FILE* f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char* b = (char*)malloc((size_t)n + 1); if (!b) { fclose(f); return NULL; }
    size_t got = fread(b, 1, (size_t)n, f); fclose(f); b[got] = 0; if (len) *len = got; return b;
}

/* ---- the catalog ---- */
static char* kv(char** tok, int nt, const char* key) {
    size_t kl = strlen(key);
    for (int i = 0; i < nt; i++) if (!strncmp(tok[i], key, kl) && tok[i][kl] == '=') return xdup(tok[i] + kl + 1, strlen(tok[i] + kl + 1));
    return xdup("", 0);
}

static void load_catalog(void) {
    if (g_loaded || !find_root()) return;
    char path[MAX_PATH * 2 + 64]; snprintf(path, sizeof path, "%s/catalog.txt", g_root);
    char* text = slurp(path, NULL); if (!text) return;
    int cap_e = 0, cap_g = 0, cap_p = 0;
    for (char* line = text; line && *line;) {
        char* nl = strchr(line, '\n'); if (nl) *nl = 0;
        size_t ll = strlen(line); if (ll && line[ll - 1] == '\r') line[ll - 1] = 0;
        char* tok[40]; int nt = 0;
        for (char* p = line; p && nt < 40;) { tok[nt++] = p; char* t = strchr(p, '\t'); if (!t) break; *t = 0; p = t + 1; }
        if (nt >= 1 && !strcmp(tok[0], "page")) {
            if (g_npg == cap_p) { cap_p = cap_p ? cap_p * 2 : 16; g_pg = (char**)realloc(g_pg, (size_t)cap_p * sizeof *g_pg); }
            g_pg[g_npg++] = kv(tok + 1, nt - 1, "title");
        } else if (nt >= 1 && !strcmp(tok[0], "section")) {
            g_sec = (Sec*)realloc(g_sec, (size_t)(g_nsec + 1) * sizeof *g_sec);
            g_sec[g_nsec].cat = kv(tok + 1, nt - 1, "cat"); g_sec[g_nsec].title = kv(tok + 1, nt - 1, "title"); g_nsec++;
        } else if (nt >= 1 && !strcmp(tok[0], "group")) {
            if (g_ng == cap_g) { cap_g = cap_g ? cap_g * 2 : 32; g_g = (Grp*)realloc(g_g, (size_t)cap_g * sizeof *g_g); }
            Grp* g = &g_g[g_ng++];
            g->id = kv(tok + 1, nt - 1, "id"); g->cat = kv(tok + 1, nt - 1, "cat"); g->title = kv(tok + 1, nt - 1, "title"); g->kind = kv(tok + 1, nt - 1, "kind");
            g->about = kv(tok + 1, nt - 1, "about");
        } else if (nt >= 1 && !strcmp(tok[0], "entry")) {
            if (g_ne == cap_e) { cap_e = cap_e ? cap_e * 2 : 256; g_e = (Ent*)realloc(g_e, (size_t)cap_e * sizeof *g_e); }
            Ent* e = &g_e[g_ne++]; memset(e, 0, sizeof *e);
            char** t = tok + 1; int n = nt - 1;
            e->id = kv(t, n, "id"); e->cat = kv(t, n, "cat"); e->group = kv(t, n, "group"); e->kind = kv(t, n, "kind"); e->status = kv(t, n, "status");
            /* (here: a code mod that can't switch while the game runs would need the game built again: not offered) */
            if (e->kind && !strcmp(e->kind, "code")) { free(e->kind); e->kind = xdup("blocked", 7); }
            e->name = kv(t, n, "name"); e->option = kv(t, n, "option"); e->note = kv(t, n, "note"); e->mode = kv(t, n, "mode"); e->keys = kv(t, n, "keys");
            e->env = kv(t, n, "env"); e->also = kv(t, n, "also"); e->file = kv(t, n, "file"); e->about = kv(t, n, "about");
            e->section = kv(t, n, "section"); e->who = kv(t, n, "who"); e->scope = kv(t, n, "scope");
            char* on = kv(t, n, "on"); e->on = on[0] == '1'; free(on);
            char* un = kv(t, n, "undo"); e->undo = un[0] == '1'; free(un);
            char* ops = kv(t, n, "ops");
            if (ops[0]) {
                int cnt = 1; for (char* c = ops; *c; c++) if (*c == ',') cnt++;
                e->ops = (uint32_t*)calloc((size_t)cnt * 2, 4);
                char* p = ops;
                while (e->ops && *p && e->nops < cnt) {
                    char* end; unsigned long a = strtoul(p, &end, 16); if (*end != ':') break;
                    unsigned long b = strtoul(end + 1, &end, 16);
                    e->ops[e->nops * 2] = (uint32_t)a; e->ops[e->nops * 2 + 1] = (uint32_t)b; e->nops++;
                    p = (*end == ',') ? end + 1 : end;
                    if (*end != ',') break;
                }
            }
            free(ops);
        }
        line = nl ? nl + 1 : NULL;
    }
    free(text);
    /* once: each entry's group, each group's members, and the lower-case text the search looks through */
    for (int k = 0; k < g_ng; k++) {
        Grp* g = &g_g[k]; g->mem = NULL; g->nmem = 0;
        g->lt = xdup(g->title, strlen(g->title)); for (char* c = g->lt; *c; c++) if ((unsigned char)*c < 128) *c = (char)tolower((unsigned char)*c);
    }
    for (int i = 0; i < g_ne; i++) {
        Ent* e = &g_e[i]; e->gi = -1;
        if (e->group[0]) for (int k = 0; k < g_ng; k++) if (!strcmp(g_g[k].id, e->group)) { e->gi = k; break; }
        if (e->gi >= 0 && strcmp(e->kind, "blocked")) { Grp* g = &g_g[e->gi]; g->mem = (int*)realloc(g->mem, (size_t)(g->nmem + 1) * sizeof *g->mem); g->mem[g->nmem++] = i; }
        size_t n = strlen(e->name) + strlen(e->option) + strlen(e->note) + strlen(e->cat) + strlen(e->also) + strlen(e->keys) + 8;
        e->hay = (char*)malloc(n);
        if (e->hay) {
            snprintf(e->hay, n, "%s %s %s %s %s %s", e->name, e->option, e->note, e->cat, e->also, e->keys);
            for (char* c = e->hay; *c; c++) if ((unsigned char)*c < 128) *c = (char)tolower((unsigned char)*c);
        }
    }
    g_loaded = 1;
}

/* ---- the state file ---- */
static void load_state(void) {
    char* text = slurp(g_statepath, NULL);
    for (int i = 0; i < g_nst; i++) free(g_st[i]);
    free(g_st); g_st = NULL; g_nst = 0;
    if (!text) return;
    int cap = 0;
    for (char* line = text; line && *line;) {
        char* nl = strchr(line, '\n'); if (nl) *nl = 0;
        size_t ll = strlen(line); while (ll && (line[ll - 1] == '\r' || line[ll - 1] == ' ')) line[--ll] = 0;
        if (ll) { if (g_nst == cap) { cap = cap ? cap * 2 : 64; g_st = (char**)realloc(g_st, (size_t)cap * sizeof *g_st); } g_st[g_nst++] = xdup(line, ll); }
        line = nl ? nl + 1 : NULL;
    }
    free(text);
}

static int st_find(const char* kind, const char* id) {
    char want[256]; snprintf(want, sizeof want, "%s %s", kind, id);
    for (int i = 0; i < g_nst; i++) if (!strcmp(g_st[i], want)) return i;
    return -1;
}
static int st_has(const char* kind, const char* id) { return st_find(kind, id) >= 0; }

static void st_save(void) {
    FILE* f = fopen(g_statepath, "wb"); if (!f) return;
    for (int i = 0; i < g_nst; i++) fprintf(f, "%s\r\n", g_st[i]);
    fclose(f);
}

static void st_set(const char* kind, const char* id, int on) {
    int at = st_find(kind, id);
    if (on && at < 0) {
        g_st = (char**)realloc(g_st, (size_t)(g_nst + 1) * sizeof *g_st);
        char line[300]; snprintf(line, sizeof line, "%s %s", kind, id);
        g_st[g_nst++] = xdup(line, strlen(line));
    } else if (!on && at >= 0) {
        free(g_st[at]); memmove(&g_st[at], &g_st[at + 1], (size_t)(g_nst - at - 1) * sizeof *g_st); g_nst--;
    }
}

static const char* skind(const Ent* e) { return !strcmp(e->kind, "live") ? "live" : !strcmp(e->kind, "code") ? "code" : "launch"; }

static volatile LONG g_fol;                                   /* 1 while this PC is a guest that takes the host's cheats (the agent thread keeps it) */
static uint8_t* g_hon;                                        /* per entry: 1 = on because the host has it on (only the agent thread writes it) */
static int ent_on(const Ent* e) {
    if (g_fol && g_hon && !strcmp(e->kind, "live")) return g_hon[e - g_e];       /* a guest in a session: exactly the host's cheats; his own switches are kept as they are */
    return st_has(skind(e), e->id);
}

/* code mods that now switch live (livepatch.c): what the state file lists as "code" is "live" */
static void migrate_state(void) {
    int changed = 0;
    for (int i = 0; i < g_ne; i++) {
        if (strcmp(g_e[i].kind, "live")) continue;
        if (st_has("code", g_e[i].id)) { st_set("code", g_e[i].id, 0); st_set("live", g_e[i].id, 1); changed = 1; }
    }
    if (changed) st_save();
}

/* ---- a session is running: what would put the PCs out of sync can't be changed. A live cheat travels in the player's input stream, so every PC
 * carries out the same change on the same frame; a launch option or a code mod that needs a rebuild changes how the game starts or computes, and
 * a PC that had it different from the others would drift apart (desync). Those rows are greyed out and say why. */
static volatile LONG g_ses;                                   /* 1 while a session runs (the agent thread keeps it) */
static const char* lock_why_kind(const char* kind) {
    return !strcmp(kind, "launch")
        ? "Locked while you play with friends: it only takes effect when the game starts, and every PC has to start with the same setting or the session goes out of sync. Change it before the session."
        : "Locked while you play with friends: it changes how the game computes, so every PC has to have the same build or the session goes out of sync. Change it before the session.";
}
/* a guest can't change the host's cheats either: they have to stay as the host has them so that both games compute the same */
static int locked_kind(const char* kind, const char* mode) {
    if (g_ses && (!strcmp(kind, "launch") || !strcmp(kind, "code"))) return 1;
    return g_fol && !strcmp(kind, "live") && strcmp(mode, "once");
}
static int locked(const Ent* e) { return locked_kind(e->kind, e->mode); }
static const char* lock_why_kind2(const char* kind) {
    return !strcmp(kind, "live")
        ? "Synced from the host: the host's cheats are on for you while you play together and have to stay as they are, or the two games would drift apart and the session would break. Yours come back when the session ends."
        : lock_why_kind(kind);
}
static const char* lock_why(const Ent* e) { return lock_why_kind2(e->kind); }

/* ---- sending cheats (the mailbox's messages, see mod_cheats.c) ---- */
static void send_raw(uint16_t id, int undo, const uint32_t* ops, int nops) {
    int n = 1 + 4 * nops;
    if (n > 0xFFF || !nops) return;
    uint16_t* w = (uint16_t*)malloc((size_t)(n + 1) * 2); if (!w) return;
    w[0] = (uint16_t)((undo ? 5 : 2) << 12 | n); w[1] = id;      /* 5: SET_UNDO, switching off puts its changes back */
    for (int i = 0; i < nops; i++) {
        uint32_t a = ops[i * 2], b = ops[i * 2 + 1];
        w[2 + i * 4] = (uint16_t)a; w[3 + i * 4] = (uint16_t)(a >> 16); w[4 + i * 4] = (uint16_t)b; w[5 + i * 4] = (uint16_t)(b >> 16);
    }
    post_words(w, n + 1); free(w);
}
static void send_clear_id(uint16_t id) {
    uint16_t w[2] = { (uint16_t)(3 << 12 | 1), id };
    post_words(w, 2);
}
static void send_set(int idx) { Ent* e = &g_e[idx]; send_raw((uint16_t)(idx + 1), e->undo, e->ops, e->nops); }
static void send_run(int idx) {
    Ent* e = &g_e[idx]; int n = 4 * e->nops;
    if (n > 0xFFF || !e->nops) return;
    uint16_t* w = (uint16_t*)malloc((size_t)(n + 1) * 2); if (!w) return;
    w[0] = (uint16_t)(1 << 12 | n);
    for (int i = 0; i < e->nops; i++) {
        uint32_t a = e->ops[i * 2], b = e->ops[i * 2 + 1];
        w[1 + i * 4] = (uint16_t)a; w[2 + i * 4] = (uint16_t)(a >> 16); w[3 + i * 4] = (uint16_t)b; w[4 + i * 4] = (uint16_t)(b >> 16);
    }
    post_words(w, n + 1); free(w);
}
static void send_run_ops(const uint32_t* ops, int nops) {          /* a one-time code made on the spot (the treasure maps), as send_run */
    int n = 4 * nops;
    if (n > 0xFFF || nops < 1) return;
    uint16_t* w = (uint16_t*)malloc((size_t)(n + 1) * 2); if (!w) return;
    w[0] = (uint16_t)(1 << 12 | n);
    for (int i = 0; i < nops; i++) {
        uint32_t a = ops[i * 2], b = ops[i * 2 + 1];
        w[1 + i * 4] = (uint16_t)a; w[2 + i * 4] = (uint16_t)(a >> 16); w[3 + i * 4] = (uint16_t)b; w[4 + i * 4] = (uint16_t)(b >> 16);
    }
    post_words(w, n + 1); free(w);
}
static void send_clear(int idx) { send_clear_id((uint16_t)(idx + 1)); }

/* every live cheat that is on, again (the game started, or forgot them) */
static void resend_all(void) {
    if (!g_cs_init || g_fol) return;                         /* a guest: the host's cheats are sent instead (follow_sync) */
    EnterCriticalSection(&g_cs);
    for (int i = 0; i < g_ne; i++)
        if (!strcmp(g_e[i].kind, "live") && strcmp(g_e[i].mode, "once") && ent_on(&g_e[i])) send_set(i);
    LeaveCriticalSection(&g_cs);
}

/* ---- a guest takes the host's cheats (the host's console copy on this PC has them: mod_cheats.c, hc_publish). While the session runs the window
 * shows exactly the host's cheats as switched on (g_hon, read by ent_on) and sends them in this player's own stream; they are locked, the guest can't
 * change them (a cheat that is on for the host and off here would make the games differ). The guest's own switches are never touched: they are not
 * shown or sent meanwhile and are back when the session ends. Changes the host makes later follow. A host cheat this game doesn't have in its list is
 * sent as it is (ids from 0x8000). DQIX_AR_NO_HOST_CHEATS=1: off. Everything here runs on the agent thread and only writes bytes of g_hon. */
uint32_t mod_hostcheats_copy(uint8_t* out, uint32_t* used, uint32_t* n);
#define HC_CAP (1u << 19)
#define HOST_ID 0x8000u
typedef struct { uint16_t id; uint32_t h; int idx; } Mir;
static Mir g_mir[128]; static int g_nmir; static uint32_t g_mir_seq;

static uint32_t ops_hash(const uint32_t* ops, uint32_t nops) { uint32_t h = 2166136261u; for (uint32_t i = 0; i < nops * 2; i++) h = (h ^ ops[i]) * 16777619u; return h; }
static void follow_sync(void) {
    static uint8_t* buf;
    if (!buf && !(buf = (uint8_t*)malloc(HC_CAP))) return;
    uint32_t used = 0, cnt = 0, seq = mod_hostcheats_copy(buf, &used, &cnt);
    if (!seq || seq == g_mir_seq) return;
    g_mir_seq = seq;
    Mir now[128]; int nn = 0, changed = 0;
    EnterCriticalSection(&g_cs);
    for (uint32_t o = 0; o + 8 <= used && nn < 128;) {
        uint16_t id, un; uint32_t no;
        memcpy(&id, buf + o, 2); memcpy(&un, buf + o + 2, 2); memcpy(&no, buf + o + 4, 4);
        if (no > 1023 || o + 8 + 8 * (size_t)no > used) break;
        uint32_t* ops = (uint32_t*)malloc(8 * (size_t)(no ? no : 1)); if (!ops) break;
        memcpy(ops, buf + o + 8, 8 * (size_t)no);
        uint32_t oh = ops_hash(ops, no), h = oh ^ un;
        int idx = id >= 1 && (int)id - 1 < g_ne && !strcmp(g_e[id - 1].kind, "live") && (uint32_t)g_e[id - 1].nops == no && ops_hash(g_e[id - 1].ops, no) == oh ? (int)id - 1 : -1;
        int same = 0; for (int k = 0; k < g_nmir; k++) if (g_mir[k].id == id && g_mir[k].h == h) same = 1;
        if (!same) {
            changed = 1;
            if (idx >= 0) { g_hon[idx] = 1; send_set(idx); }
            else send_raw((uint16_t)(HOST_ID + (id & 0x7FFF)), un, ops, (int)no);
        }
        now[nn].id = id; now[nn].h = h; now[nn].idx = idx; nn++;
        free(ops); o += 8 + 8 * no;
    }
    for (int k = 0; k < g_nmir; k++) {
        int still = 0; for (int j = 0; j < nn; j++) if (now[j].id == g_mir[k].id) still = 1;
        if (still) continue;
        changed = 1;
        if (g_mir[k].idx >= 0) { g_hon[g_mir[k].idx] = 0; send_clear(g_mir[k].idx); }
        else send_clear_id((uint16_t)(HOST_ID + (g_mir[k].id & 0x7FFF)));
    }
    memcpy(g_mir, now, sizeof(Mir) * (size_t)nn); g_nmir = nn;
    LeaveCriticalSection(&g_cs);
    if (changed) refresh_ui();
}

/* ---- a session that breaks: logged with the cheats that were on.
 * Every incident (out of sync, a player left or was lost, the connection to the host lost) goes into game/cheats/session-incidents.txt with the time, the
 * session's own message and the cheats that were on (for a guest: the host's), so a break that a cheat caused can be seen afterwards. */
static void cheats_on_text(char* out, size_t n) {
    out[0] = 0; int k = 0;
    for (int i = 0; i < g_ne; i++) {
        if (strcmp(g_e[i].kind, "live") || !strcmp(g_e[i].mode, "once") || !ent_on(&g_e[i])) continue;
        size_t u = strlen(out); if (u + 4 >= n) break;
        snprintf(out + u, n - u, "%s%s", k++ ? "; " : "", g_e[i].name);
    }
    int raw = 0; for (int i = 0; i < g_nmir; i++) if (g_mir[i].idx < 0) raw++;
    if (raw) { size_t u = strlen(out); snprintf(out + u, n - u, "%s+%d host cheats that aren't in this game's list", k ? "; " : "", raw); k += raw; }
    if (!k) snprintf(out, n, "(none)");
}


/* a switch changed: state, game */
static void apply(int idx, int on) {
    Ent* e = &g_e[idx];
    if (locked(e)) return;
    EnterCriticalSection(&g_cs);
    if (on && e->group[0])                                   /* a choice: one at a time */
        for (int i = 0; i < g_ne; i++)
            if (i != idx && !strcmp(g_e[i].group, e->group) && ent_on(&g_e[i])) {
                st_set(skind(&g_e[i]), g_e[i].id, 0);
                if (!strcmp(g_e[i].kind, "live")) send_clear(i);
            }
    st_set(skind(e), e->id, on);
    st_save();
    if (!strcmp(e->kind, "live")) { if (on) send_set(idx); else send_clear(idx); }
    LeaveCriticalSection(&g_cs);
}

/* ---- sections: a page's big lists folded into parts (catalog.py SECTIONS); which are open is kept in the state file ("open <page>/<section>") */
static void sec_key(int s, char* out, size_t n) { snprintf(out, n, "%s/%s", g_sec[s].cat, g_sec[s].title); }
static unsigned char g_bshut[128];                  /* the live battle window's sections are open unless folded (not saved) */
static int sec_open(int s) {
    if (!strcmp(g_sec[s].cat, "Live battle")) return s < 128 ? !g_bshut[s] : 1;
    char k[300]; sec_key(s, k, sizeof k); return st_has("open", k);
}
static int sec_of(const char* page, const Ent* e) {                 /* the entry's section on this page, or -1 */
    if (!e->section[0]) return -1;
    for (int s = 0; s < g_nsec; s++) if (!strcmp(g_sec[s].cat, page) && !strcmp(g_sec[s].title, e->section)) return s;
    return -1;
}
static int on_page(const Ent* e, const char* page) { return strcmp(e->kind, "blocked") && (!strcmp(e->cat, page) || !strcmp(e->also, page)); }
/* how many cheats (a choice counts once) a page has, or one section of it (sec >= 0), and how many of them are on */
static void page_count(const char* page, int sec, int* total, int* on) {
    *total = *on = 0;
    char* seen = (char*)calloc((size_t)g_ng + 1, 1); char* hit = (char*)calloc((size_t)g_ng + 1, 1);
    for (int i = 0; i < g_ne; i++) {
        const Ent* e = &g_e[i];
        if (!on_page(e, page) || (sec >= 0 && sec_of(page, e) != sec) || !who_ok(e)) continue;
        int o = ent_on(e);
        if (e->gi >= 0 && seen && hit) { if (!seen[e->gi]) { seen[e->gi] = 1; (*total)++; } if (o && !hit[e->gi]) { hit[e->gi] = 1; (*on)++; } continue; }
        (*total)++; *on += o;
    }
    free(seen); free(hit);
}

static int g_found;                       /* search page: how many rows matched (only the first SEARCH_MAX are built) */
#define SEARCH_MAX 60


static int ver_parse(const char* s, int v[3]) {
    while (*s && (*s < '0' || *s > '9')) s++;
    return sscanf(s, "%d.%d.%d", &v[0], &v[1], &v[2]) == 3;
}
static int ver_newer(const char* a, const char* b) {          /* a > b */
    int x[3], y[3];
    if (!ver_parse(a, x) || !ver_parse(b, y)) return 0;
    for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] > y[i];
    return 0;
}

static const char* label(const Ent* e) { return e->option[0] ? e->option : e->name; }

/* the small grey line under a cheat: the keys to hold, status, note. Cheats of a session are the host's, sent to every guest automatically (follow_sync),
 * so the grey line no longer says who has to switch what on; it only says when a change takes effect. */
static const char* when_words(const char* kind) {
    if (!strcmp(kind, "live")) return "";
    if (!strcmp(kind, "launch")) return "next start";
    return "needs a rebuild";
}


/* the search, split into words once per build */
static char g_qbuf[200]; static char* g_qw[24]; static int g_nqw;
static void split_query(const char* q) {
    snprintf(g_qbuf, sizeof g_qbuf, "%s", q); g_nqw = 0;
    for (char* t = strtok(g_qbuf, " "); t && g_nqw < 24; t = strtok(NULL, " ")) g_qw[g_nqw++] = t;
}
/* every word is in the text, or (for a member of a choice) in the text or the choice's title */
static int words_in(const char* a, const char* b) {
    for (int i = 0; i < g_nqw; i++) if (!(a && strstr(a, g_qw[i])) && !(b && strstr(b, g_qw[i]))) return 0;
    return 1;
}
static int match_words(const Ent* e) { return words_in(e->hay, e->gi >= 0 ? g_g[e->gi].lt : NULL); }

/* a section's title in the battle window: who it is for, as it is now */
static void sec_label(const char* title, char* out, size_t n) {
    snprintf(out, n, "%s", title);
    if (g_mode != 1) return;
    int k = !strcmp(title, "Hero") ? 0 : !strncmp(title, "Player ", 7) ? title[7] - '1' : -1;
    if (k >= 0 && k < 4 && g_ro.name[k][0]) snprintf(out, n, "%s \xC2\xB7 %s", title, g_ro.name[k]);
    else if (!strncmp(title, "Enemy ", 6)) { k = title[6] - '1'; if (k >= 0 && k < 6 && g_ro.enemy[k]) snprintf(out, n, "%s \xC2\xB7 %d HP", title, g_ro.enemy_hp[k]); }
}

#define SHARE_TAG "DQIX-CHEATS/1/"
static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
static char* b64_enc(const unsigned char* s, size_t n) {
    char* o = (char*)malloc(n / 3 * 4 + 8); size_t k = 0; if (!o) return NULL;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)s[i] << 16 | (i + 1 < n ? (uint32_t)s[i + 1] << 8 : 0) | (i + 2 < n ? s[i + 2] : 0);
        o[k++] = b64[v >> 18 & 63]; o[k++] = b64[v >> 12 & 63]; o[k++] = i + 1 < n ? b64[v >> 6 & 63] : '='; o[k++] = i + 2 < n ? b64[v & 63] : '=';
    }
    o[k] = 0; return o;
}
static char* b64_dec(const char* s, size_t* n) {                 /* stops at the first character that isn't base64 */
    size_t len = 0; while (s[len] && (strchr(b64, s[len]) || s[len] == '=')) len++;
    char* o = (char*)malloc(len / 4 * 3 + 4); size_t k = 0; uint32_t v = 0; int bits = 0; if (!o) return NULL;
    for (size_t i = 0; i < len && s[i] != '='; i++) {
        v = v << 6 | (uint32_t)(strchr(b64, s[i]) - b64); bits += 6;
        if (bits >= 8) { bits -= 8; o[k++] = (char)(v >> bits & 255); }
    }
    o[k] = 0; *n = k; return o;
}

/* the line Share puts on the clipboard (NULL: nothing is on); *count = how many cheats */
static char* share_line(int* count) {
    size_t cap = 256, len = 0; char* txt = (char*)malloc(cap); *count = 0;
    if (!txt) return NULL;
    txt[0] = 0;
    EnterCriticalSection(&g_cs);
    for (int i = 0; i < g_ne; i++) {
        if (!strcmp(g_e[i].kind, "blocked") || !ent_on(&g_e[i])) continue;
        size_t need = strlen(g_e[i].id) + 12;
        if (len + need >= cap) { char* nt = (char*)realloc(txt, cap = (cap + need) * 2); if (!nt) break; txt = nt; }
        len += (size_t)snprintf(txt + len, cap - len, "%s %s\n", skind(&g_e[i]), g_e[i].id); (*count)++;
    }
    LeaveCriticalSection(&g_cs);
    if (!*count) { free(txt); return NULL; }
    char* enc = b64_enc((const unsigned char*)txt, len); free(txt); if (!enc) return NULL;
    size_t n = strlen(enc) + 200; char* line = (char*)malloc(n);
    if (line) snprintf(line, n, "DQIX Enhanced cheats (%d on) - copy this line, then press Import in the Cheats window: " SHARE_TAG "%s", *count, enc);
    free(enc); return line;
}

/* text with SHARE_TAG in it -> want[i] = 1 for each entry it switches on; returns how many, *missing = ids this list doesn't have */
static int read_shared(const char* text, int* want, int* missing) {
    const char* at = text ? strstr(text, SHARE_TAG) : NULL; int found = 0; *missing = 0;
    if (!at) return -1;
    size_t n = 0; char* txt = b64_dec(at + strlen(SHARE_TAG), &n);
    for (char* line = txt; txt && line && *line;) {
        char* nl = strchr(line, '\n'); if (nl) *nl = 0;
        char* sp = strchr(line, ' ');
        if (sp) {
            *sp = 0; int hit = -1;
            for (int i = 0; i < g_ne && hit < 0; i++) if (!strcmp(g_e[i].id, sp + 1) && !strcmp(skind(&g_e[i]), line) && strcmp(g_e[i].kind, "blocked")) hit = i;
            if (hit >= 0 && !want[hit]) { want[hit] = 1; found++; } else if (hit < 0) (*missing)++;
        }
        line = nl ? nl + 1 : NULL;
    }
    free(txt);
    return found;
}

/* switch exactly the wanted entries on (and everything else off); -> an entry that needs a restart or rebuild, or -1 */
static int apply_wanted(const int* want) {
    int restart = -1;
    for (int i = 0; i < g_ne; i++) {
        int fixed = !strcmp(g_e[i].kind, "code") && g_e[i].file[0];      /* switched in its file: left as it is */
        int now = ent_on(&g_e[i]), to = want[i];
        if (fixed || now == to) continue;
        if (strcmp(g_e[i].kind, "live") && restart < 0) restart = i;
        if (!to) apply(i, 0);
    }
    for (int i = 0; i < g_ne; i++) if (want[i] && !ent_on(&g_e[i]) && !(!strcmp(g_e[i].kind, "code") && g_e[i].file[0])) apply(i, 1);
    return restart;
}

typedef struct { int hp, mp; char* name; } MonName;
static MonName* g_mn; static int g_nmn, g_mn_loaded;

static void load_monsters(void) {
    if (g_mn_loaded) return;
    g_mn_loaded = 1;
    char path[MAX_PATH * 2 + 64]; snprintf(path, sizeof path, "%s/monsters.tsv", g_root);
    char* t = slurp(path, NULL); if (!t) return;
    for (char* line = t; line && *line;) {
        char* nl = strchr(line, '\n'); if (nl) *nl = 0;
        int hp, mp; char nm[80];
        if (sscanf(line, "%d\t%d\t%79[^\r\n]", &hp, &mp, nm) == 3) {
            g_mn = (MonName*)realloc(g_mn, (size_t)(g_nmn + 1) * sizeof *g_mn);
            g_mn[g_nmn].hp = hp; g_mn[g_nmn].mp = mp; g_mn[g_nmn].name = xdup(nm, strlen(nm)); g_nmn++;
        }
        line = nl ? nl + 1 : NULL;
    }
    free(t);
}
static const char* enemy_name(int n) {
    load_monsters();
    for (int i = 0; i < g_nmn; i++) if (g_mn[i].hp == g_ro.enemy_max_hp[n] && g_mn[i].mp == g_ro.enemy_max_mp[n]) return g_mn[i].name;
    return NULL;
}

/* every incident (out of sync, a player lost...) with the time, the session's message and the cheats that were on */
static void incident(const SessionInfo* si, const char* what) {
    char on[3000]; cheats_on_text(on, sizeof on);
    char path[MAX_PATH * 2]; snprintf(path, sizeof path, "%s", g_statepath);
    char* sl = strrchr(path, '\\'); if (!sl) sl = strrchr(path, '/');
    if (sl) strcpy(sl + 1, "session-incidents.txt"); else snprintf(path, sizeof path, "session-incidents.txt");
    FILE* f = fopen(path, "ab"); if (!f) return;
    time_t now = time(NULL); struct tm* t = localtime(&now); char when[32] = "";
    if (t) strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", t);
    fprintf(f, "%s  %s  %s (%d players, input delay %d)\r\n    session says: %s\r\n    cheats on (%s): %s\r\n    cheats were %s\r\n",
            when, si->host ? "HOST" : "GUEST", what, si->n, si->delay, si->message,
            si->host ? "the host's own" : g_fol ? "the host's, synced to this guest" : "this PC's own", on, strcmp(on, "(none)") ? "ON: a cheat may be the reason" : "off: not caused by a cheat");
    fclose(f);
    fprintf(stderr, "session incident: %s | cheats: %s\n", what, on);
}

/* looked at all the time: has the running session broken? Every break is logged */
static void session_watch(const SessionInfo* si) {
    static int seen3, desync, gone[4];
    if (si->state == 3) seen3 = 1;
    if (!seen3) return;
    char what[200] = "";
    if (si->state == 3) {
        if (si->desync && !desync) { desync = 1; snprintf(what, sizeof what, "OUT OF SYNC: the PCs no longer agree"); }
        for (int k = 0; k < si->n && k < 4; k++) if (si->gone[k] && !gone[k]) { gone[k] = 1; snprintf(what, sizeof what, "%s left or was lost (their DS switched off)", si->names[k]); }
    } else if (si->state == 4 || si->state == 5) {
        static int ended;
        if (!ended) { ended = 1; snprintf(what, sizeof what, si->state == 4 ? "the session ended" : "the session failed"); }
    }
    if (what[0]) incident(si, what);
}

/* the new game inherits this one's environment, where the boot put the launch options: take them all out, the new start sets the ones that are
 * still on (otherwise "Battle any monster" switched off still forced the monster: nothing roamed) */
static void launch_env_clear(void) {
    for (int i = 0; i < g_ne; i++)
        if (!strcmp(g_e[i].kind, "launch") && strchr(g_e[i].env, '=')) { char nm[128]; snprintf(nm, sizeof nm, "%s", g_e[i].env); *strchr(nm, '=') = 0; CORE_UNSETENV(nm); }
}

/* ---- the battle overlay (mod_hud.c, drawn by the game's own frame): its buttons do what the Battle cheats do ---- */
#include "mod_hud.h"
static int hud_find(const char* id) { for (int i = 0; i < g_ne; i++) if (!strcmp(g_e[i].id, id)) return i; return -1; }
int mod_hud_press(const char* id) {
    if (!g_cs_init || !g_loaded) return 0;
    EnterCriticalSection(&g_cs);
    int i = hud_find(id), done = 0;
    if (i >= 0 && !locked(&g_e[i]) && !strcmp(g_e[i].kind, "live")) {
        if (!strcmp(g_e[i].mode, "once")) { send_run(i); done = 1; }
        else { LeaveCriticalSection(&g_cs); apply(i, !ent_on(&g_e[i])); return 1; }
    }
    LeaveCriticalSection(&g_cs);
    return done;
}
int mod_hud_is_on(const char* id) {
    if (!g_cs_init || !g_loaded) return -1;
    EnterCriticalSection(&g_cs);
    int i = hud_find(id), r = i < 0 ? -1 : ent_on(&g_e[i]) ? 1 : 0;
    LeaveCriticalSection(&g_cs);
    return r;
}
/* The enemy overlay's names: game/cheats/monsters-lang.tsv ("number en de fr es it" per species, made by catalog.py from the ROM) in the language the game is set to
 * (settings.ini "language = german", the USA version has English only); the species number is what the battle's fighter list holds. A name the table doesn't have: the
 * English name of the cheat list (the Encounters choice of that number), else NULL. */
#define HUD_NAMES 700
static struct { int num; char name[5][40]; } *g_hn; static int g_nhn, g_hlang = -1, g_hn_tried;
static int hud_lang(void) { return mod_hud_game_language(); }
static void hud_load_names(void) {
    if (g_hn_tried) return;
    g_hn_tried = 1;
    char path[MAX_PATH * 2 + 48]; snprintf(path, sizeof path, "%s/monsters-lang.tsv", g_root);
    FILE* f = fopen(path, "r"); if (!f) return;
    g_hn = calloc(HUD_NAMES, sizeof *g_hn); if (!g_hn) { fclose(f); return; }
    char ln[400];
    while (g_nhn < HUD_NAMES && fgets(ln, sizeof ln, f)) {
        char* c = ln; g_hn[g_nhn].num = atoi(c); int k = 0;
        while (k < 5 && (c = strchr(c, '\t'))) { c++; size_t n = strcspn(c, "\t\r\n"); if (n >= sizeof g_hn[0].name[0]) n = sizeof g_hn[0].name[0] - 1; memcpy(g_hn[g_nhn].name[k], c, n); g_hn[g_nhn].name[k][n] = 0; k++; }
        if (k == 5) g_nhn++;
    }
    fclose(f);
    g_hlang = hud_lang();
}
const char* mod_hud_enemy_name(int species) {
    if (!g_cs_init || !g_loaded || species <= 0) return NULL;
    EnterCriticalSection(&g_cs);
    hud_load_names();
    { static time_t last; time_t now = time(NULL); if (now != last) { last = now; g_hlang = hud_lang(); } }     /* the game's language can change while it runs: look again every second */
    const char* r = NULL;
    for (int i = 0; i < g_nhn && !r; i++)
        if (g_hn[i].num == species) { const char* n = g_hn[i].name[g_hlang >= 0 ? g_hlang : 0]; r = *n ? n : g_hn[i].name[0]; }
    if (!r) { char id[40]; snprintf(id, sizeof id, "live:monster:%d", species); int i = hud_find(id); if (i >= 0) r = g_e[i].name; }
    LeaveCriticalSection(&g_cs);
    return r && *r ? r : NULL;
}
