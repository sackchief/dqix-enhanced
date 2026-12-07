/* Battle log (Mods > Battle log, off by default): every line the game shows in
 * the current battle ("Riastea casts Crack!", "Does 126 points of damage to
 * the gramarye gruffon.", ...) in order, the last ones in a panel in the top
 * right corner (the enemy info panel takes its place while Examine is open);
 * it starts empty with each battle. The party's lines light blue, the
 * monsters' orange, numbers yellow, a line between the turns; the whole
 * battle is kept: the mouse wheel over the panel, Page Up / Page Down scroll
 * back, End (or scrolling down) follows the battle again. battle_log.ini sets
 * how many lines the panel shows, and keep_file = 1 also keeps the last 5
 * battles, each in a file named after the time it was saved
 * (battle_log_2026-12-03_13-34-22.txt, in mods/battle_log/ next to the game).
 *
 * The lines are the game's own, read as it shows them (nothing about the game
 * is kept in this project): the text system's message object, the word at
 * 0x0210781C (the same in the USA and the European version), holds the
 * message being shown at +0x2EA8 as the game's text (UTF-8 letters, <'e> and
 * the like for the others), each line ended by the bytes 01 FF. In a battle
 * (overlay 0 in memory) only the battle's lines are shown there. Read once a
 * frame: a new message (one that differs from the last) adds its lines.
 * See dq9_rom_modding, docs/code/battle.md. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include "battle_log.h"
#include "enemy_info.h"
#include "nds.h"
#include "romfs.h"
#include "text.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>                          /* (FindFirstFileA: the battles' files) */
#undef near                                   /* (windows.h's; not a name here) */
#undef far
#else
#include <dirent.h>
#endif

uint64_t overlays_loaded_mask(void);          /* dispatch.c: bit n = overlay n is in memory */

#define GAMESTATE 0x020F33D8u
#define MSG_OBJ 0x0210781Cu                   /* the text system's message object */
#define MSG_TEXT 0x2EA8u                      /* its message, as shown */
#define MSG_MAX 600

static int g_on = 1;
static int g_lines = 10, g_file = 1;          /* battle_log.ini (keep_file: files only while the battle log is on) */
static int g_follow = 1;                       /* battle_log.ini: the background as see-through as the small screen */
static float g_opacity = 1.0f, g_drawn_op = -1;  /* ...that (widescreen's small screen, O), 0.1-1; as last drawn */
static char g_dir[1024] = "mods/battle_log/"; /* the ini's folder: the battles' files go there (battle_log_load sets it) */
static char g_ini_path[1024] = "mods/battle_log/battle_log.ini";
static char g_newest[1100];

void battle_log_set(int on) { g_on = on; }
void battle_log_opacity(float a) { g_opacity = a < 0.1f ? 0.1f : a > 1 ? 1 : a; }

static const char* const INI_TEXT =
    "# DQIX battle log (Mods > Battle log): the lines the game shows in battles, in order.\n"
    "# How many of the last lines the panel in the top right corner shows (0: no panel)\n"
    "lines = %d\n"
    "# Also keep the last 5 battles in files next to this one, each named after the time it was saved,\n"
    "# e.g. battle_log_2026-12-03_13-34-22.txt (a sixth deletes the oldest): 1 or 0 (0: only the current battle, in the panel)\n"
    "keep_file = %d\n"
    "# The panel's background as see-through as widescreen's small screen (O, or small_screen_opacity in\n"
    "# settings.ini: 100, 75, 50 or 25%%; the text stays as it is): 1 or 0 (0: always the same)\n"
    "follow_small_screen_opacity = %d\n"
    "version = 4\n";

void battle_log_load(const char* path) {
    {   /* the battles' files: in the ini's folder */
        const char* sl = strrchr(path, '/'); const char* bs = strrchr(path, '\\'); if (bs > sl) sl = bs;
        int n = sl ? (int)(sl - path + 1) : 0;
        snprintf(g_dir, sizeof g_dir, "%.*s", n, path);
        snprintf(g_ini_path, sizeof g_ini_path, "%s", path);
    }
    FILE* f = fopen(path, "r");
    if (!f) {                                                   /* not there yet: write it with the defaults */
        f = fopen(path, "w");
        if (f) { fprintf(f, INI_TEXT, g_lines, g_file, g_follow); fclose(f); }
        return;
    }
    char line[256];
    while (fgets(line, sizeof line, f)) {
        char key[64], val[64];
        if (line[0] == '#' || sscanf(line, " %63[a-z_] = %63s", key, val) != 2) continue;
        int v = atoi(val); if (v < 0) v = 0;
        if (!strcmp(key, "lines")) g_lines = v > 40 ? 40 : v;
        else if (!strcmp(key, "keep_file")) g_file = v != 0;
        else if (!strcmp(key, "follow_small_screen_opacity")) g_follow = v != 0;
    }
    fclose(f);
}

