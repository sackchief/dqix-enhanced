/* Taking files out of a .zip (unzip.h). The inflate below follows RFC 1951 directly: blocks stored,
 * with the fixed codes, or with their own codes; canonical Huffman codes decoded a bit at a time from
 * the counts of each length (slow next to zlib, plenty for a few hundred MB of music once). */
#include "unzip.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* ---------------------------------------------------------------- inflate */
typedef struct {
    const unsigned char* in; size_t in_n, at; uint32_t bits; int nbits;
    unsigned char* out; size_t out_n, w;
    int bad;
} Inf;

static int need(Inf* s, int n) {                                    /* n bits (0-16), first bit first */
    while (s->nbits < n) {
        if (s->at >= s->in_n) { s->bad = 1; return 0; }
        s->bits |= (uint32_t)s->in[s->at++] << s->nbits; s->nbits += 8;
    }
    int v = (int)(s->bits & ((1u << n) - 1));
    s->bits >>= n; s->nbits -= n;
    return v;
}

typedef struct { short count[16]; short sym[320]; } Huff;           /* how many codes of each length; the symbols in code order */
static int huff_make(Huff* h, const unsigned char* len, int n) {
    memset(h->count, 0, sizeof h->count);
    for (int i = 0; i < n; i++) h->count[len[i]]++;
    h->count[0] = 0;
    int left = 1;
    for (int l = 1; l < 16; l++) { left <<= 1; left -= h->count[l]; if (left < 0) return 0; }   /* too many codes */
    short offs[16]; offs[1] = 0;
    for (int l = 1; l < 15; l++) offs[l + 1] = (short)(offs[l] + h->count[l]);
    for (int i = 0; i < n; i++) if (len[i]) h->sym[offs[len[i]]++] = (short)i;
    return 1;
}
static int huff_get(Inf* s, const Huff* h) {
    int code = 0, first = 0, index = 0;
    for (int l = 1; l < 16; l++) {
        code |= need(s, 1);
        if (s->bad) return -1;
        int c = h->count[l];
        if (code - c < first) return h->sym[index + (code - first)];
        index += c; first += c; first <<= 1; code <<= 1;
    }
    s->bad = 1; return -1;
}

