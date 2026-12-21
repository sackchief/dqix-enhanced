/* The Cheats menu's lists of cheats and codes (Cheats > All cheats and codes..., Battle cheats...): from DQIX-Enhanced-AR
 * by mogelpeter (GPL-3.0), its in-game menu, here on every system. Made of the in-game menu's own lists, messages and
 * keyboard, so it works with a controller, a keyboard or the mouse. What it shares with the original's Windows window is
 * mod_cheatcore.h.
 *
 *   mod_cheatwin_boot()  at program start (mod_cheats.c): the options for the next start from the state file, a thread that
 *                        (re)sends every cheat that is on
 *   mod_cheatwin_show()  mod_battle_show()  the menu entries: ask for the menu
 *   mod_ui_tick(ui)      once per frame of the window (frontend_sdl.c): shows the screens and acts on what was chosen.
 *                        Nothing here waits, so a session with friends goes on while the menu is open.
 *
 * The list is game/cheats/catalog.txt, made by the build (tools/cheats/catalog.py); what is on is game/cheats/on.txt.
 * Test hooks: DQIX_CHEATWIN_TEST, _SEARCH, _IMPORT, _DELAY, _FAKE_SESSION, _OFF. */
#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#define CORE_UNSETENV(n) _putenv_s(n, "")
static void core_setenv(const char* n, const char* v) { _putenv_s(n, v); }
typedef CRITICAL_SECTION Mutex;
static void mutex_init(Mutex* m) { InitializeCriticalSection(m); }   /* (recursive, like the original's) */
#define mutex_lock(m) EnterCriticalSection(m)
#define mutex_unlock(m) LeaveCriticalSection(m)
static void nap(int ms) { Sleep((DWORD)ms); }
typedef void* (*ThreadFn)(void*);
typedef struct { ThreadFn fn; void* arg; } ThreadStart;
static DWORD WINAPI thread_tramp(LPVOID p) { ThreadStart t = *(ThreadStart*)p; free(p); t.fn(t.arg); return 0; }
static void thread_start(void* (*fn)(void*), void* arg) {
    ThreadStart* t = (ThreadStart*)malloc(sizeof *t); if (!t) return;
    t->fn = fn; t->arg = arg;
    HANDLE h = CreateThread(NULL, 0, thread_tramp, t, 0, NULL);
    if (h) CloseHandle(h); else free(t);
}
#else
#include <pthread.h>
#include <unistd.h>
#define MAX_PATH 1024
typedef long LONG;
typedef pthread_mutex_t CRITICAL_SECTION;
#define EnterCriticalSection(m) pthread_mutex_lock(m)
#define LeaveCriticalSection(m) pthread_mutex_unlock(m)
#define CORE_UNSETENV(n) unsetenv(n)
static void core_setenv(const char* n, const char* v) { setenv(n, v, 1); }
typedef pthread_mutex_t Mutex;
static void mutex_init(Mutex* m) {
    pthread_mutexattr_t a; pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(m, &a);
}
#define mutex_lock(m) pthread_mutex_lock(m)
#define mutex_unlock(m) pthread_mutex_unlock(m)
static void nap(int ms) { usleep((useconds_t)ms * 1000); }
static void thread_start(void* (*fn)(void*), void* arg) {
    pthread_t t;
    if (!pthread_create(&t, NULL, fn, arg)) pthread_detach(t);
}
#endif
#include "mod_cheatcore.h"

/* ---- the list and what is on: game/cheats, next to the game (it runs in its own folder) */
static int find_root(void) {
    if (g_root[0]) return 1;
    const char* given = getenv("DQIX_CHEATS_DIR");               /* tests */
    char dir[MAX_PATH]; snprintf(dir, sizeof dir, "%s", given && *given ? given : "cheats");
    char cat[MAX_PATH + 64]; snprintf(cat, sizeof cat, "%s/catalog.txt", dir);
    FILE* f = fopen(cat, "rb");
    if (!f) return 0;
    fclose(f);
    snprintf(g_root, sizeof g_root, "%s", dir);
    const char* o = getenv("DQIX_MENU_STATE");
    if (o && *o) snprintf(g_statepath, sizeof g_statepath, "%s", o);
    else snprintf(g_statepath, sizeof g_statepath, "%.1900s/on.txt", dir);
    return 1;
}