/* ---------------------------------------------------------------- the game's memory */
static int valid(uint32_t a) { return (a >> 22) == (0x02000000u >> 22); }
static uint8_t r8(uint32_t a) { return g_main_ram[(a - 0x02000000u) & (MAIN_RAM_SIZE - 1)]; }
static uint32_t r32(uint32_t a) { return (uint32_t)r8(a) | (uint32_t)r8(a + 1) << 8 | (uint32_t)r8(a + 2) << 16 | (uint32_t)r8(a + 3) << 24; }

/* A battle: its menu object exists (BATTLE_MENU, overlay 0's) from the battle's start until after the
 * rewards and level-ups, and only then. (Overlay 0 and the party's data stay in memory in the field too:
 * checking only those, a "battle" began when the game was loaded and never ended, so the file was only
 * written when the game quit, with the field's messages in it.) */
#define BATTLE_MENU 0x02184290u                                 /* overlay 0: the battle menu (see enemy_info.c) */
static int in_battle(void) { return (overlays_loaded_mask() & 1) && valid(r32(BATTLE_MENU)) && valid(r32(GAMESTATE + 8)); }

/* the message being shown, as the game holds it (up to the first 0) */
static void message(char* out, int cap) {
    out[0] = 0;
    uint32_t o = r32(MSG_OBJ);
    if (!valid(o)) return;
    int n = 0;
    for (; n < cap - 1; n++) { uint8_t c = r8(o + MSG_TEXT + (uint32_t)n); if (!c) break; out[n] = (char)c; }
    out[n] = 0;
}

/* ---------------------------------------------------------------- the lines */
/* The whole battle's lines (for scrolling back), each with whose it is: a line starting with a party member's
 * name is the party's, one starting with one of the battle's monsters (after an article: "The gramarye
 * gruffon ...") the monsters'; a line with neither ("Does 163 points of damage to ...") goes with the line
 * before (or the party's once no monster is left: the rewards). Between the turns a line "Turn 1", ...: a turn
 * starts with the first line after the battle's top menu (Fight / Examine / Flee: the battle menu's +0x18C is
 * 4, no list open) was shown; the lines before the first menu ("... draws near!") stand above Turn 1. */
enum { K_PARTY, K_MONSTER, K_TURN };
typedef struct { char* s; uint8_t kind; } Line;
#define MAX_LINES 4000                                          /* a battle's (more: the oldest go) */
static Line* g_keep; static int g_n, g_cap_lines;
static int g_battle, g_changed = 1, g_turn, g_menu_seen, g_kind = K_PARTY;
static int g_scroll, g_unseen;                                  /* lines scrolled up from the newest; new ones since */
static char g_last[MSG_MAX];                                    /* the last message read */
static char g_before[MSG_MAX];                                  /* the last message before this battle (not its own) */

static int top_menu(void) {
    uint32_t m = r32(BATTLE_MENU);
    return valid(m) && r8(m + 0x18C) == 4 && !r8(m + 0x346);
}

/* the turn's word in the game's language (1 English, 2 French, 3 German, 4 Italian, 5 Spanish) */
static int lang(void) {
    int l = g_fw_language;
    if (g_rom_size >= 16 && g_rom[15] == 'E' && (l == 3 || l == 4)) l = 1;
    return l >= 1 && l <= 5 ? l : 1;
}
static const char* turn_word(void) {
    static const char* const W[] = { "", "Turn", "Tour", "Runde", "Turno", "Turno" };
    return W[lang()];
}

/* keep_file = 1: the battle's lines collected here and written when it ends (no file opened during a
 * battle), each battle in a file of its own, the last 5 kept (see files_list below). */
