/* Research mode (Help > Research mode): with the player's consent, each play session is sent to the
 * project's relay when the game closes, so it can be replayed exactly and the game's code studied
 * (which functions run when, and what they do), on the way to a decompilation. What a session holds:
 *
 *   input.txt     every button and touch since launch (the analog stick's walking and camera are in
 *                 it already: input.c turns them into touches and buttons), as in bug reports
 *   boot.sav      the save as it was at launch, the names in it replaced (research_scrub)
 *   now.sav       the save as it is now, the same
 *   settings.txt  the settings that matter for a replay (no name, no number: the frontend filters them)
 *   coverage.txt  which of the game's functions ran: address, times, first and last frame
 *   info.txt      the version, the frame count, the clock, how to replay it
 *
 * Nothing about the PC, no screenshots, no wireless settings. A session isn't kept or sent when it can't
 * be replayed: cheats were used, an option that only counts at startup was on, or friends played
 * together (session_requested), or it is short.
 *
 * Also for development: DQIX_COVER=file writes the coverage at exit (tools/research/tracediff.py
 * compares two). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#include <unistd.h>
#define MKDIR(p) mkdir(p, 0755)
#endif
#include "nds.h"
#include "version.h"
#include "research.h"

void input_write_recording(FILE* f);
uint8_t* backup_copy_boot(uint32_t* size);
uint8_t* backup_copy_now(uint32_t* size);
void backup_fix_checksums(uint8_t* img, uint32_t size);
int zip_folder(const char* dir, const char* const* names, int nnames, const char* out);
const char* recomp_func_name(uint32_t addr);
const char* recomp7_func_name(uint32_t addr);
int recomp_func_ovl(uint32_t addr);
const char* recomp_func_name_ovl(uint32_t addr, int ovl);

/* ---------------------------------------------------------------- coverage */
#define COV_N 65536                                   /* the game has about 15000 functions on both CPUs */
typedef struct { uint32_t key, count; uint32_t first, last; int32_t ovl; } Cov;   /* (ovl: the overlay, for addresses several share) */
static Cov* g_cov;
static int g_cov_used;
int g_cov_on;                                         /* dispatch.c reads it on every function entry */

static void cov_alloc(void) { if (!g_cov) g_cov = calloc(COV_N, sizeof(Cov)); }

void research_cov_add(uint32_t addr, int arm7) {
    if (!g_cov) return;
    uint32_t key = (addr & ~1u) | (arm7 ? 0x80000000u : 0) | 1u;   /* (bit 0: "used"; addresses are even here) */
    /* the overlays' addresses (past the main code) are shared: which overlay's function this is, counted apart */
    int32_t ovl = !arm7 && addr >= 0x020F0000u && addr < 0x02400000u ? recomp_func_ovl(addr) : -1;
    uint32_t h = ((key ^ ((uint32_t)ovl << 24)) * 2654435761u) >> 16;
    for (int probes = 0; probes < COV_N; probes++, h = (h + 1) & (COV_N - 1)) {
        Cov* c = &g_cov[h];
        if (c->key == key && c->ovl == ovl) { c->count++; c->last = (uint32_t)g_frame; return; }
        if (!c->key) {
            if (g_cov_used > COV_N * 3 / 4) return;   /* (full: never with this game) */
            c->key = key; c->ovl = ovl; c->count = 1; c->first = c->last = (uint32_t)g_frame; g_cov_used++;
            return;
        }
    }
}
int research_cov_count(void) { return g_cov_used; }

static int cov_cmp(const void* a, const void* b) {
    const Cov* x = (const Cov*)a; const Cov* y = (const Cov*)b;
    return x->first != y->first ? (x->first < y->first ? -1 : 1) : (x->key < y->key ? -1 : x->key > y->key);
}
/* "ARM9 0201abcd count first last name", in the order they first ran */
static void cov_write(FILE* f) {
    if (!g_cov) return;
    Cov* all = malloc((size_t)(g_cov_used ? g_cov_used : 1) * sizeof(Cov)); int n = 0;
    if (!all) return;
    for (int i = 0; i < COV_N; i++) if (g_cov[i].key) all[n++] = g_cov[i];
    qsort(all, (size_t)n, sizeof(Cov), cov_cmp);
    fprintf(f, "# the game's functions that ran: cpu address times first_frame last_frame name\n");
    for (int i = 0; i < n; i++) {
        int arm7 = (all[i].key >> 31) != 0; uint32_t a = all[i].key & 0x7FFFFFFEu;
        fprintf(f, "ARM%d %08x %u %u %u %s\n", arm7 ? 7 : 9, a, all[i].count, all[i].first, all[i].last,
                arm7 ? recomp7_func_name(a) : recomp_func_name_ovl(a, all[i].ovl));
    }
    free(all);
}