static const short LBASE[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const short LEXT[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const short DBASE[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
static const short DEXT[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

static int codes(Inf* s, const Huff* lit, const Huff* dist) {
    for (;;) {
        int sym = huff_get(s, lit);
        if (sym < 0) return 0;
        if (sym < 256) { if (s->w >= s->out_n) return 0; s->out[s->w++] = (unsigned char)sym; continue; }
        if (sym == 256) return 1;
        sym -= 257;
        if (sym >= 29) return 0;
        size_t len = (size_t)LBASE[sym] + (size_t)need(s, LEXT[sym]);
        int d = huff_get(s, dist);
        if (d < 0 || d >= 30) return 0;
        size_t back = (size_t)DBASE[d] + (size_t)need(s, DEXT[d]);
        if (s->bad || back > s->w || s->w + len > s->out_n) return 0;
        for (size_t i = 0; i < len; i++, s->w++) s->out[s->w] = s->out[s->w - back];
    }
}

int unzip_inflate(const unsigned char* in, size_t in_n, unsigned char* out, size_t out_n) {
    Inf s = { in, in_n, 0, 0, 0, out, out_n, 0, 0 };
    static Huff flit, fdist; static int fixed;
    if (!fixed) {
        unsigned char l[320];
        for (int i = 0; i < 144; i++) l[i] = 8;
        for (int i = 144; i < 256; i++) l[i] = 9;
        for (int i = 256; i < 280; i++) l[i] = 7;
        for (int i = 280; i < 288; i++) l[i] = 8;
        huff_make(&flit, l, 288);
        for (int i = 0; i < 30; i++) l[i] = 5;
        huff_make(&fdist, l, 30);
        fixed = 1;
    }
    int last;
    do {
        last = need(&s, 1);
        int type = need(&s, 2);
        if (s.bad) return 0;
        if (type == 0) {                                                /* stored: byte-aligned, LEN, NLEN */
            s.bits = 0; s.nbits = 0;
            if (s.at + 4 > s.in_n) return 0;
            unsigned len = s.in[s.at] | s.in[s.at + 1] << 8, nlen = s.in[s.at + 2] | s.in[s.at + 3] << 8;
            s.at += 4;
            if (len != (~nlen & 0xffff) || s.at + len > s.in_n || s.w + len > s.out_n) return 0;
            memcpy(s.out + s.w, s.in + s.at, len); s.w += len; s.at += len;
        } else if (type == 1) {
            if (!codes(&s, &flit, &fdist)) return 0;
        } else if (type == 2) {                                         /* the block's own codes */
            static const unsigned char order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
            int nlen = need(&s, 5) + 257, ndist = need(&s, 5) + 1, ncode = need(&s, 4) + 4;
            if (s.bad || nlen > 286 || ndist > 30) return 0;
            unsigned char lens[320] = { 0 };
            for (int i = 0; i < ncode; i++) lens[order[i]] = (unsigned char)need(&s, 3);
            Huff lc; if (!huff_make(&lc, lens, 19)) return 0;
            int i = 0;
            while (i < nlen + ndist) {
                int sym = huff_get(&s, &lc);
                if (sym < 0) return 0;
                if (sym < 16) { lens[i++] = (unsigned char)sym; continue; }
                int rep = 0; unsigned char v = 0;
                if (sym == 16) { if (!i) return 0; v = lens[i - 1]; rep = 3 + need(&s, 2); }
                else if (sym == 17) rep = 3 + need(&s, 3);
                else rep = 11 + need(&s, 7);
                if (s.bad || i + rep > nlen + ndist) return 0;
                while (rep--) lens[i++] = v;
            }
            Huff lit, dist;
            if (!lens[256] || !huff_make(&lit, lens, nlen) || !huff_make(&dist, lens + nlen, ndist)) return 0;
            if (!codes(&s, &lit, &dist)) return 0;
        } else return 0;
    } while (!last);
    return s.w == s.out_n;
}

/* ---------------------------------------------------------------- the zip */
static uint32_t crc_table[256];
static uint32_t crc32_of(const unsigned char* d, size_t n) {
    if (!crc_table[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; crc_table[i] = c; }
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) c = crc_table[(c ^ d[i]) & 0xff] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}
static uint32_t u32(const unsigned char* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static unsigned u16(const unsigned char* p) { return p[0] | p[1] << 8; }

static int seek_read(FILE* f, long long at, void* buf, size_t n) {
#ifdef _WIN32
    if (_fseeki64(f, at, SEEK_SET)) return 0;
#else
    if (fseeko(f, (off_t)at, SEEK_SET)) return 0;
#endif
    return fread(buf, 1, n, f) == n;
}

int unzip_to(const char* zip, const char* dir, unsigned long long max_file,
             int (*keep)(const char* name, char* out, size_t n), char* why, size_t wn) {
    FILE* f = fopen(zip, "rb");
    if (!f) { snprintf(why, wn, "can't open the downloaded file"); return -1; }
#ifdef _WIN32
    _fseeki64(f, 0, SEEK_END); long long size = _ftelli64(f);
#else
    fseeko(f, 0, SEEK_END); long long size = (long long)ftello(f);
#endif
    unsigned char tail[65536 + 22];
    size_t tn = size < (long long)sizeof tail ? (size_t)size : sizeof tail;
    if (tn < 22 || !seek_read(f, size - (long long)tn, tail, tn)) { fclose(f); snprintf(why, wn, "the file isn't a zip"); return -1; }
    long long e = -1;
    for (long long i = (long long)tn - 22; i >= 0; i--) if (u32(tail + i) == 0x06054b50) { e = i; break; }
    if (e < 0) {
        fclose(f);
        FILE* g = fopen(zip, "rb"); char head[64] = { 0 }; size_t hn = g ? fread(head, 1, sizeof head - 1, g) : 0; if (g) fclose(g);
        (void)hn;
        snprintf(why, wn, strstr(head, "<!DOCTYPE") || strstr(head, "<html") ? "the link gave a web page, not the pack (is it shared with \"Anyone with the link\"?)" : "the file isn't a zip");
        return -1;
    }
    unsigned entries = u16(tail + e + 10);
    uint32_t cd_size = u32(tail + e + 12), cd_at = u32(tail + e + 16);
    if (cd_at == 0xFFFFFFFFu || (long long)cd_at + cd_size > size || cd_size > (64u << 20)) { fclose(f); snprintf(why, wn, "the zip is too big or damaged (zip64 isn't supported)"); return -1; }
    unsigned char* cd = malloc(cd_size ? cd_size : 1);
    if (!cd || !seek_read(f, cd_at, cd, cd_size)) { free(cd); fclose(f); snprintf(why, wn, "the zip is damaged"); return -1; }
    int written = 0;
    size_t p = 0;
    for (unsigned k = 0; k < entries; k++) {
        if (p + 46 > cd_size || u32(cd + p) != 0x02014b50) { written = -1; snprintf(why, wn, "the zip is damaged"); break; }
        unsigned flags = u16(cd + p + 8), method = u16(cd + p + 10);
        uint32_t crc = u32(cd + p + 16), csize = u32(cd + p + 20), usize = u32(cd + p + 24);
        unsigned nlen = u16(cd + p + 28), xlen = u16(cd + p + 30), clen = u16(cd + p + 32);
        uint32_t local = u32(cd + p + 42);
        if (p + 46 + nlen > cd_size) { written = -1; snprintf(why, wn, "the zip is damaged"); break; }
        char name[512]; size_t ln = nlen < sizeof name - 1 ? nlen : sizeof name - 1;
        memcpy(name, cd + p + 46, ln); name[ln] = 0;
        p += 46 + nlen + xlen + clen;
        const char* base = name;                                        /* without its folders */
        for (const char* q = name; *q; q++) if (*q == '/' || *q == '\\') base = q + 1;
        char out[260];
        if (!*base || (flags & 1) || (method != 0 && method != 8) || !keep(base, out, sizeof out)) continue;
        if (strstr(out, "..") || strchr(out, '/') || strchr(out, '\\') || strchr(out, ':')) continue;
        if (usize > max_file || csize > max_file) { written = -1; snprintf(why, wn, "%s is too big", base); break; }
        unsigned char lh[30];
        if (!seek_read(f, local, lh, 30) || u32(lh) != 0x04034b50) { written = -1; snprintf(why, wn, "the zip is damaged"); break; }
        long long data = (long long)local + 30 + u16(lh + 26) + u16(lh + 28);
        unsigned char* c = malloc(csize ? csize : 1); unsigned char* u = malloc(usize ? usize : 1);
        int ok = c && u && seek_read(f, data, c, csize);
        if (ok) ok = method == 0 ? (csize == usize && (memcpy(u, c, usize), 1)) : unzip_inflate(c, csize, u, usize);
        if (ok) ok = crc32_of(u, usize) == crc;
        if (!ok) { free(c); free(u); written = -1; snprintf(why, wn, "%s in the zip is damaged", base); break; }
        char path[800]; snprintf(path, sizeof path, "%s/%s", dir, out);
        FILE* o = fopen(path, "wb");
        ok = o && fwrite(u, 1, usize, o) == usize;
        if (o && fclose(o) != 0) ok = 0;
        free(c); free(u);
        if (!ok) { remove(path); written = -1; snprintf(why, wn, "can't write %s (the disk is full?)", out); break; }
        written++;
    }
    free(cd); fclose(f);
    return written;
}
