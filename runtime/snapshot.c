/* Snapshots (snapshot.h): the file, its checks, the order in which the parts of the machine write / read their state, and the
 * moment a snapshot is taken or loaded. GPL-3.0-or-later.
 *
 * File: "DQXSNAP\x1A", a fixed header (format, game version, game code, ROM header check sum, language, time, frames, sizes, check sum
 * of the state), the preview (128 x 192 RGB), then the state, LZ4-style compressed. The state is a list of parts, each "tag, length,
 * bytes". A snapshot is loaded only if its version and its ROM are the ones that are running and every part has the length it reads:
 * one from another version or ROM, a damaged or cut-off file is refused before anything is changed, never loaded half or wrong. */
#include "snapshot.h"
#include "nds.h"
#include "shadow.h"
#include "version.h"
#include "text_hd.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
__declspec(dllimport) int __stdcall MoveFileExA(const char *from, const char *to, unsigned long flags);
#endif

#define SNAP_FORMAT 1
#define HDR_SIZE 80

/* ---- the serializer: one function per part, the same code saves and loads ---- */
void snap_bytes(Snap *s, void *p, size_t n) {
    if (s->err) return;
    if (s->loading) {
        if (s->pos + n > s->len) { s->err = 1; return; }
        memcpy(p, s->buf + s->pos, n); s->pos += n; return;
    }
    if (s->len + n > s->cap) {
        size_t c = s->cap ? s->cap : 1 << 20; while (c < s->len + n) c *= 2;
        uint8_t *b = realloc(s->buf, c); if (!b) { s->err = 1; return; }
        s->buf = b; s->cap = c;
    }
    memcpy(s->buf + s->len, p, n); s->len += n;
}

static const struct { const char *tag; void (*fn)(Snap *); } parts[] = {
    { "MEM ", mem_snap }, { "IO9 ", io_snap }, { "IO7 ", io7_snap }, { "IPC ", ipc_snap }, { "CARD", card_snap }, { "CPUS", cpu_snap },
    { "GX3D", gx_snap }, { "AUDI", audio_snap }, { "WIFI", wifi_snap }, { "TEXT", text_snap },
};
#define NPARTS (int)(sizeof parts / sizeof parts[0])

static void run_parts(Snap *s) {
    for (int i = 0; i < NPARTS && !s->err; i++) {
        uint32_t tag, len = 0; memcpy(&tag, parts[i].tag, 4);
        if (!s->loading) {
            snap_bytes(s, &tag, 4); size_t at = s->len; snap_bytes(s, &len, 4);
            parts[i].fn(s);
            if (!s->err) { len = (uint32_t)(s->len - at - 4); memcpy(s->buf + at, &len, 4); }
        } else {
            uint32_t t; snap_bytes(s, &t, 4); snap_bytes(s, &len, 4);
            if (s->err || t != tag) { s->err = 1; return; }
            size_t start = s->pos; parts[i].fn(s);
            if (s->pos - start != len) s->err = 1;
            if (s->err) LOG_WARN("snapshot: part %.4s refused (read %u of %u bytes)\n", parts[i].tag, (unsigned)(s->pos - start), len);
        }
    }
}