static char* g_pending; static size_t g_pend_n, g_pend_cap;
static void file_line(const char* s, int heading) {
    if (!g_file) return;
    char tmp[300];
    if (heading) {
        time_t t = time(NULL); struct tm* tm = localtime(&t); char d[64] = "";
        if (tm) strftime(d, sizeof d, "%Y-%m-%d %H:%M:%S", tm);
        snprintf(tmp, sizeof tmp, "\n=== %s ===\n", d);
    } else snprintf(tmp, sizeof tmp, "%s\n", s);
    size_t n = strlen(tmp);
    if (g_pend_n + n + 1 > g_pend_cap) {
        size_t cap = g_pend_cap ? g_pend_cap * 2 : 4096;
        while (cap < g_pend_n + n + 1) cap *= 2;
        char* p = realloc(g_pending, cap);
        if (!p) return;
        g_pending = p; g_pend_cap = cap;
    }
    memcpy(g_pending + g_pend_n, tmp, n + 1); g_pend_n += n;
}
/* The battles' files: battle_log_<date>_<time>.txt, named after the time each was saved (with - for
 * the time's colons, which Windows doesn't allow in names), so that sorted by name they are sorted by
 * time. Two in the same second: _2, _3 .. after the time (which sorts after it too). */
#define KEEP 5
#define PREFIX "battle_log_"
static int is_ours(const char* name) {                          /* battle_log_YYYY-MM-DD_HH-MM-SS[_N].txt */
    size_t l = strlen(name), p = sizeof PREFIX - 1;
    if (l < p + 19 + 4 || strncmp(name, PREFIX, p) || strcmp(name + l - 4, ".txt")) return 0;
    for (int i = 0; i < 19; i++) {
        char c = name[p + i];
        if (i == 4 || i == 7 || i == 13 || i == 16 ? c != '-' : i == 10 ? c != '_' : (c < '0' || c > '9')) return 0;
    }
    return 1;
}
static int by_name(const void* a, const void* b) { return strcmp((const char*)a, (const char*)b); }
/* the battles' files in dir, oldest first (names only); how many */
static int files_list_in(const char* dir, char (*out)[64], int max) {
    int n = 0;
#ifdef _WIN32
    char pat[1100]; snprintf(pat, sizeof pat, "%s" PREFIX "*.txt", dir);
    WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && is_ours(fd.cFileName) && strlen(fd.cFileName) < 64 && n < max)
            strcpy(out[n++], fd.cFileName);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
#else
    DIR* d = opendir(dir[0] ? dir : ".");
    if (!d) return 0;
    struct dirent* e;
    while ((e = readdir(d)))
        if (is_ours(e->d_name) && strlen(e->d_name) < 64 && n < max) strcpy(out[n++], e->d_name);
    closedir(d);
#endif
    qsort(out, (size_t)n, sizeof out[0], by_name);
    return n;
}
static int files_list(char (*out)[64], int max) { return files_list_in(g_dir, out, max); }
/* the oldest deleted until KEEP are left */
static void files_prune(void) {
    static char names[256][64];
    int n = files_list(names, 256);
    for (int i = 0; i + KEEP < n; i++) {
        char p[1100]; snprintf(p, sizeof p, "%s%s", g_dir, names[i]); remove(p);
    }
}
/* a free name for a file saved at t */
static void file_name(time_t t, char* out, size_t cap) {
    struct tm* tm = localtime(&t); char d[32] = "0000-00-00_00-00-00";
    if (tm) strftime(d, sizeof d, "%Y-%m-%d_%H-%M-%S", tm);
    snprintf(out, cap, "%s" PREFIX "%s.txt", g_dir, d);
    for (int k = 2; k < 100; k++) {
        FILE* f = fopen(out, "r");
        if (!f) return;
        fclose(f);
        snprintf(out, cap, "%s" PREFIX "%s_%d.txt", g_dir, d, k);
    }
}
static void file_flush(void) {
    if (!g_pend_n) return;
    const char* p = g_pending; while (*p == '\n') p++;          /* (without the blank line before the heading) */
    char path[1100]; file_name(time(NULL), path, sizeof path);
    FILE* f = fopen(path, "w");
    if (f) { fwrite(p, 1, g_pend_n - (size_t)(p - g_pending), f); fclose(f); }
    g_pend_n = 0;
    files_prune();
}
/* the newest battle's file, or (none yet) battle_log.ini */
const char* battle_log_file(void) {
    static char names[256][64];
    int n = files_list(names, 256);
    if (n) snprintf(g_newest, sizeof g_newest, "%s%s", g_dir, names[n - 1]);
    else snprintf(g_newest, sizeof g_newest, "%s", g_ini_path);
    return g_newest;
}
void battle_log_save(void) { file_flush(); }