/* ---- sending: the menu never waits for room in the game's mailbox (the game may be standing still under the menu), a thread does */
typedef struct Msg { struct Msg* next; int n; uint16_t w[]; } Msg;
static Mutex g_qm, g_am;
static Msg *g_qhead, *g_qtail;
static void post_words(const uint16_t* w, int n) {
    Msg* m = (Msg*)malloc(sizeof *m + (size_t)n * 2); if (!m) return;
    m->next = NULL; m->n = n; memcpy(m->w, w, (size_t)n * 2);
    mutex_lock(&g_qm);
    if (g_qtail) g_qtail->next = m; else g_qhead = m;
    g_qtail = m;
    mutex_unlock(&g_qm);
}
static void* sender(void* unused) {
    for (;;) {
        mutex_lock(&g_qm); Msg* m = g_qhead; mutex_unlock(&g_qm);
        if (!m || !mod_cheats_post(m->w, m->n)) { nap(10); continue; }
        mutex_lock(&g_qm); g_qhead = m->next; if (!g_qhead) g_qtail = NULL; mutex_unlock(&g_qm);
        free(m);
    }
    return unused;
}

/* a list that is open keeps showing what it showed; the next screen is built from how things are then */
static void refresh_ui(void) {}

/* the catalog, the state file and the sender, once */
static void ready(void) {
    static int started;
    if (!g_cs_init) { mutex_init(&g_cs); mutex_init(&g_qm); mutex_init(&g_am); g_cs_init = 1; }
    load_catalog();
    if (!started) { started = 1; thread_start(sender, NULL); }
}

/* ---------------------------------------------------------------- messages that come by themselves */
enum { ASK_NONE, ASK_WORD };
static int g_ask;
static char g_ask_text[1200];
static void ask_later(int what, const char* text) {
    mutex_lock(&g_am);
    if (!g_ask) { g_ask = what; snprintf(g_ask_text, sizeof g_ask_text, "%s", text); }
    mutex_unlock(&g_am);
}
static void launch_env_clear(void);

/* ---------------------------------------------------------------- the rows of a page (as the Windows window builds them) */
enum { R_CHECK, R_ONCE, R_GROUP, R_HEAD, R_SEARCH, R_ENABLED, R_PAGE, R_SHARE, R_IMPORT, R_EXPLAIN, R_TEXT };
typedef struct { int kind, idx, gi, sec, nm, *members; char text[170], right[90]; } Row;
static Row* g_rows; static int g_nrows, g_caprows;
#define SPECIAL_ON (g_npg)
#define SPECIAL_SEARCH (g_npg + 1)
static char g_query[200];