/* ---- CRC-32 and an LZ4-style compressor (literal runs and matches up to 64 KiB back) ---- */
static uint32_t crc_tab[256];
static uint32_t crc32b(const uint8_t *p, size_t n) {
    if (!crc_tab[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & -(c & 1)); crc_tab[i] = c; }
    uint32_t c = 0xFFFFFFFF; for (size_t i = 0; i < n; i++) c = crc_tab[(c ^ p[i]) & 255] ^ (c >> 8); return ~c;
}
static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static size_t put_len(uint8_t *o, size_t n) { size_t k = 0; while (n >= 255) { o[k++] = 255; n -= 255; } o[k++] = (uint8_t)n; return k; }
static size_t lz_pack(const uint8_t *in, size_t n, uint8_t *out) {          /* out: at least n + n / 255 + 16 bytes */
    static uint32_t ht[1 << 16]; memset(ht, 0, sizeof ht);
    size_t ip = 0, anchor = 0, op = 0;
    while (n >= 12 && ip + 12 <= n) {
        uint32_t seq = rd32(in + ip), h = (seq * 2654435761u) >> 16; size_t ref = ht[h]; ht[h] = (uint32_t)ip + 1;
        if (!ref || ip - (ref - 1) > 65535 || rd32(in + ref - 1) != seq) { ip++; continue; }
        ref--; size_t ml = 4; while (ip + ml < n && in[ref + ml] == in[ip + ml]) ml++;
        size_t lit = ip - anchor; uint8_t *tok = out + op++;
        *tok = (uint8_t)((lit >= 15 ? 15 : lit) << 4 | (ml - 4 >= 15 ? 15 : ml - 4));
        if (lit >= 15) op += put_len(out + op, lit - 15);
        memcpy(out + op, in + anchor, lit); op += lit;
        size_t off = ip - ref; out[op++] = (uint8_t)off; out[op++] = (uint8_t)(off >> 8);
        if (ml - 4 >= 15) op += put_len(out + op, ml - 4 - 15);
        ip += ml; anchor = ip;
    }
    size_t lit = n - anchor; out[op++] = (uint8_t)((lit >= 15 ? 15 : lit) << 4);
    if (lit >= 15) op += put_len(out + op, lit - 15);
    memcpy(out + op, in + anchor, lit); op += lit;
    return op;
}
static int lz_unpack(const uint8_t *in, size_t n, uint8_t *out, size_t outn) {   /* 1 = exactly outn bytes came out */
    size_t ip = 0, op = 0;
    while (ip < n) {
        uint8_t tok = in[ip++]; size_t lit = tok >> 4, ml = tok & 15;
        if (lit == 15) { uint8_t b; do { if (ip >= n) return 0; b = in[ip++]; lit += b; } while (b == 255); }
        if (ip + lit > n || op + lit > outn) return 0;
        memcpy(out + op, in + ip, lit); ip += lit; op += lit;
        if (ip >= n) break;                                                  /* the last run has no match */
        if (ip + 2 > n) return 0;
        size_t off = in[ip] | (size_t)in[ip + 1] << 8; ip += 2;
        if (ml == 15) { uint8_t b; do { if (ip >= n) return 0; b = in[ip++]; ml += b; } while (b == 255); }
        ml += 4;
        if (!off || off > op || op + ml > outn) return 0;
        for (size_t k = 0; k < ml; k++, op++) out[op] = out[op - off];
    }
    return op == outn;
}

/* ---- header ---- */
/* what the parts of fixed size are made of, as one number: the lengths of those parts. A snapshot of a build whose state is laid out
   differently (the same version number, another commit) has another one. */
static uint32_t layout_id(const uint8_t *buf, size_t len) {
    uint32_t sizes[2 * NPARTS]; int n = 0; size_t p = 0;
    for (int i = 0; i < NPARTS && p + 8 <= len; i++) {
        uint32_t l; memcpy(&l, buf + p + 4, 4);
        if (strcmp(parts[i].tag, "GX3D") && strcmp(parts[i].tag, "TEXT")) { memcpy(&sizes[n++], buf + p, 4); sizes[n++] = l; }   /* (those two vary with what is on screen) */
        p += 8 + l;
    }
    return crc32b((const uint8_t *)sizes, (size_t)n * 4);
}
static uint32_t rom_crc(void) { return g_rom_size >= 0x15E ? crc32b(g_rom, 0x15E) : 0; }
static void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static void put64(uint8_t *p, uint64_t v) { memcpy(p, &v, 8); }
static uint64_t get64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }

static int write_file(const char *path, const uint8_t *a, size_t an, const uint8_t *b, size_t bn, const uint8_t *c, size_t cn) {
    char tmp[1110]; snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb"); if (!f) return 0;
    int ok = fwrite(a, 1, an, f) == an && fwrite(b, 1, bn, f) == bn && fwrite(c, 1, cn, f) == cn && fflush(f) == 0; ok &= fclose(f) == 0;
    if (!ok) { remove(tmp); return 0; }
#ifdef _WIN32
    if (!MoveFileExA(tmp, path, 1 | 8)) { remove(tmp); return 0; }
#else
    if (rename(tmp, path)) { remove(tmp); return 0; }
#endif
    return 1;
}