static char g_names[16][64]; static int g_nnames;              /* the monsters seen in this battle (a defeated one too) */
static void clear_lines(void) {
    for (int i = 0; i < g_n; i++) free(g_keep[i].s);
    g_n = 0; g_scroll = g_unseen = 0; g_turn = 0; g_menu_seen = 0; g_kind = K_PARTY; g_nnames = 0;
}

/* Does s start with name (letters compared without case), perhaps after an article of one or two short words? */
static int starts_with_name(const char* s, const char* name) {
    size_t nl = strlen(name);
    if (nl < 2) return 0;
    for (size_t at = 0; s[at] && at <= 14; at++) {
        if (at && s[at - 1] != ' ') continue;                   /* a word's start */
        size_t i = 0;
        while (i < nl && s[at + i] && (s[at + i] | 0x20) == (name[i] | 0x20)) i++;
        if (i == nl) {
            int words = 0; for (size_t k = 0; k < at; k++) if (s[k] == ' ') words++;
            return words <= 2;
        }
    }
    return 0;
}
/* Every monster of the battle gone (defeated or fled), after some were seen: the rewards, the level-ups */
static int battle_won(void) {
    char now[8][64];
    return g_nnames && enemy_info_battle_names(now, 8) == 0;
}
/* A line with the damage a hit did ("Does 86 points of damage to ...", "Dem Uri-Geier werden 86 Punkte
 * Schaden zugefuegt", "Il Magigrifo ha subito 86 punti di danno!"): the hit's, so as the line before (who
 * struck), whoever's name it starts with; the same in every language. */
static int damage_line(const char* s) {
    static const char* const W[] = { "damage", "d\xc3\xa9g\xc3\xa2ts", "Schaden", "danno", "da\xc3\xb1o" };
    int digit = 0; for (const char* p = s; *p; p++) if (*p >= '0' && *p <= '9') { digit = 1; break; }
    if (!digit) return 0;
    for (size_t i = 0; i < sizeof W / sizeof W[0]; i++) if (strstr(s, W[i])) return 1;
    return 0;
}
static int kind_of(const char* s) {
    char now[8][64]; int n = enemy_info_battle_names(now, 8);
    if (damage_line(s)) n = -n - 1;                             /* (the names still taken in below; the colour: as before) */
    for (int i = 0; i < (n < 0 ? -n - 1 : n); i++) {
        int seen = 0; for (int j = 0; j < g_nnames; j++) if (!strcmp(g_names[j], now[i])) { seen = 1; break; }
        if (!seen && g_nnames < 16) snprintf(g_names[g_nnames++], 64, "%s", now[i]);
    }
    if (n < 0) return -1;                                       /* a hit's damage: as the line before */
    for (int i = 0; i < g_nnames; i++) if (starts_with_name(s, g_names[i])) return K_MONSTER;
    if (!n && g_nnames) return K_PARTY;                         /* no monster left: the rewards are the party's */
    for (uint32_t i = 0; i < 4; i++) {                          /* the party: [object + 0x150] + 0x3C, its name */
        uint32_t o = r32(GAMESTATE + 8 + 4 * i), ch = valid(o) ? r32(o + 0x150) : 0;
        if (!valid(ch)) continue;
        char raw[32]; int k = 0;
        for (; k < 31; k++) { uint8_t c = r8(ch + 0x3C + (uint32_t)k); if (!c) break; raw[k] = (char)c; }
        raw[k] = 0;
        char nm[64]; decode_name(raw, nm, sizeof nm);
        if (nm[0] && starts_with_name(s, nm)) return K_PARTY;
    }
    return -1;                                                  /* neither: as the line before */
}

