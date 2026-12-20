/* The music pack store (modstore.h). */
#include "modstore.h"
#include "download.h"
#include "unzip.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>
#include <sys/stat.h>
#include "SDL.h"
#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#define RMDIR(p) _rmdir(p)
#else
#include <unistd.h>
#define MKDIR(p) mkdir(p, 0777)
#define RMDIR(p) rmdir(p)
#endif

#define CATALOG_URL "https://raw.githubusercontent.com/sackchief/dqix-enhanced/main/mods/music-catalog.txt"
#define PACKS_DIR   "music/packs"
#define MAX_PACK    (3ull << 30)        /* the zip */
#define MAX_SONG    (300ull << 20)      /* one recording */

/* ---------------------------------------------------------------- the catalog
 *   [Pack name]
 *   by    = who made it
 *   about = a line about it
 *   link  = where the zip is (a Google Drive or Dropbox share link, or any https address)
 *   size  = 230 MB
 *   songs = 45
 * Lines starting with # are notes. */
static void trim(char* s) {
    size_t n = strlen(s); while (n && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0;
    size_t k = strspn(s, " \t"); if (k) memmove(s, s + k, strlen(s + k) + 1);
}
static int parse_catalog(const char* path, MsPack** out) {
    FILE* f = fopen(path, "r");
    if (!f) return -1;
    MsPack* v = NULL; int n = 0; char line[1200];
    while (fgets(line, sizeof line, f)) {
        trim(line);
        if (!line[0] || line[0] == '#') continue;
        if (line[0] == '[') {
            char* e = strchr(line, ']'); if (!e) continue; *e = 0;
            MsPack* nv = realloc(v, sizeof(MsPack) * (size_t)(n + 1)); if (!nv) break;
            v = nv; memset(&v[n], 0, sizeof v[n]); snprintf(v[n].name, sizeof v[n].name, "%s", line + 1); trim(v[n].name); n++;
            continue;
        }
        char* eq = strchr(line, '='); if (!eq || !n) continue;
        *eq = 0; char* key = line; char* val = eq + 1; trim(key); trim(val);
        MsPack* p = &v[n - 1];
        if (!strcmp(key, "by")) snprintf(p->by, sizeof p->by, "%s", val);
        else if (!strcmp(key, "about")) snprintf(p->about, sizeof p->about, "%s", val);
        else if (!strcmp(key, "link")) snprintf(p->link, sizeof p->link, "%s", val);
        else if (!strcmp(key, "size")) snprintf(p->size, sizeof p->size, "%s", val);
        else if (!strcmp(key, "songs")) snprintf(p->songs, sizeof p->songs, "%s", val);
    }
    fclose(f);
    int k = 0;                                                    /* only complete ones with a web link */
    for (int i = 0; i < n; i++) if (v[i].name[0] && (!strncmp(v[i].link, "https://", 8) || !strncmp(v[i].link, "http://", 7))) v[k++] = v[i];
    *out = v;
    return k;
}
int modstore_catalog(MsPack** out, char* why, size_t wn) {
    *out = NULL;
    MKDIR("music"); MKDIR(PACKS_DIR);
    const char* url = getenv("DQIX_MUSIC_CATALOG") ? getenv("DQIX_MUSIC_CATALOG") : CATALOG_URL;
    char path[300]; snprintf(path, sizeof path, "%s/catalog.txt", PACKS_DIR);
    if (!strncmp(url, "file:", 5)) snprintf(path, sizeof path, "%s", url + 5);   /* (tests) */
    else if (!download_file(url, path, 1u << 20, NULL, NULL, why, wn)) return -1;
    int n = parse_catalog(path, out);
    if (n < 0) { snprintf(why, wn, "the list couldn't be read"); return -1; }
    return n;
}

/* ---------------------------------------------------------------- installing */
void modstore_folder(const char* name, char* out, size_t n) {
    if (!name || !name[0]) snprintf(out, n, "music"); else snprintf(out, n, "%s/%s", PACKS_DIR, name);
}
static void folder_name(const char* name, char* out, size_t n) {   /* letters, digits, space - _ . (others: _) */
    size_t k = 0;
    for (const char* p = name; *p && k + 1 < n && k < 40; p++) {
        unsigned char c = (unsigned char)*p;
        out[k++] = isalnum(c) || c == ' ' || c == '-' || c == '_' || c == '.' ? (char)c : '_';
    }
    while (k && (out[k - 1] == ' ' || out[k - 1] == '.')) k--;
    out[k] = 0;
    if (!k || out[0] == '.') snprintf(out, n, "pack");
}
static int song_file(const char* name, char* out, size_t n) {     /* BG_xxx / ME_xxx recordings only */
    char pre[4] = { (char)toupper((unsigned char)name[0]), name[0] ? (char)toupper((unsigned char)name[1]) : 0, name[0] && name[1] ? name[2] : 0, 0 };
    if (strlen(name) < 7 || (strcmp(pre, "BG_") && strcmp(pre, "ME_"))) return 0;
    const char* d = strrchr(name, '.');
    if (!d) return 0;
    char ext[8]; snprintf(ext, sizeof ext, "%s", d); for (char* e = ext; *e; e++) *e = (char)tolower((unsigned char)*e);
    if (strcmp(ext, ".ogg") && strcmp(ext, ".flac") && strcmp(ext, ".wav")) return 0;
    snprintf(out, n, "%s", name);
    for (char* o = out; *o; o++) if (*o == ':' || *o == '*' || *o == '?' || *o == '"' || *o == '<' || *o == '>' || *o == '|') *o = '_';
    return 1;
}

static void remove_folder(const char* dir) {                     /* its files, then it (no folders inside: ours never have) */
    DIR* d = opendir(dir);
    if (d) {
        struct dirent* e;
        while ((e = readdir(d))) { if (e->d_name[0] == '.' && (!e->d_name[1] || (e->d_name[1] == '.' && !e->d_name[2]))) continue;
                                   char p[700]; snprintf(p, sizeof p, "%s/%s", dir, e->d_name); remove(p); }
        closedir(d);
    }
    RMDIR(dir);
}

static SDL_mutex* g_mx;
static SDL_atomic_t g_busy, g_stop;
static MsPack g_job;
static char g_text[300]; static int g_done = -1, g_ok;
static unsigned long long g_got, g_total;
static char g_last[48]; static int g_last_count;

static void set_text(const char* t) { SDL_LockMutex(g_mx); snprintf(g_text, sizeof g_text, "%s", t); SDL_UnlockMutex(g_mx); }
static int progress(unsigned long long got, unsigned long long total, void* u) {
    (void)u; SDL_LockMutex(g_mx); g_got = got; g_total = total; SDL_UnlockMutex(g_mx);
    return SDL_AtomicGet(&g_stop);
}
static int install_thread(void* u) {
    (void)u;
    char why[300] = "", dir[300], zip[340], url[700], fname[48], msg[400], tmp[300];
    MKDIR("music"); MKDIR(PACKS_DIR);
    folder_name(g_job.name, fname, sizeof fname);
    modstore_folder(fname, dir, sizeof dir);
    snprintf(zip, sizeof zip, "%s/download.zip", PACKS_DIR);
    snprintf(tmp, sizeof tmp, "%s/.incoming", PACKS_DIR);           /* unpacked here, renamed when all went well */
    remove_folder(tmp);
    download_direct_link(g_job.link, url, sizeof url);
    int ok = download_file(url, zip, MAX_PACK, progress, NULL, why, sizeof why);
    if (ok) {
        set_text("Unpacking...");
        MKDIR(tmp);
        int n = unzip_to(zip, tmp, MAX_SONG, song_file, why, sizeof why);
        ok = n > 0;
        if (n == 0) snprintf(why, sizeof why, "the zip has no BG_ or ME_ recordings (.ogg, .flac or .wav)");
        if (ok) {
            char info[340]; snprintf(info, sizeof info, "%s/pack.txt", tmp);
            FILE* f = fopen(info, "w");
            if (f) { fprintf(f, "name  = %s\nby    = %s\nabout = %s\nlink  = %s\n", g_job.name, g_job.by, g_job.about, g_job.link); fclose(f); }
            remove_folder(dir);                                         /* (the same pack before: replaced) */
            if (rename(tmp, dir) != 0) { ok = 0; snprintf(why, sizeof why, "can't make %s", dir); }
            snprintf(msg, sizeof msg, "%d recordings in %s", n, dir);
            SDL_LockMutex(g_mx); snprintf(g_last, sizeof g_last, "%s", fname); g_last_count = n; SDL_UnlockMutex(g_mx);
        }
    }
    remove(zip);
    if (!ok) { remove_folder(tmp); snprintf(msg, sizeof msg, "%s", why); }
    SDL_LockMutex(g_mx); snprintf(g_text, sizeof g_text, "%s", msg); g_ok = ok; g_done = 1; SDL_UnlockMutex(g_mx);
    SDL_AtomicSet(&g_busy, 0);
    return 0;
}
int modstore_install_start(const MsPack* p) {
    if (!g_mx) g_mx = SDL_CreateMutex();
    if (!SDL_AtomicCAS(&g_busy, 0, 1)) return 0;
    g_job = *p; SDL_AtomicSet(&g_stop, 0);
    SDL_LockMutex(g_mx); g_done = 0; g_got = g_total = 0; snprintf(g_text, sizeof g_text, "Downloading %s...", p->name); SDL_UnlockMutex(g_mx);
    SDL_Thread* t = SDL_CreateThread(install_thread, "modstore", NULL);
    if (!t) { SDL_AtomicSet(&g_busy, 0); SDL_LockMutex(g_mx); g_done = -1; SDL_UnlockMutex(g_mx); return 0; }
    SDL_DetachThread(t);
    return 1;
}
int modstore_poll(char* text, size_t n, int* ok) {
    if (!g_mx) return -1;
    SDL_LockMutex(g_mx);
    int r = -1;
    if (g_done == 0) {
        r = 1;
        if (!strncmp(g_text, "Downloading", 11) && g_got) {
            if (g_total) snprintf(text, n, "Downloading %s: %d%% of %llu MB", g_job.name, (int)(g_got * 100 / g_total), g_total >> 20);
            else snprintf(text, n, "Downloading %s: %llu MB", g_job.name, g_got >> 20);
        } else snprintf(text, n, "%s", g_text);
    } else if (g_done == 1) { r = 0; snprintf(text, n, "%s", g_text); *ok = g_ok; g_done = -1; }
    SDL_UnlockMutex(g_mx);
    return r;
}
void modstore_cancel(void) { SDL_AtomicSet(&g_stop, 1); }
int modstore_last(char* folder, size_t n) {
    if (!g_mx) return 0;
    SDL_LockMutex(g_mx); snprintf(folder, n, "%s", g_last); int c = g_last_count; SDL_UnlockMutex(g_mx);
    return c;
}

int modstore_installed(char names[][48], int max) {
    DIR* d = opendir(PACKS_DIR);
    if (!d) return 0;
    int n = 0; struct dirent* e;
    while ((e = readdir(d)) && n < max) {
        if (e->d_name[0] == '.' || strlen(e->d_name) >= 48) continue;
        char p[400]; struct stat st; snprintf(p, sizeof p, "%s/%s", PACKS_DIR, e->d_name);
        if (stat(p, &st) || !S_ISDIR(st.st_mode)) continue;
        snprintf(names[n++], 48, "%s", e->d_name);
    }
    closedir(d);
    return n;
}