static void make_preview(uint8_t *rgb, const uint32_t *top, const uint32_t *bottom) {   /* both screens, each at half size (2 x 2 pixels averaged) */
    for (int y = 0; y < SNAP_PREV_H; y++) for (int x = 0; x < SNAP_PREV_W; x++) {
        const uint32_t *src = y < 96 ? top : bottom; int sy = (y % 96) * 2, sx = x * 2; uint32_t r = 0, g = 0, b = 0;
        if (src) for (int k = 0; k < 4; k++) { uint32_t p = src[(sy + (k >> 1)) * 256 + sx + (k & 1)]; r += (p >> 16) & 255; g += (p >> 8) & 255; b += p & 255; }
        uint8_t *o = rgb + (y * SNAP_PREV_W + x) * 3; o[0] = (uint8_t)(r / 4); o[1] = (uint8_t)(g / 4); o[2] = (uint8_t)(b / 4);
    }
}

const char *rt_snap_write(const char *path, const char *version, const uint32_t *top, const uint32_t *bottom) {
    Snap s = { 0 }; run_parts(&s);
    if (s.err) { free(s.buf); return "Out of memory."; }
    size_t cap = s.len + s.len / 255 + 64; uint8_t *z = malloc(cap); if (!z) { free(s.buf); return "Out of memory."; }
    size_t zn = lz_pack(s.buf, s.len, z);
    uint8_t h[HDR_SIZE] = { 0 }; static uint8_t prev[SNAP_PREV_W * SNAP_PREV_H * 3];
    memcpy(h, "DQXSNAP\x1A", 8); put32(h + 8, SNAP_FORMAT); snprintf((char *)h + 12, 16, "%s", version ? version : "");
    memcpy(h + 28, g_rom + 12, 4); put32(h + 32, rom_crc()); put32(h + 36, (uint32_t)g_fw_language); put32(h + 40, layout_id(s.buf, s.len));
    put64(h + 44, (uint64_t)(int64_t)time(NULL)); put64(h + 52, g_frame);
    put32(h + 60, (uint32_t)s.len); put32(h + 64, (uint32_t)zn); put32(h + 68, crc32b(s.buf, s.len)); put32(h + 72, SNAP_PREV_W); put32(h + 76, SNAP_PREV_H);
    make_preview(prev, top, bottom);
    int ok = write_file(path, h, sizeof h, prev, sizeof prev, z, zn);
    free(z); free(s.buf);
    return ok ? NULL : "The snapshot file could not be written (disk full or the folder is read-only?).";
}

static const char *read_head(FILE *f, uint8_t *h) {
    if (fread(h, 1, HDR_SIZE, f) != HDR_SIZE || memcmp(h, "DQXSNAP\x1A", 8)) return "This is not a snapshot of this game.";
    if (rd32(h + 8) != SNAP_FORMAT || rd32(h + 72) != SNAP_PREV_W || rd32(h + 76) != SNAP_PREV_H) return "This snapshot was made by another version of the game and cannot be loaded.";
    return NULL;
}
const char *rt_snap_info(const char *path, SnapInfo *in) {
    FILE *f = fopen(path, "rb"); if (!f) return "The snapshot cannot be opened.";
    uint8_t h[HDR_SIZE]; const char *e = read_head(f, h);
    if (!e) {
        static uint8_t prev[SNAP_PREV_W * SNAP_PREV_H * 3];
        memset(in, 0, sizeof *in); memcpy(in->version, h + 12, 15); memcpy(in->game, h + 28, 4);
        in->language = (int)rd32(h + 36); in->when = (int64_t)get64(h + 44); in->frames = get64(h + 52);
        if (fread(prev, 1, sizeof prev, f) == sizeof prev) for (int i = 0; i < SNAP_PREV_W * SNAP_PREV_H; i++) in->preview[i] = 0xFF000000u | prev[i * 3] << 16 | prev[i * 3 + 1] << 8 | prev[i * 3 + 2];
    }
    fclose(f); return e;
}