static void clear_rows(void) {
    for (int i = 0; i < g_nrows; i++) free(g_rows[i].members);
    g_nrows = 0;
}
static Row* add_row(int kind, const char* text, const char* right) {
    if (g_nrows == g_caprows) {
        g_caprows = g_caprows ? g_caprows * 2 : 128;
        g_rows = (Row*)realloc(g_rows, (size_t)g_caprows * sizeof *g_rows);
        if (!g_rows) abort();
    }
    Row* r = &g_rows[g_nrows++]; memset(r, 0, sizeof *r);
    r->kind = kind; r->idx = r->gi = r->sec = -1;
    snprintf(r->text, sizeof r->text, "%s", text);
    snprintf(r->right, sizeof r->right, "%s", right);
    return r;
}
static void add_word(char* out, size_t n, const char* a, const char* b) {
    size_t u = strlen(out);
    if (u < n) snprintf(out + u, n - u, "%s%s%s", u ? ", " : "", a, b);
}
/* a guest of a session can't switch a button-and-switch cheat (the switches are the host's), but keeps its button */
static int button_only(const Ent* e) { return locked(e) && !strcmp(e->kind, "live") && !strcmp(e->mode, "both"); }
/* the right-hand column of a switch: what it is now and what to know about it */
static void state_text(const Ent* e, char* out, size_t n) {
    out[0] = 0;
    if (!strcmp(e->kind, "ui")) { snprintf(out, n, "open"); return; }
    if (locked(e)) { snprintf(out, n, button_only(e) ? "Use" : "locked"); return; }
    int toggle = !strcmp(e->mode, "toggle"), once = !strcmp(e->mode, "once");
    if (e->keys[0] && !once) add_word(out, n, "hold ", e->keys);
    add_word(out, n, once ? "Use" : ent_on(e) ? (toggle ? "Vanished" : "On") : "Off", "");
    if (!once && when_words(e->kind)[0]) add_word(out, n, when_words(e->kind), "");
    if (!strcmp(e->status, "untested")) add_word(out, n, "untested", "");
}
static void group_text(const Row* r, char* out, size_t n) {
    if (locked_kind(g_g[r->gi].kind, "")) { snprintf(out, n, "locked"); return; }
    snprintf(out, n, "Off");
    for (int k = 0; k < r->nm; k++) if (ent_on(&g_e[r->members[k]])) snprintf(out, n, "%s", label(&g_e[r->members[k]]));
}
static void add_entry(int p, int i, char* seen, const char* indent) {
    int special = p == SPECIAL_ON || p == SPECIAL_SEARCH;
    Ent* e = &g_e[i];
    if (!strcmp(e->kind, "blocked")) return;
    if (p != SPECIAL_ON && !who_ok(e)) return;               /* a member / enemy that isn't there */
    if (p == SPECIAL_ON) { if (!ent_on(e)) return; }
    else if (p == SPECIAL_SEARCH) { if (!match_words(e)) return; }
    else if (strcmp(e->cat, g_pg[p]) && strcmp(e->also, g_pg[p])) return;
    char text[170], right[90];
    if (e->gi >= 0) {                                        /* the whole choice is one row */
        int gi = e->gi;
        if (seen[gi]) return;
        seen[gi] = 1;
        if (p == SPECIAL_SEARCH && ++g_found > SEARCH_MAX) return;
        Grp* g = &g_g[gi];
        int all = p == SPECIAL_SEARCH && words_in(g->lt, NULL);
        snprintf(text, sizeof text, "%s%s", indent, g->title);
        Row* r = add_row(R_GROUP, text, ""); r->gi = gi;
        r->members = (int*)malloc((size_t)(g->nmem ? g->nmem : 1) * sizeof *r->members);
        for (int j = 0; j < g->nmem && r->members; j++) {
            Ent* m = &g_e[g->mem[j]];
            if (p == SPECIAL_SEARCH ? (all || match_words(m)) : (special || !strcmp(m->cat, g_pg[p]) || !strcmp(m->also, g_pg[p]))) r->members[r->nm++] = g->mem[j];
        }
        group_text(r, r->right, sizeof r->right);
        return;
    }
    if (p == SPECIAL_SEARCH && ++g_found > SEARCH_MAX) return;
    snprintf(text, sizeof text, "%s%s", indent, p == SPECIAL_ON ? e->name : label(e));
    state_text(e, right, sizeof right);
    Row* r = add_row(!strcmp(e->mode, "once") || !strcmp(e->mode, "toggle") ? R_ONCE : R_CHECK, text, right); r->idx = i;
}
static void build_page(int p) {
    mod_roster(&g_ro);
    clear_rows(); g_found = 0;
    char* seen = (char*)calloc((size_t)g_ng + 1, 1); if (!seen) return;
    if (p == SPECIAL_SEARCH) split_query(g_query);
    if (p == SPECIAL_ON || p == SPECIAL_SEARCH) { for (int i = 0; i < g_ne; i++) add_entry(p, i, seen, ""); }
    else if (p >= 0 && p < g_npg) {                          /* what has no section on top, then each section and, when open, its rows */
        const char* pg = g_pg[p];
        for (int i = 0; i < g_ne; i++) if (sec_of(pg, &g_e[i]) < 0) add_entry(p, i, seen, "");
        for (int s = 0; s < g_nsec; s++) {
            if (strcmp(g_sec[s].cat, pg)) continue;
            int nvis = 0; for (int i = 0; i < g_ne; i++) if (sec_of(pg, &g_e[i]) == s && strcmp(g_e[i].kind, "blocked") && who_ok(&g_e[i])) nvis++;
            if (!nvis) continue;
            int battle = !strcmp(pg, "Live battle"), open = battle || sec_open(s), total = 0, on = 0;
            char lab[150], text[170], right[90] = "";
            sec_label(g_sec[s].title, lab, sizeof lab);
            if (battle && !strncmp(g_sec[s].title, "Enemy ", 6)) {      /* the enemy by name, when the list knows it */
                int k = g_sec[s].title[6] - '1';
                const char* who = k >= 0 && k < 6 && g_ro.enemy[k] ? enemy_name(k) : NULL;
                if (who) snprintf(lab, sizeof lab, "%.60s \xC2\xB7 %d HP", who, g_ro.enemy_hp[k]);
            }
            page_count(pg, s, &total, &on);
            snprintf(text, sizeof text, "%s%s", battle ? "" : open ? "- " : "+ ", lab);
            if (!battle) { if (on) snprintf(right, sizeof right, "%d of %d on", on, total); else snprintf(right, sizeof right, "%d cheat%s", total, total == 1 ? "" : "s"); }
            Row* r = add_row(battle ? R_TEXT : R_HEAD, text, right); r->sec = s;
            if (open) for (int i = 0; i < g_ne; i++) if (sec_of(pg, &g_e[i]) == s) add_entry(p, i, seen, "   ");
        }
    }
    free(seen);
}
static int page_named(const char* name) {
    for (int i = 0; i < g_npg; i++) if (!strcmp(g_pg[i], name)) return i;
    return -1;
}
static int g_explain;
static void build_top(void) {
    mod_roster(&g_ro);
    clear_rows();
    char right[90];
    int on = 0;
    build_page(SPECIAL_ON); on = g_nrows; clear_rows();
    add_row(R_SEARCH, "Search...", "");
    snprintf(right, sizeof right, "%d on", on);
    add_row(R_ENABLED, "Enabled", right);
    for (int i = 0; i < g_npg; i++) {
        if (!strcmp(g_pg[i], "Live battle")) continue;
        int total = 0, n = 0;
        int has = 0; for (int k = 0; k < g_ne && !has; k++) has = on_page(&g_e[k], g_pg[i]);
        if (!has) continue;
        page_count(g_pg[i], -1, &total, &n);
        right[0] = 0; if (n) snprintf(right, sizeof right, "%d on", n);
        add_row(R_PAGE, g_pg[i], right)->idx = i;
    }
    add_row(R_SHARE, "Share what is on", "");
    add_row(R_IMPORT, "Import from the clipboard", "");
    add_row(R_EXPLAIN, "Explanations", g_explain ? "On" : "Off");
}

