/* Save slots: see saveslots.h. */
#include "saveslots.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static char g_base[1024];                 /* slot 1 */
static char g_ini[1100];
static char g_boot[1100];
static int g_active = 1;
static char g_names[SLOTS_MAX + 1][64];

void slot_path(int n, char* out, size_t size) {
    if (n <= 1 || n > SLOTS_MAX) { snprintf(out, size, "%s", g_base); return; }
    const char* dot = strrchr(g_base, '.');
    const char* sep1 = strrchr(g_base, '/'), *sep2 = strrchr(g_base, '\\');
    const char* sep = sep1 > sep2 ? sep1 : sep2;
    if (!dot || (sep && dot < sep)) { snprintf(out, size, "%s-slot%d", g_base, n); return; }
    snprintf(out, size, "%.*s-slot%d%s", (int)(dot - g_base), g_base, n, dot);
}

static void ini_save(void) {
    FILE* f = fopen(g_ini, "w");
    if (!f) return;
    fprintf(f, "# Save slots (Game > Save file > Save slots). The game writes this file.\n");
    fprintf(f, "active = %d\n", g_active);
    for (int i = 1; i <= SLOTS_MAX; i++) if (g_names[i][0]) fprintf(f, "name%d = %s\n", i, g_names[i]);
    fclose(f);
}

void slots_init(const char* base) {
    snprintf(g_base, sizeof g_base, "%s", base && base[0] ? base : "dqix.sav");
    {   const char* dot = strrchr(g_base, '.');
        const char* sep1 = strrchr(g_base, '/'), *sep2 = strrchr(g_base, '\\');
        const char* sep = sep1 > sep2 ? sep1 : sep2;
        int stem = dot && !(sep && dot < sep) ? (int)(dot - g_base) : (int)strlen(g_base);
        snprintf(g_ini, sizeof g_ini, "%.*s-slots.ini", stem, g_base); }
    g_active = 1;
    memset(g_names, 0, sizeof g_names);
    FILE* f = fopen(g_ini, "r");
    if (f) {
        char line[200];
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            char* eq = strchr(line, '=');
            if (line[0] == '#' || !eq) continue;
            char* v = eq + 1; while (*v == ' ') v++;
            if (!strncmp(line, "active", 6)) { int a = atoi(v); if (a >= 1 && a <= SLOTS_MAX) g_active = a; }
            else if (!strncmp(line, "name", 4)) {
                int n = atoi(line + 4);
                if (n >= 1 && n <= SLOTS_MAX) snprintf(g_names[n], sizeof g_names[n], "%s", v);
            }
        }
        fclose(f);
    }
    if (getenv("DQIX_NO_SLOTS")) g_active = 1;        /* (replays and tests: the file named, always) */
    slot_path(g_active, g_boot, sizeof g_boot);
}

const char* slots_boot_path(void) { return g_boot; }
int slots_active(void) { return g_active; }
void slots_set_active(int n) { if (n >= 1 && n <= SLOTS_MAX) { g_active = n; ini_save(); } }
const char* slot_name(int n) { return n >= 1 && n <= SLOTS_MAX ? g_names[n] : ""; }
void slot_set_name(int n, const char* name) {
    if (n < 1 || n > SLOTS_MAX) return;
    snprintf(g_names[n], sizeof g_names[n], "%s", name ? name : "");
    for (char* p = g_names[n]; *p; p++) if (*p == '\n' || *p == '\r') *p = ' ';
    ini_save();
}

/* The hero's name: the first party member's record, in the game's letters
 * (A-Z from 0x12, a-z from 0x2c). A byte in the save's header says whether an
 * adventure has been started at all. */
static void hero_name(const unsigned char* b, char* out, size_t size) {
    size_t o = 0;
    for (int i = 0; i < 8 && b[0x87c + i] && o + 4 < size; i++) {
        unsigned c = b[0x87c + i];
        if (c >= 0x12 && c < 0x2c) out[o++] = (char)('A' + c - 0x12);
        else if (c >= 0x2c && c < 0x46) out[o++] = (char)('a' + c - 0x2c);
        else if (c == 0x69) out[o++] = '-';
        else out[o++] = '?';
    }
    out[o] = 0;
}

void slot_info(int n, SlotInfo* out) {
    memset(out, 0, sizeof *out);
    char p[1100]; slot_path(n, p, sizeof p);
    struct stat st;
    if (stat(p, &st) != 0) return;
    out->exists = 1; out->saved = st.st_mtime;
    static unsigned char b[0x10000];
    FILE* f = fopen(p, "rb");
    if (!f) return;
    size_t got = fread(b, 1, sizeof b, f);
    fclose(f);
    for (size_t s = 0; s + 0x8000 <= got; s += 0x8000) {   /* the save's two copies: one that has the adventure */
        if (memcmp(b + s, "DRAGON QUEST IX", 15) || b[s + 0x15] != 1) continue;
        out->adventure = 1; hero_name(b + s, out->hero, sizeof out->hero);
        if (out->hero[0]) break;
    }
}