static void push(const char* s, int kind) {
    if (g_n == g_cap_lines) {
        if (g_cap_lines >= MAX_LINES) { free(g_keep[0].s); memmove(g_keep, g_keep + 1, sizeof *g_keep * (size_t)(g_n - 1)); g_n--; }
        else {
            int cap = g_cap_lines ? g_cap_lines * 2 : 128; if (cap > MAX_LINES) cap = MAX_LINES;
            Line* p = realloc(g_keep, sizeof *p * (size_t)cap);
            if (!p) return;
            g_keep = p; g_cap_lines = cap;
        }
    }
    g_keep[g_n].s = strdup(s); g_keep[g_n].kind = (uint8_t)kind;
    if (!g_keep[g_n].s) return;
    g_n++;
    if (g_scroll) { g_scroll++; g_unseen++; }                   /* scrolled back: the view stays where it is */
    g_changed = 1;
}

static uint64_t g_add_frame;                                    /* when the last line came */
static void add(const char* s) {
    /* the same line again right after it (the game shows some messages twice in a row): once */
    if (!g_menu_seen && g_n && g_keep[g_n - 1].kind != K_TURN && !strcmp(g_keep[g_n - 1].s, s) && g_frame - g_add_frame < 90) return;
    g_add_frame = g_frame;
    if (g_menu_seen) {                                          /* the first line after the top menu: a new turn */
        g_menu_seen = 0; g_turn++;
        char t[64]; snprintf(t, sizeof t, "%s %d", turn_word(), g_turn);
        push(t, K_TURN);
        if (getenv("DQIX_BATTLELOG")) fprintf(stderr, "battlelog f%llu ---- %s ----\n", (unsigned long long)g_frame, t);
        char f[80]; snprintf(f, sizeof f, "--- %s ---", t); file_line(f, 0);
    }
    int k = kind_of(s);
    if (k >= 0) g_kind = k;
    push(s, g_kind);
    file_line(s, 0);
    static int log = -1; if (log < 0) log = getenv("DQIX_BATTLELOG") != NULL;   /* tests */
    if (log) fprintf(stderr, "battlelog f%llu [%s] %s\n", (unsigned long long)g_frame, g_kind == K_MONSTER ? "monster" : "party", s);
}

/* The game's punctuation written as codes in its text (as text_hd_glyphs.c names them): French's "<!>"
 * (a space and !), Spanish's "<^!>" (¡), German's quotation marks "<DE99>" ... "<DE66>" (\u201e ... \u201c),
 * and so on, made the letters they stand for; another code of hex digits (2-8) between < and > is left out. */
static const struct { const char* code; const char* text; int fr_space; } CODES[] = {
    { "<!>", "!", 1 }, { "<?>", "?", 1 }, { "<:>", ":", 1 }, { "<;>", ";", 1 }, { "<%>", "%", 1 },
    { "<!_>", "!", 0 }, { "<?_>", "?", 0 }, { "<:_>", ":", 0 }, { "<;_>", ";", 0 }, { "<%_>", "%", 0 }, { "<_%_>", "%", 0 },
    { "<,_>", ",", 0 }, { "<_,>", ",", 0 }, { "<,>", ",", 0 },
    { "<^!>", "\xc2\xa1", 0 }, { "<^?>", "\xc2\xbf", 0 }, { "<_^!>", "\xc2\xa1", 0 }, { "<_^?>", "\xc2\xbf", 0 },
    { "<^!_>", "\xc2\xa1", 0 }, { "<^?_>", "\xc2\xbf", 0 },
    { "<DE99>", "\xe2\x80\x9e", 0 }, { "<DE66>", "\xe2\x80\x9c", 0 },
    { "<,,>", "\xe2\x80\x9e", 0 }, { "<_,,>", "\xe2\x80\x9e", 0 }, { "<,,_>", "\xe2\x80\x9e", 0 },
    { "<66>", "\xe2\x80\x9c", 0 }, { "<99>", "\xe2\x80\x9d", 0 }, { "<_66>", "\xe2\x80\x9c", 0 }, { "<_99>", "\xe2\x80\x9d", 0 },
    { "<66_>", "\xe2\x80\x9c", 0 }, { "<99_>", "\xe2\x80\x9d", 0 },
    { "<6>", "\xe2\x80\x98", 0 }, { "<9>", "\xe2\x80\x99", 0 }, { "<_6>", "\xe2\x80\x98", 0 }, { "<_9>", "\xe2\x80\x99", 0 },
    { "<6_>", "\xe2\x80\x98", 0 }, { "<9_>", "\xe2\x80\x99", 0 }, { "<1>", "\xe2\x80\x99", 0 },
    { "<...>", "\xe2\x80\xa6", 0 }, { "<..._>", "\xe2\x80\xa6", 0 }, { "<-->", "\xe2\x80\x94", 0 }, { "<->", "-", 0 },
    { "<<<>", "\xc2\xab", 0 }, { "<>>>", "\xc2\xbb", 0 }, { "<x>", "\xc3\x97", 0 },
};
static int lang(void);
static void strip_codes(char* s) {
    char out[MSG_MAX]; size_t w = 0;
    int fr = lang() == 2;
    for (const char* r = s; *r && w < sizeof out - 8; ) {
        if (*r == '<') {
            size_t k = 0;
            for (; k < sizeof CODES / sizeof CODES[0]; k++) {
                size_t n = strlen(CODES[k].code);
                if (!strncmp(r, CODES[k].code, n)) {
                    if (fr && CODES[k].fr_space && w && out[w - 1] != ' ') out[w++] = ' ';
                    for (const char* t = CODES[k].text; *t && w < sizeof out - 1; t++) out[w++] = *t;
                    r += n; break;
                }
            }
            if (k < sizeof CODES / sizeof CODES[0]) continue;
            const char* q = r + 1; while (isxdigit((unsigned char)*q)) q++;
            if (*q == '>' && q - r - 1 >= 2 && q - r - 1 <= 8) { r = q + 1; continue; }
        }
        out[w++] = *r++;
    }
    out[w] = 0;
    memcpy(s, out, w + 1);
}