int rt_snap_load(const char *path, const char *version, char *msg, size_t msg_n) {
#define FAIL(...) do { snprintf(msg, msg_n, __VA_ARGS__); free(z); free(raw); free(cur.buf); if (f) fclose(f); return 1; } while (0)
    uint8_t *z = NULL, *raw = NULL; Snap cur = { 0 }; uint8_t h[HDR_SIZE];
    FILE *f = fopen(path, "rb"); if (!f) FAIL("The snapshot cannot be opened.");
    const char *e = read_head(f, h); if (e) FAIL("%s", e);
    char ver[16] = { 0 }; memcpy(ver, h + 12, 15);
    if (strcmp(ver, version ? version : "")) FAIL("This snapshot was made by version %s of the game; this is version %s. A snapshot only works in the version that made it (your game's own save is not affected).", ver[0] ? ver : "?", version);
    if (memcmp(h + 28, g_rom + 12, 4) || rd32(h + 32) != rom_crc()) FAIL("This snapshot was made with another release of the game (%.4s), this is %.4s.", (const char *)h + 28, (const char *)g_rom + 12);
    uint32_t rawn = rd32(h + 60), zn = rd32(h + 64);
    if (rawn > (256u << 20) || zn > (256u << 20)) FAIL("The snapshot file is damaged. It was not loaded.");
    if (fseek(f, HDR_SIZE + SNAP_PREV_W * SNAP_PREV_H * 3, SEEK_SET)) FAIL("The snapshot file is cut off.");
    z = malloc(zn ? zn : 1); raw = malloc(rawn ? rawn : 1); if (!z || !raw) FAIL("Out of memory.");
    if (fread(z, 1, zn, f) != zn) FAIL("The snapshot file is cut off.");
    fclose(f); f = NULL;
    if (!lz_unpack(z, zn, raw, rawn) || crc32b(raw, rawn) != rd32(h + 68)) FAIL("The snapshot file is damaged (its check sum does not match). It was not loaded.");
    run_parts(&cur);                                                         /* the machine as it is now, to put back if the file turns out wrong */
    if (cur.err) FAIL("Out of memory.");
    if (rd32(h + 40) != layout_id(cur.buf, cur.len)) FAIL("This snapshot was made by another build of the game (its state is laid out differently) and cannot be loaded.");
    int64_t clock_now = 0; { extern int64_t rtc_base(void); clock_now = rtc_base() + (int64_t)(g_frame / 60); }
    int lang_was = g_fw_language;
    Snap s = { 1, raw, rawn, rawn, 0, 0, 0 }; run_parts(&s);
    if (!s.err && (!g_c9.halt_at || !g_c7.halt_at || g_c9.halt_at >= 0xFFFF0000u || g_c7.halt_at >= 0xFFFF0000u)) s.err = 1;   /* both CPUs must have been in a Halt */                    /* every part checks what it reads against its arrays */
    if (s.err) {                                                             /* a value out of range: not made by this game. Put the state from before back */
        Snap back = { 1, cur.buf, cur.len, cur.len, 0, 0, 1 }; run_parts(&back); snap_after_load();
        if (back.err) rt_fatal("snapshot: the machine's own state could not be put back\n");
        g_fw_language = lang_was;
        FAIL("This snapshot holds values this game never makes (it was changed or not made by this game). It was not loaded.");
    }
    g_fw_language = (int)rd32(h + 36); if (g_fw_language < 1 || g_fw_language > 5) g_fw_language = lang_was;
    if (!getenv("DQIX_RTC")) { extern void rtc_set_base(int64_t); rtc_set_base(clock_now - (int64_t)(g_frame / 60)); }   /* the DS clock goes on from where it was (a fixed clock stays fixed) */
    snap_after_load();
    free(z); free(raw); free(cur.buf);
    msg[0] = 0; return 0;
#undef FAIL
}

/* ---- asking, and the moment ---- */
static struct {
    int take, load, block;
    char take_path[1100], load_path[1100];
    uint64_t asked;                  /* the frame a take was asked in */
    int undo;                        /* the take is the one that keeps the game before a load (no message of its own) */
} g_snap_q;
static SnapResult g_res;

static void finish(int kind, int ok, const char *msg, const char *path) {
    g_res.kind = kind; g_res.ok = ok; snprintf(g_res.msg, sizeof g_res.msg, "%s", msg ? msg : ""); snprintf(g_res.path, sizeof g_res.path, "%s", path ? path : "");
    g_res.seq++;
}
unsigned snapshot_result(SnapResult *r) { if (r) *r = g_res; return g_res.seq; }
int snapshot_busy(void) { return g_snap_q.take || g_snap_q.load; }
void snapshot_block(int on) {
    g_snap_q.block = on;
    if (on && (g_snap_q.take || g_snap_q.load)) { g_snap_q.take = g_snap_q.load = 0; finish(0, 0, "Snapshots are not possible while playing with others.", ""); }
}
void snapshot_take(const char *path) {
    if (g_snap_q.block) { finish(1, 0, "Snapshots are not possible while playing with others.", path); return; }
    snprintf(g_snap_q.take_path, sizeof g_snap_q.take_path, "%s", path); g_snap_q.take = 1; g_snap_q.undo = 0; g_snap_q.asked = g_frame;
}
void snapshot_load(const char *path, const char *undo_path) {
    if (g_snap_q.block) { finish(2, 0, "Snapshots are not possible while playing with others.", path); return; }
    snprintf(g_snap_q.load_path, sizeof g_snap_q.load_path, "%s", path); g_snap_q.load = 1;
    if (undo_path && undo_path[0]) { snprintf(g_snap_q.take_path, sizeof g_snap_q.take_path, "%s", undo_path); g_snap_q.take = 1; g_snap_q.undo = 1; g_snap_q.asked = g_frame; }
}