/* ---------------------------------------------------------------- the screens */
enum { S_NONE, S_TOP, S_PAGE, S_CHOICE, S_SEARCH, S_CHEAT, S_RESTART, S_INFO, S_IMPORT };
enum { W_NONE, W_LIST, W_TEXT, W_DIALOG };
static volatile int g_want = -1;                  /* a menu entry was chosen: the face to open */
static int g_screen, g_wait, g_back;              /* g_back: where a message or a choice returns to */
static int g_page, g_sel_top, g_sel_page;
static int g_entry;                               /* the cheat a question is about */
static Row g_choice;                              /* the choice being picked from (its own copy of the members) */
static char g_note[220], g_info_title[200], g_info[2200];
static int* g_import; static int g_nimport;
static int g_cheat_buttons;                       /* S_CHEAT: 2 = [switch, back], 3 = [switch, use, back] */
static int g_asking;                              /* a question that came by itself is on the screen */

void mod_cheatwin_show(void) { g_want = 0; }      /* menu: Cheats > Cheats... */
void mod_battle_show(void) { g_want = 1; }        /* menu: Cheats > Battle cheats... */

static void list_rows(const ModUi* ui, const char* title, int sel, const char* foot) {
    const char** items = (const char**)malloc((size_t)(g_nrows + 1) * sizeof *items);
    const char** rights = (const char**)malloc((size_t)(g_nrows + 1) * sizeof *rights);
    if (items && rights) {
        for (int i = 0; i < g_nrows; i++) { items[i] = g_rows[i].text; rights[i] = g_rows[i].right; }
        if (sel >= g_nrows) sel = g_nrows - 1;
        if (sel < 0) sel = 0;
        ui->menu_open();
        ui->list(title, items, rights, g_nrows, sel, g_note[0] ? g_note : foot);
        g_wait = W_LIST;
    }
    free(items); free(rights);
}
static void dialog(const ModUi* ui, const char* title, const char* text, const char* a, const char* b, const char* c, int def, int cancel) {
    const char* btn[3] = { a, b, c };
    ui->dialog(title, text, btn, c ? 3 : b ? 2 : 1, def, cancel);
    g_wait = W_DIALOG;
}
static void info(const char* title, const char* text, int back) {
    snprintf(g_info_title, sizeof g_info_title, "%s", title);
    snprintf(g_info, sizeof g_info, "%s", text);
    g_back = back; g_screen = S_INFO;
}
static const char* switch_word(const Ent* e) {
    if (!strcmp(e->mode, "once")) return "Use";
    return ent_on(e) ? "Switch off" : "Switch on";
}
static void show(const ModUi* ui) {
    g_wait = W_NONE;
    switch (g_screen) {
    case S_TOP: build_top(); list_rows(ui, "Cheats", g_sel_top, "Save first. Changes work back in the game."); break;
    case S_PAGE: {
        build_page(g_page);
        char title[260];
        if (g_page == SPECIAL_SEARCH) snprintf(title, sizeof title, "Search: %.150s%s", g_query, g_found > SEARCH_MAX ? " (the first 60)" : "");
        else snprintf(title, sizeof title, "%s", g_mode == 1 ? "Battle cheats" : g_page == SPECIAL_ON ? "Enabled" : g_page >= 0 ? g_pg[g_page] : "Cheats");
        if (g_mode == 1 && !g_ro.inbattle) { clear_rows(); add_row(R_TEXT, "Not in a battle: these work during a fight", ""); }
        else if (!g_nrows) add_row(R_TEXT, g_page == SPECIAL_SEARCH ? "Nothing found" : g_page == SPECIAL_ON ? "Nothing is switched on" : "Nothing here now", "");
        list_rows(ui, title, g_sel_page, "A / Enter: switch     B / Esc: back");
        break;
    }
    case S_CHOICE: {
        Row* c = &g_choice; int cur = 0;
        clear_rows();
        add_row(R_TEXT, "Off", "");
        for (int k = 0; k < c->nm; k++) {
            const Ent* m = &g_e[c->members[k]];
            if (ent_on(m)) cur = k + 1;
            add_row(R_TEXT, label(m), ent_on(m) ? "on" : !strcmp(m->status, "untested") ? "untested" : "");
        }
        if (!cur) snprintf(g_rows[0].right, sizeof g_rows[0].right, "on");
        list_rows(ui, g_g[c->gi].title, cur, "Only one of these can be on.");
        break;
    }
    case S_SEARCH: ui->menu_open(); ui->text("Search cheats", "Words from the cheat's name or its page. All of them have to fit.", g_query, 60); g_wait = W_TEXT; break;
    case S_CHEAT: {
        const Ent* e = &g_e[g_entry];
        char text[2200], tags[500] = "";
        if (e->keys[0]) add_word(tags, sizeof tags, "hold ", e->keys);
        if (when_words(e->kind)[0]) add_word(tags, sizeof tags, when_words(e->kind), "");
        if (!strcmp(e->status, "untested")) add_word(tags, sizeof tags, "untested: save first", "");
        if (e->note[0]) add_word(tags, sizeof tags, e->note, "");
        snprintf(text, sizeof text, "%.1500s%s%s", e->about, e->about[0] && tags[0] ? "\n\n" : "", tags);
        int both = !strcmp(e->kind, "live") && !strcmp(e->mode, "both");
        g_cheat_buttons = both ? 3 : 2;
        if (both) dialog(ui, label(e), text, switch_word(e), "Use now", "Back", 0, 2);
        else dialog(ui, label(e), text, switch_word(e), "Back", NULL, 0, 1);
        break;
    }
    case S_RESTART: {
        const char* msg = !strcmp(g_e[g_entry].kind, "launch")
            ? "This setting only takes effect when the game starts again.\n\nRestart the game now? Progress you have not saved is lost: save first."
            : "This cheat is built into the game: the game has to be rebuilt (a few minutes, in the background) and started again.\n\nRebuild and restart now? Progress you have not saved is lost: save first.";
        dialog(ui, "Restart needed", msg, "Restart now", "Later", NULL, 1, 1);
        break;
    }
    case S_INFO: dialog(ui, g_info_title, g_info, "OK", NULL, NULL, 0, 0); break;
    case S_IMPORT: {
        char msg[400];
        snprintf(msg, sizeof msg, "Switch on the %d cheat%s from the shared settings?\n\nEverything that is on now is switched off first.", g_nimport, g_nimport == 1 ? "" : "s");
        dialog(ui, "Import", msg, "Switch on", "Cancel", NULL, 0, 1);
        break;
    }
    default: break;
    }
}