static void cov_at_exit(void) {
    const char* p = getenv("DQIX_COVER");
    if (!p || !*p) return;
    FILE* f = fopen(p, "w");
    if (f) { cov_write(f); fclose(f); fprintf(stderr, "coverage: %d functions -> %s\n", g_cov_used, p); }
}

/* ---------------------------------------------------------------- the session */
static int g_on;
/* Where the player is (places.txt): each change of the code overlays loaded (ov000: a battle, ov017: the
 * field, ...) and of the map number, with its frame, looked at every 15 frames. The same as a replay of the
 * session would show (it's the game's own state), so a session can be sorted by place without replaying it.
 * The map number is read on the USA version only (its field map record at 0x020fb3f0; elsewhere 0). */
#include "cpu.h"
uint64_t overlays_loaded_mask(void);
#define PLACES_MAX 20000
static char* g_places; static size_t g_places_len, g_places_cap; static int g_places_n;
void research_places_tick(void) {
    static uint64_t last_mask = ~0ull; static int last_map = -1;
    if (!g_on || g_frame % 15 || g_places_n >= PLACES_MAX) return;
    uint64_t mask = overlays_loaded_mask();
    int map = rom_is_eur() ? 0 : (int)mem_read16(0x020fb3f0u);
    if (mask == last_mask && map == last_map) return;
    last_mask = mask; last_map = map;
    char line[96]; int n = snprintf(line, sizeof line, "%llu %llx %d\n", (unsigned long long)g_frame, (unsigned long long)mask, map);
    if (g_places_len + (size_t)n + 1 > g_places_cap) {
        size_t cap = g_places_cap ? g_places_cap * 2 : 4096; char* q = realloc(g_places, cap);
        if (!q) return;
        g_places = q; g_places_cap = cap;
    }
    memcpy(g_places + g_places_len, line, (size_t)n + 1); g_places_len += (size_t)n; g_places_n++;
}

static const char* g_tainted;                         /* why this session can't be replayed (NULL: it can) */

void research_init(void) {
    static int done;
    if (done) return;
    done = 1;
    if (getenv("DQIX_COVER")) { cov_alloc(); g_cov_on = 1; atexit(cov_at_exit); }
}
void research_set_on(int on) {
    research_init();
    g_on = on;
    if (on) { cov_alloc(); g_cov_on = 1; }
    else if (!getenv("DQIX_COVER")) g_cov_on = 0;
}
int research_on(void) { return g_on; }
void research_taint(const char* why) { if (!g_tainted) g_tainted = why; }
const char* research_tainted(void) { return g_tainted; }

/* ---------------------------------------------------------------- names out of a save
 * The game's letters: A-Z from 0x12, a-z from 0x2c, digits from 0x08, a few symbols (the dash: 0x69).
 * Replaced, keeping their length (so the game reads the save as before):
 *  - every character's name (the records from 0x1c8, every 0x23c bytes, in both copies of the save),
 *    wherever it is in the file (the game copies the hero's name to other places, and an older copy
 *    of the save may still have names the newer one doesn't);
 *  - the names of the guests met through tag mode (their records from 0x3e60, every 0xe8 bytes).
 * Nothing else is changed; the checksums of a copy the game uses are written again. */