extern void (*g_report_capture)(uint32_t out[2][256 * 192]);   /* (report.c) */
int threads_snap_ok(void);
void threads_restart(void);
int wifi_snap_idle(void);

/* both CPUs wait in a Halt, in the part of the frame after the 3D picture was drawn, with nothing half done on the host's stacks */
static unsigned long long g_wifi_busy_frame;                  /* the last frame the radio was what kept a snapshot from being taken */
static int moment_ok(void) {
    if (!wifi_snap_idle()) { g_wifi_busy_frame = g_frame; return 0; }
    return g_c9.halted && g_c7.halted && g_c9.irq_depth == 0 && g_c7.irq_depth == 0 && g_vcount >= 216 && !g_shadow && threads_snap_ok();
}

uint64_t g_snap_loaded_at;                                                    /* the frame a snapshot was last loaded at (0: none): report.c says so */
void snapshot_poll(void) {
    if (!g_snap_q.take && !g_snap_q.load) return;
    if (arm7_is_running() || g_shadow) return;                               /* (the ARM7's turn, or a function run on the side) */
    if (g_snap_q.take) {
        if (moment_ok()) {
            static uint32_t cap[2][256 * 192];                                    /* the picture as shown (OpenGL: not in g_screen) */
            const uint32_t (*scr)[256 * 192] = (const uint32_t (*)[256 * 192])g_screen;
            if (g_report_capture) { g_report_capture(cap); scr = (const uint32_t (*)[256 * 192])cap; }
            const char *e = rt_snap_write(g_snap_q.take_path, DQIX_VERSION, scr[0], scr[1]);
            g_snap_q.take = 0; if (!g_snap_q.undo) finish(1, e == NULL, e ? e : "", g_snap_q.take_path);
            if (g_snap_q.undo) { g_snap_q.undo = 0; return; }                    /* (the load goes on next time) */
        } else if (g_frame - g_snap_q.asked > 600) {                                /* ten seconds without a moment: the game is too busy */
            if (g_snap_q.undo) { g_snap_q.take = 0; g_snap_q.undo = 0; return; } /* nothing kept to undo with: the load itself goes on */
            g_snap_q.take = 0; finish(1, 0, g_frame - g_wifi_busy_frame < 120 ? "The game's wireless connection is on (Nintendo Wi-Fi, or tag mode): a snapshot cannot be taken while it is." : "The game was too busy to take a snapshot just now. Try again in a moment.", g_snap_q.take_path);
            if (g_snap_q.load) { g_snap_q.load = 0; finish(2, 0, "The game was too busy: the snapshot was not loaded (nothing changed).", g_snap_q.load_path); }
        }
        return;
    }
    char msg[400];
    g_snap_q.load = 0;
    if (rt_snap_load(g_snap_q.load_path, DQIX_VERSION, msg, sizeof msg)) { finish(2, 0, msg, g_snap_q.load_path); return; }
    finish(2, 1, "", g_snap_q.load_path);
    { void research_taint(const char*); research_taint("a snapshot was loaded"); }   /* (the session's recording from launch no longer replays it) */
    g_snap_loaded_at = g_frame;
    threads_restart();                                                       /* does not return here: the CPUs go on from the snapshot */
}

/* what is derived from the state, made again after it was put back */
void overlays_changed(void);
void gx_after_load(void);
void vram_remap(void);
void music_stop_all(void);
void snap_after_load(void) {
    vram_remap();
    overlays_changed();
    gpu_affine_written(0, 2); gpu_affine_written(0, 3); gpu_affine_written(1, 2); gpu_affine_written(1, 3);
    gx_after_load();
    music_stop_all();
}