/* a switch that only counts after a restart or a rebuild: ask */
static void maybe_restart(int i, int back) {
    if (strcmp(g_e[i].kind, "launch") && strcmp(g_e[i].kind, "code")) return;
    g_entry = i; g_back = back; g_screen = S_RESTART;
}
/* switch a cheat (state + game); 0 when that isn't possible, with a message */
static int change(int i, int on, int back) {
    Ent* e = &g_e[i];
    if (!strcmp(e->kind, "code") && e->file[0]) { info(label(e), "This one is switched in its file (mods/system/cheats) and needs a rebuild.", back); return 0; }
    if (locked(e)) { info(label(e), lock_why(e), back); return 0; }
    apply(i, on);
    snprintf(g_note, sizeof g_note, "%s: %.150s", on ? "Switched on" : "Switched off", e->name);
    maybe_restart(i, back);
    return 1;
}
static void use_now(int i) {
    EnterCriticalSection(&g_cs); send_run(i); LeaveCriticalSection(&g_cs);
    snprintf(g_note, sizeof g_note, "Used: %.150s", g_e[i].name);
}
static void open_battle(void) { g_mode = 1; g_page = page_named("Live battle"); g_sel_page = 0; g_screen = S_PAGE; }

/* a row of a page was chosen */
static void choose_row(int at) {
    if (at < 0 || at >= g_nrows) return;
    Row* r = &g_rows[at];
    g_sel_page = at;
    if (r->kind == R_HEAD) {
        char k[300]; sec_key(r->sec, k, sizeof k);
        EnterCriticalSection(&g_cs); st_set("open", k, !st_has("open", k)); st_save(); LeaveCriticalSection(&g_cs);
    } else if (r->kind == R_GROUP) {
        if (locked_kind(g_g[r->gi].kind, "")) { info(g_g[r->gi].title, lock_why_kind2(g_g[r->gi].kind), S_PAGE); return; }
        free(g_choice.members);
        g_choice = *r; r->members = NULL;                    /* the choice keeps them */
        g_screen = S_CHOICE;
    } else if (r->kind == R_CHECK || r->kind == R_ONCE) {
        Ent* e = &g_e[r->idx];
        if (!strcmp(e->kind, "ui")) { open_battle(); return; }
        if (button_only(e)) { use_now(r->idx); return; }
        if (locked(e)) { info(label(e), lock_why(e), S_PAGE); return; }
        if (g_explain || (!strcmp(e->kind, "live") && !strcmp(e->mode, "both"))) { g_entry = r->idx; g_screen = S_CHEAT; return; }
        if (!strcmp(e->mode, "once")) use_now(r->idx);
        else change(r->idx, !ent_on(e), S_PAGE);
    }
}