static int is_texty(uint8_t c) { return (c >= 0x08 && c < 0x46) || c == 0x69 || c == 0x01; }   /* (0x01: a space) */
static uint8_t plain(uint8_t c) {                     /* the same kind of letter, always the same one */
    if (c >= 0x12 && c < 0x2c) return 0x12 + ('X' - 'A');
    if (c >= 0x2c && c < 0x46) return 0x2c + ('x' - 'a');
    if (c >= 0x08 && c < 0x12) return 0x08;
    return c;
}
#define SLOT 0x8000u
static uint32_t crc32_of(const uint8_t* p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) { c ^= p[i]; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1))); }
    return ~c;
}
static uint32_t rd32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr32_(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void research_scrub_names(uint8_t* img, uint32_t size);
/* a name at p (up to max bytes, then its end): its length, or 0 */
static int name_at(const uint8_t* p, const uint8_t* end, int max) {
    int k = 0; while (k < max && p + k < end && is_texty(p[k])) k++;
    return k > 0 && p + k < end && p[k] == 0 ? k : 0;
}
/* A block's checksums: +16 over 16 bytes from +20, +36 over 92 from +40, +132 over its data from +136. The second block
 * (the one a game resumed from: its first 16 bytes are blank, not "DRAGON QUEST IX") has them too, and the game won't
 * load it when they don't match, so a block whose checksums were right before the names were replaced gets them again. */
static int block_ok(const uint8_t* b) {
    return rd32(b + 16) == crc32_of(b + 20, 16) && rd32(b + 36) == crc32_of(b + 40, 92) &&
           rd32(b + 132) == crc32_of(b + 136, 28644 - 136);
}
static void block_fix(uint8_t* b) {
    wr32_(b + 16, crc32_of(b + 20, 16)); wr32_(b + 36, crc32_of(b + 40, 92)); wr32_(b + 132, crc32_of(b + 136, 28644 - 136));
}
void research_scrub(uint8_t* img, uint32_t size) {
    int was_ok[2] = { 0, 0 };
    for (uint32_t s = 0, i = 0; s + SLOT <= size && i < 2; s += SLOT, i++) was_ok[i] = block_ok(img + s);
    research_scrub_names(img, size);
    for (uint32_t s = 0, i = 0; s + SLOT <= size && i < 2; s += SLOT, i++) if (was_ok[i]) block_fix(img + s);
    backup_fix_checksums(img, size);
}
static void research_scrub_names(uint8_t* img, uint32_t size) {
    uint8_t names[80][12]; int nl[80], nn = 0;
    for (uint32_t s = 0; s + SLOT <= size && s < 2 * SLOT; s += SLOT)
        for (uint32_t r = s + 0x1c8; r + 0x23c <= s + 0x7000 && nn < 80; r += 0x23c) {   /* the character records */
            int k = name_at(img + r, img + size, 10);
            if (!k) continue;
            int dup = 0; for (int i = 0; i < nn && !dup; i++) dup = nl[i] == k && !memcmp(names[i], img + r, (size_t)k);
            if (!dup) { memcpy(names[nn], img + r, (size_t)k); nl[nn++] = k; }
        }
    for (int i = 0; i < nn; i++)                      /* each, wherever it is (followed by its end) */
        for (uint32_t o = 0; o + (uint32_t)nl[i] < size; o++)
            if (!memcmp(img + o, names[i], (size_t)nl[i]) && img[o + nl[i]] == 0)
                for (int k = 0; k < nl[i]; k++) img[o + k] = plain(img[o + k]);
    for (uint32_t s = 0; s + SLOT <= size && s < 2 * SLOT; s += SLOT)
        for (uint32_t r = s + 0x3e60; r + 0xe8 <= s + 0x5a00; r += 0xe8) {   /* the guests */
            int k = name_at(img + r, img + size, 10);
            for (int j = 0; j < k; j++) img[r + j] = plain(img[r + j]);
        }
}

/* ---------------------------------------------------------------- one session in a zip */
static int write_file(const char* dir, const char* name, const void* d, size_t n) {
    char p[700]; snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE* f = fopen(p, "wb");
    if (!f) return 0;
    int ok = fwrite(d, 1, n, f) == n;
    return fclose(f) == 0 && ok;
}
static void remove_in(const char* dir, const char* name) { char p[700]; snprintf(p, sizeof p, "%s/%s", dir, name); remove(p); }

/* research_note: the features used */
#define NOTE_MAX 48
static struct { const char* name; unsigned count; uint64_t first, last; } g_notes[NOTE_MAX];
static int g_nnotes;
void research_note(const char* feature) {
    for (int i = 0; i < g_nnotes; i++)
        if (!strcmp(g_notes[i].name, feature)) { g_notes[i].count++; g_notes[i].last = g_frame; return; }
    if (g_nnotes >= NOTE_MAX) return;
    g_notes[g_nnotes].name = feature; g_notes[g_nnotes].count = 1; g_notes[g_nnotes].first = g_notes[g_nnotes].last = g_frame;
    g_nnotes++;
}
static void notes_write(FILE* f) {
    fprintf(f, "# this project's features the session used: name, times, first frame, last frame\n");
    for (int i = 0; i < g_nnotes; i++)
        fprintf(f, "%s %u %llu %llu\n", g_notes[i].name, g_notes[i].count, (unsigned long long)g_notes[i].first, (unsigned long long)g_notes[i].last);
}

int research_package(const char* settings, char* out, size_t outn) {
    time_t now = time(NULL); struct tm* t = localtime(&now);
    char dir[300];
    MKDIR("research");
    snprintf(dir, sizeof dir, "research/%s-%04d%02d%02d-%02d%02d%02d", DQIX_VERSION, t->tm_year + 1900, t->tm_mon + 1, t->tm_mday,
             t->tm_hour, t->tm_min, t->tm_sec);
    MKDIR(dir);
    static const char* names[] = { "info.txt", "input.txt", "boot.sav", "now.sav", "settings.txt", "coverage.txt", "places.txt", "features.txt" };
    char p[700]; FILE* f;
    snprintf(p, sizeof p, "%s/input.txt", dir);
    if ((f = fopen(p, "w"))) { input_write_recording(f); fclose(f); }
    uint32_t n; uint8_t* img;
    int boot = 0;
    if ((img = backup_copy_boot(&n))) { research_scrub(img, n); boot = write_file(dir, "boot.sav", img, n); free(img); }
    if ((img = backup_copy_now(&n))) { research_scrub(img, n); write_file(dir, "now.sav", img, n); free(img); }
    write_file(dir, "settings.txt", settings ? settings : "", settings ? strlen(settings) : 0);
    snprintf(p, sizeof p, "%s/coverage.txt", dir);
    if ((f = fopen(p, "w"))) { cov_write(f); fclose(f); }
    snprintf(p, sizeof p, "%s/places.txt", dir);
    if ((f = fopen(p, "w"))) {
        fprintf(f, "# where the player was: frame, the code overlays loaded (bit n: overlay n; bit 0 a battle), the map number (USA)\n");
        if (g_places) fputs(g_places, f);
        fclose(f);
    }
    snprintf(p, sizeof p, "%s/features.txt", dir);
    if ((f = fopen(p, "w"))) { notes_write(f); fclose(f); }
    snprintf(p, sizeof p, "%s/info.txt", dir);
    if ((f = fopen(p, "w"))) {
        fprintf(f, "research session\nversion: %s (%s)\nframes: %llu\nfunctions: %d\n", DQIX_VERSION, DQIX_VERSION_DATE,
                (unsigned long long)g_frame, g_cov_used);
        fprintf(f, "rtc_base: %lld\nutc_offset: %lld\nboot_save: %s\n", (long long)rtc_base(), (long long)rtc_utc_offset(),
                boot ? "yes" : "no (new game)");
        fprintf(f, "\nreplay: tools/research/replay.sh <this zip> <rom> (or by hand: boot.sav to a save file, then\n"
                   "  DQIX_RTC=%lld DQIX_UTC_OFFSET=%lld DQIX_INPUT_FILE=input.txt dqix <rom> <extract> %llu 1 <save file>)\n",
                (long long)rtc_base(), (long long)rtc_utc_offset(), (unsigned long long)g_frame + 1);
        fclose(f);
    }
    snprintf(out, outn, "%s.zip", dir);
    enum { NNAMES = sizeof names / sizeof names[0] };
    const char* use[NNAMES]; int k = 0;
    for (int i = 0; i < NNAMES; i++) if (i != 2 || boot) use[k++] = names[i];
    int ok = zip_folder(dir, use, k, out);
    for (int i = 0; i < NNAMES; i++) remove_in(dir, names[i]);
#ifdef _WIN32
    _rmdir(dir);
#else
    rmdir(dir);
#endif
    if (!ok) remove(out);
    return ok;
}