/* A message's lines: ended by 01 FF (any byte under 32 before an FF) or a line break, the game's letters made
 * UTF-8; a line that doesn't end a sentence was wrapped by the game and goes on in the next one. */
static void add_message(const char* m) {
    char raw[MSG_MAX]; int n = 0;
    for (const char* p = m;; p++) {
        int end = !*p || ((unsigned char)*p < 32 && (unsigned char)p[1] == 0xFF) || *p == '\n';
        if (!end) { if ((unsigned char)*p >= 32 && (unsigned char)*p != 0xFF && n < MSG_MAX - 1) raw[n++] = *p; continue; }
        raw[n] = 0;
        if (*p && n && !strchr(".!?:\"", raw[n - 1])) {           /* a sentence the game wrapped onto the next line: joined */
            if (n < MSG_MAX - 1) raw[n++] = ' ';
            if ((unsigned char)p[1] == 0xFF) p++;
            continue;
        }
        if (n) {
            char out[256]; decode_name(raw, out, sizeof out);
            strip_codes(out);
            int blank = 1; for (const char* q = out; *q; q++) if (*q != ' ') { blank = 0; break; }
            if (!blank) add(out);
        }
        n = 0;
        if (!*p) break;
        if ((unsigned char)p[1] == 0xFF) p++;
    }
}

void battle_log_frame(void) {
    if (!g_on || !g_rom) return;
    char m[MSG_MAX]; message(m, sizeof m);
    if (!in_battle()) {
        if (g_battle) { g_battle = 0; g_changed = 1; file_flush(); }
        snprintf(g_before, sizeof g_before, "%s", m);
        return;
    }
    if (!g_battle) {                                            /* a battle starts */
        g_battle = 1; clear_lines(); g_changed = 1;
        file_line(NULL, 1);
        snprintf(g_last, sizeof g_last, "%s", g_before);        /* what was shown before isn't this battle's */
    }
    if (top_menu() && g_n && !battle_won()) g_menu_seen = 1;   /* (it shows for a moment before the battle's first lines too, */
                                                                /* and on and off while the rewards are shown: no turns then) */
    if (strcmp(m, g_last)) {
        snprintf(g_last, sizeof g_last, "%s", m);
        if (m[0]) add_message(m);
    }
}

/* Scrolling back: notches > 0 older lines, < 0 newer; 0: back to the newest (End). */
void battle_log_scroll(int notches) {
    int s = notches ? g_scroll + notches : 0;
    if (s > g_n - 1) s = g_n - 1;
    if (s < 0) s = 0;
    if (s != g_scroll) { g_scroll = s; g_changed = 1; }
    if (!g_scroll && g_unseen) { g_unseen = 0; g_changed = 1; }
}