static void import_clip(const ModUi* ui) {
    char* clip = ui->clip_get();
    int missing = 0;
    free(g_import); g_import = (int*)calloc((size_t)g_ne + 1, sizeof *g_import);
    int found = g_import ? read_shared(clip, g_import, &missing) : -1;
    free(clip);
    if (found < 0) info("Import", "The clipboard has no shared cheat settings.\n\nCopy the whole line a friend sent you (it has DQIX-CHEATS in it), then choose Import again.", S_TOP);
    else if (!found) info("Import", "None of the shared cheats is in this game's list (a different game version or an older mods folder?).", S_TOP);
    else { g_nimport = found; g_screen = S_IMPORT; }
}

static void list_chosen(const ModUi* ui, int at) {
    switch (g_screen) {
    case S_TOP:
        if (at < 0 || at >= g_nrows) { g_screen = S_NONE; return; }
        g_sel_top = at; g_sel_page = 0; g_note[0] = 0;
        switch (g_rows[at].kind) {
        case R_SEARCH: g_screen = S_SEARCH; return;
        case R_ENABLED: g_page = SPECIAL_ON; g_screen = S_PAGE; return;
        case R_PAGE: g_page = g_rows[at].idx; g_screen = S_PAGE; return;
        case R_EXPLAIN: g_explain = !g_explain; return;
        case R_SHARE: {
            int count; char* line = share_line(&count);
            if (!line) snprintf(g_note, sizeof g_note, "Nothing is switched on: there is nothing to share yet.");
            else {
                ui->clip_set(line); free(line);
                snprintf(g_note, sizeof g_note, "Copied %d cheat%s to the clipboard: your friends copy it and choose Import.", count, count == 1 ? "" : "s");
            }
            return;
        }
        case R_IMPORT: import_clip(ui); return;
        default: return;
        }
    case S_PAGE:
        if (at < 0) {
            g_note[0] = 0;
            if (g_mode) g_screen = S_NONE; else g_screen = S_TOP;
            return;
        }
        choose_row(at); return;
    case S_CHOICE:
        g_screen = S_PAGE;
        if (at < 0) return;
        if (at == 0) {
            for (int k = 0; k < g_choice.nm; k++) { int m = g_choice.members[k]; if (ent_on(&g_e[m])) change(m, 0, S_PAGE); }
        } else if (at - 1 < g_choice.nm) change(g_choice.members[at - 1], 1, S_PAGE);
        return;
    default: g_screen = S_NONE; return;
    }
}

static void dialog_chosen(const ModUi* ui, int b) {
    switch (g_screen) {
    case S_CHEAT: {
        const Ent* e = &g_e[g_entry];
        g_screen = S_PAGE;
        if (b == 0) { if (!strcmp(e->mode, "once")) use_now(g_entry); else change(g_entry, !ent_on(e), S_PAGE); }
        else if (b == 1 && g_cheat_buttons == 3) use_now(g_entry);
        return;
    }
    case S_RESTART:
        g_screen = g_back;
        if (b != 0) return;
        if (!strcmp(g_e[g_entry].kind, "launch")) { launch_env_clear(); ui->restart(); }
        return;
    case S_INFO: g_screen = g_back; return;
    case S_IMPORT: {
        g_screen = S_TOP;
        if (b == 0 && g_import) {
            int restart = apply_wanted(g_import);
            snprintf(g_note, sizeof g_note, "Imported: %d cheat%s on.", g_nimport, g_nimport == 1 ? "" : "s");
            if (restart >= 0) maybe_restart(restart, S_TOP);
        }
        free(g_import); g_import = NULL;
        return;
    }
    default: g_screen = S_NONE; return;
    }
}

void mod_ui_tick(const ModUi* ui) {
    int want = g_want;
    if (want >= 0 && !g_asking) {                    /* a menu entry: open that face from the start */
        g_want = -1;
        ready();
        g_note[0] = 0; g_query[0] = 0; g_sel_top = 0; g_sel_page = 0; g_mode = want;
        if (!g_loaded) info("Cheats", "The list of cheats and codes is missing: it's made when the game is built from your ROM "
                            "(BUILD.bat, or Help > Check for updates). The game's own cheats are in the Cheats menu as before.", S_NONE);
        else {
            EnterCriticalSection(&g_cs); load_state(); LeaveCriticalSection(&g_cs);
            if (want == 1) open_battle();
            else g_screen = S_TOP;
        }
        show(ui);
        return;
    }
    if (g_asking) {                                  /* a question that came by itself */
        int b = ui->dialog_result();
        if (b < 0) return;
        int what = g_asking; g_asking = 0;
        (void)what; (void)b;
        if (g_screen != S_NONE) show(ui);            /* what it covered */
        return;
    }
    if (g_ask && g_wait != W_DIALOG && !ui->busy()) {     /* (not over a message that is already there) */
        mutex_lock(&g_am);
        int what = g_ask; g_ask = ASK_NONE;
        char text[sizeof g_ask_text]; memcpy(text, g_ask_text, sizeof text);
        mutex_unlock(&g_am);
        g_asking = what;
        dialog(ui, "Cheats", text, "OK", NULL, NULL, 0, 0);
        return;
    }
    if (g_screen == S_NONE) return;
    if (g_wait == W_LIST) {
        int r = ui->list_result();
        if (r == -2) { ui->menu_open(); return; }
        list_chosen(ui, r);
    } else if (g_wait == W_TEXT) {
        char t[200] = "";
        int r = ui->text_result(t, sizeof t);
        if (r == -2) { ui->menu_open(); return; }
        for (char* c = t; *c; c++) if ((unsigned char)*c < 128) *c = (char)tolower((unsigned char)*c);
        char* a = t; while (*a == ' ') a++;
        size_t l = strlen(a); while (l && a[l - 1] == ' ') a[--l] = 0;
        g_screen = S_TOP;
        if (r == 1 && a[0]) { snprintf(g_query, sizeof g_query, "%s", a); g_page = SPECIAL_SEARCH; g_sel_page = 0; g_screen = S_PAGE; }
    } else if (g_wait == W_DIALOG) {
        int b = ui->dialog_result();
        if (b < 0) return;
        dialog_chosen(ui, b);
    }
    show(ui);
}

/* ---------------------------------------------------------------- program start, and the thread that watches the game */
static char g_test_id[200], g_test_search[400], g_test_import[4000];

static void test_search(void) {
    char all[400]; snprintf(all, sizeof all, "%s", g_test_search);
    for (char* q = all, *next; q && *q; q = next) {
        next = strchr(q, ';'); if (next) *next++ = 0;
        clock_t a = clock();
        snprintf(g_query, sizeof g_query, "%.199s", q); build_page(SPECIAL_SEARCH);
        clock_t b = clock();
        int bad = 0, members = 0;
        for (int i = 0; i < g_nrows; i++) {
            Row* r = &g_rows[i];
            if (r->kind == R_GROUP) { int title = words_in(g_g[r->gi].lt, NULL); for (int k = 0; k < r->nm; k++) { members++; if (!title && !match_words(&g_e[r->members[k]])) bad++; } }
            else if (r->idx >= 0 && !match_words(&g_e[r->idx])) bad++;
        }
        fprintf(stderr, "cheatwin search: q=%s rows=%d found=%d members=%d bad=%d ms=%.1f\n", q, g_nrows, g_found, members, bad,
                (double)(b - a) * 1000.0 / CLOCKS_PER_SEC);
    }
}
/* the same hooks as the Windows window, without a window: the page is built and its row is switched */
static void test_run(void) {
    if (g_test_import[0]) {
        if (strcmp(g_test_import, "-")) {
            int* want = (int*)calloc((size_t)g_ne + 1, sizeof *want); int missing = 0;
            int found = want ? read_shared(g_test_import, want, &missing) : -1;
            if (found > 0) apply_wanted(want);
            free(want);
            fprintf(stderr, "cheatwin import: found=%d missing=%d\n", found, missing);
        }
        int count; char* line = share_line(&count);
        fprintf(stderr, "cheatwin share: count=%d %s\n", count, line ? line : "");
        free(line);
        return;
    }
    if (g_test_search[0]) { test_search(); return; }
    int now = !strncmp(g_test_id, "now:", 4);
    const char* id = g_test_id + (now ? 4 : 0);
    int idx = -1; for (int i = 0; i < g_ne; i++) if (!strcmp(g_e[i].id, id)) idx = i;
    if (idx < 0) { fprintf(stderr, "cheatwin test: no entry %s\n", id); return; }
    g_mode = face_id(g_test_id);
    int p = page_named(g_e[idx].cat);
    if (p < 0) { fprintf(stderr, "cheatwin test: no page for %s\n", id); return; }
    int s = sec_of(g_pg[p], &g_e[idx]);
    if (g_mode != 1 && s >= 0 && !sec_open(s)) { char k[300]; sec_key(s, k, sizeof k); st_set("open", k, 1); }
    build_page(p);
    if (locked(&g_e[idx])) { fprintf(stderr, "cheatwin test: locked %s\n", id); return; }
    for (int i = 0; i < g_nrows; i++) {
        Row* r = &g_rows[i];
        int mine = r->idx == idx && (r->kind == R_CHECK || r->kind == R_ONCE);
        for (int q = 0; r->kind == R_GROUP && q < r->nm; q++) mine |= r->members[q] == idx;
        if (!mine) continue;
        if (now) { use_now(idx); fprintf(stderr, "cheatwin test: did it now %s\n", id); }
        else { apply(idx, 1); fprintf(stderr, "cheatwin test: switched on %s\n", g_test_id); }
        return;
    }
    if (g_mode == 1) {                                        /* a headless game is in no battle: as the cards do it */
        if (now) { use_now(idx); fprintf(stderr, "cheatwin test: did it now %s\n", id); } else { apply(idx, 1); fprintf(stderr, "cheatwin test: switched on %s\n", id); }
        return;
    }
    fprintf(stderr, "cheatwin test: no row for %s\n", id);
}