/* ---------------------------------------------------------------- the panel */
static uint32_t* g_rgb; static uint8_t* g_a; static uint8_t* g_out;
static uint32_t* g_base;                       /* the backgrounds' colours (fill): where g_rgb differs, text was drawn */
static int g_cap, LW, LH, g_rect[4], g_shown, g_ww, g_wh;
int battle_log_shown(int* rect) { if (rect) memcpy(rect, g_rect, sizeof g_rect); return g_shown; }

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

/* the panel's title and "n new below" in the game's language */
static const char* title(void) {
    static const char* const W[] = { "", "Battle log", "Journal de combat", "Kampfprotokoll", "Registro di battaglia", "Registro de combate" };
    return W[lang()];
}
static const char* new_below(void) {
    static const char* const W[] = { "", "%d new below (End)", "%d nouvelles en bas (Fin)", "%d neue unten (Ende)", "%d nuove sotto (Fine)", "%d nuevas abajo (Fin)" };
    return W[lang()];
}

/* A line wrapped at max_w, its numbers (and a % or the like right after them) in the highlight colour.
 * draw 0: only measured. Returns the y under it. */
static int rich(int x, int y, int max_w, float px, uint32_t c, uint32_t hl, const char* s, int lh, int draw) {
    int cx = 0;
    const char* p = s;
    while (*p) {
        const char* w0 = p; while (*p == ' ') p++;
        const char* w1 = p; while (*p && *p != ' ') p++;
        char word[256]; size_t n = (size_t)(p - w0) < sizeof word - 1 ? (size_t)(p - w0) : sizeof word - 1;
        memcpy(word, w0, n); word[n] = 0;
        int ww = text_width(px, word);
        if (cx && cx + ww > max_w) {                            /* on the next row, without its spaces */
            y += lh; cx = 0;
            n = (size_t)(p - w1) < sizeof word - 1 ? (size_t)(p - w1) : sizeof word - 1; memcpy(word, w1, n); word[n] = 0;
            ww = text_width(px, word);
        }
        if (draw) {                                             /* runs of digits in the highlight colour */
            const char* q = word; int dx = x + cx;
            while (*q) {
                int dig = *q >= '0' && *q <= '9';
                const char* r = q; while (*r && ((*r >= '0' && *r <= '9') == dig || (dig && (*r == ',' || *r == '.') && r[1] >= '0' && r[1] <= '9'))) r++;
                char run[256]; size_t rn = (size_t)(r - q); memcpy(run, q, rn); run[rn] = 0;
                text_draw(g_rgb, LW, LH, dx, y, px, dig ? hl : c, run);
                dx += text_width(px, run); q = r;
            }
        }
        cx += ww;
    }
    return y + lh;
}

const uint8_t* battle_log_draw(int ww, int wh, int* rect) {
    rect[0] = rect[1] = rect[2] = rect[3] = 0;
    if (!g_on || !g_lines || !g_battle || !g_n || !text_ready()) { g_shown = 0; return NULL; }
    float op = g_follow ? g_opacity : 1.0f;                     /* the backgrounds' opacity (the text's stays) */
    if (g_shown && !g_changed && ww == g_ww && wh == g_wh && op == g_drawn_op) { memcpy(rect, g_rect, sizeof g_rect); return NULL; }

    float px = wh * 0.029f; if (px < 17) px = 17; if (px > 34) px = 34;   /* (as the enemy info's, about 30% over the first size) */
    int m = (int)(wh / 96.0f + 0.5f), pad = (int)(px * 0.55f);  /* from the corner: as the small screen (2 DS pixels) */
    if (m < 2) m = 2;
    int pw = (int)(px * 24); if (pw > ww * 2 / 5) pw = ww * 2 / 5; if (pw < 240) pw = 240;
    int maxh = wh / 2; if (maxh < 120) maxh = 120;
    const uint32_t BG = 0x0E1428, EDGE = 0x6A7CB8, GREY = 0xB8C0D8, NUM = 0xFFE066, RULE = 0x4A5890;
    const float sp = px * 0.88f;                                /* the title, turns and "new below" */
    const uint32_t COL[2] = { 0xB4D2FF, 0xFFB98A };             /* the party light blue, the monsters orange */
    int tw = pw - 2 * pad;
    int lh = (int)(px * 1.25f), foot = g_scroll ? lh : 0;
    /* the lines that fit (each wrapped), measured first: up to `lines` of them, the newest (or the one
     * scrolled to) at the bottom */
    int last = g_n - 1 - g_scroll, first = last - g_lines + 1; if (first < 0) first = 0;
    int avail = maxh - 2 * pad - lh - pad / 2 - foot, used = 0;
    for (int i = last; i >= first; i--) {
        int h = g_keep[i].kind == K_TURN ? lh : rich(0, 0, tw, px, 0, 0, g_keep[i].s, lh, 0);
        if (used + h > avail) { first = i + 1; break; }
        used += h;
    }
    {   /* only as tall as that (the layer is cleared and sent to the GPU row by row) */
        int h = 2 * pad + lh + pad / 2 + used + foot + 2;
        if (h < maxh) maxh = h;
    }
    if (!grow(pw, maxh)) return NULL;
    fill(0, 0, pw, maxh, BG, 190);
    int y = pad;
    text_draw(g_rgb, LW, LH, pad, y, sp, GREY, title());
    if (g_scroll) {                                             /* where in the battle: lines first-last of n */
        char pos[48]; snprintf(pos, sizeof pos, "%d-%d / %d", first + 1, last + 1, g_n);
        text_draw(g_rgb, LW, LH, pad + tw - text_width(sp, pos), y, sp, GREY, pos);
    }
    y += lh;
    fill(pad, y, tw, 1, RULE, 255); y += pad / 2;
    for (int i = first; i <= last && y < maxh - lh; i++) {
        if (g_keep[i].kind == K_TURN) {                         /* "Turn 2" between two thin lines */
            int w = text_width(sp, g_keep[i].s), cx = pad + (tw - w) / 2, my = y + lh / 2;
            fill(pad, my, cx - pad - pad / 2, 1, RULE, 255);
            fill(cx + w + pad / 2, my, pad + tw - (cx + w + pad / 2), 1, RULE, 255);
            text_draw(g_rgb, LW, LH, cx, y + (int)(px * 0.1f), sp, GREY, g_keep[i].s);
            y += lh;
            continue;
        }
        int age = last - i;                                     /* the newest brightest, the older ones a little fainter */
        uint32_t c = COL[g_keep[i].kind == K_MONSTER];
        if (age >= 3) c = ((c >> 2) & 0x3F3F3F) * 3 + ((0x8A90A8 >> 2) & 0x3F3F3F);   /* (a quarter towards grey: the colours stay) */
        y = rich(pad, y, tw, px, c, NUM, g_keep[i].s, lh, 1);
    }
    if (g_scroll) {                                             /* scrolled back: how many are below */
        char t[64]; snprintf(t, sizeof t, new_below(), g_scroll);
        text_draw(g_rgb, LW, LH, pad, y, sp, NUM, t);
        y += lh;
    }
    int ph = y + pad; if (ph > maxh) ph = maxh;
    fill(0, 0, pw, 1, EDGE, 230); fill(0, ph - 1, pw, 1, EDGE, 230); fill(0, 0, 1, ph, EDGE, 230); fill(pw - 1, 0, 1, ph, EDGE, 230);
    for (int i = 0; i < pw * ph; i++) {
        uint32_t c = g_rgb[i];
        int a = g_a[i];
        if (op < 1.0f && c == g_base[i]) {                      /* background (not text): see-through as set, */
            int x = i % pw, yy = i / pw, by_text = 0;              /* but a pixel's outline around the letters stays */
            for (int dy = -1; dy <= 1 && !by_text; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    int xx = x + dx, y2 = yy + dy;
                    if (xx >= 0 && y2 >= 0 && xx < pw && y2 < ph && g_rgb[y2 * pw + xx] != g_base[y2 * pw + xx]) { by_text = 1; break; }
                }
            if (!by_text) a = (int)(a * op + 0.5f);
        }
        g_out[i * 4] = (uint8_t)(c >> 16); g_out[i * 4 + 1] = (uint8_t)(c >> 8); g_out[i * 4 + 2] = (uint8_t)c; g_out[i * 4 + 3] = (uint8_t)a;
    }
    LH = ph;
    g_rect[0] = ww - m - pw; g_rect[1] = m; g_rect[2] = pw; g_rect[3] = ph;
    memcpy(rect, g_rect, sizeof g_rect);
    g_shown = 1; g_changed = 0; g_ww = ww; g_wh = wh; g_drawn_op = op;
    return g_out;
}

void battle_log_layer_size(int* w, int* h) { *w = LW; *h = LH; }