static void* agent(void* unused) {
    uint32_t last = 0;
    const char* t = getenv("DQIX_CHEATWIN_TEST");
    if (t && *t) { const char* c = strchr(t, ','); snprintf(g_test_id, sizeof g_test_id, "%.*s", c ? (int)(c - t) : (int)strlen(t), t); }
    t = getenv("DQIX_CHEATWIN_SEARCH");
    if (t && *t && !g_test_id[0]) { const char* c = strchr(t, ','); snprintf(g_test_search, sizeof g_test_search, "%.*s", c ? (int)(c - t) : (int)strlen(t), t); }
    t = getenv("DQIX_CHEATWIN_IMPORT");
    if (t && *t && !g_test_id[0] && !g_test_search[0]) snprintf(g_test_import, sizeof g_test_import, "%s", t);
    const char* d = getenv("DQIX_CHEATWIN_DELAY");
    int test_in = g_test_id[0] || g_test_search[0] || g_test_import[0] ? (d && *d ? atoi(d) : 1500) : -1;
    int was = 0, no_host = getenv("DQIX_AR_NO_HOST_CHEATS") != NULL, fake = getenv("DQIX_CHEATWIN_FAKE_SESSION") != NULL;
    for (;;) {
        nap(200);
        uint32_t g = mod_cheats_gen();
        SessionInfo si; session_info(&si);
        int ses = si.state == 3, fol = ses && !si.host && si.me > 0 && !no_host;
        if (fake) ses = 1;                                   /* test hook: locks the rows as in a session */
        if (ses != (int)g_ses) g_ses = ses;
        if (fol != was) {                                    /* joined (the host's cheats instead of mine) or the session ended (mine again) */
            was = fol; last = g; g_nmir = 0; g_mir_seq = 0;
            uint16_t all[1] = { (uint16_t)(4 << 12) }; post_words(all, 1);
            if (fol) {
                if (!g_hon) g_hon = (uint8_t*)calloc((size_t)(g_ne ? g_ne : 1), 1);
                if (g_hon) { memset(g_hon, 0, (size_t)g_ne); g_fol = 1; }
            } else { g_fol = 0; if (g_hon) memset(g_hon, 0, (size_t)g_ne); resend_all(); }
        } else if (g != last) { last = g; g_nmir = 0; g_mir_seq = 0; resend_all(); }
        if (fol) follow_sync();
        if (test_in >= 0 && (test_in -= 200) < 0) test_run();
        session_watch(&si);
    }
    return unused;
}

void mod_cheatwin_boot(void) {
    if (getenv("DQIX_CHEATWIN_OFF")) return;                 /* tests: nothing is sent or set by itself */
    ready();
    if (!g_loaded) return;
    load_state();
    migrate_state();
    for (int i = 0; i < g_ne; i++)                           /* options for the next start: set before the game reads them */
        if (!strcmp(g_e[i].kind, "launch") && ent_on(&g_e[i]) && strchr(g_e[i].env, '=')) {
            char nm[300]; snprintf(nm, sizeof nm, "%s", g_e[i].env);
            char* eq = strchr(nm, '='); *eq = 0; core_setenv(nm, eq + 1);
        }
    thread_start(agent, NULL);
}
