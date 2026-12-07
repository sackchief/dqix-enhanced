/* Shadow runs (testing): see shadow.h. */
#include "shadow.h"
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>

int g_shadow, g_mem_journal;
extern uint32_t g_cyc;

typedef struct { uint32_t addr; uint8_t old; } Undo;
#define JOURNAL_MAX (4u << 20)
static Undo* g_j; static unsigned g_jn, g_jcap; static int g_jfull;
static jmp_buf g_stop; static const char* g_stop_why;

void shadow_note_write(uint32_t a, unsigned size) {
    if ((a >> 24) == 4) { if (g_shadow) shadow_stop("a hardware register write"); return; }   /* (the game's own: not undone, not compared) */
    for (unsigned i = 0; i < size; i++) {
        if (g_jn == g_jcap) {
            if (g_jcap >= JOURNAL_MAX) { if (g_shadow) shadow_stop("too many writes"); g_jfull = 1; return; }
            unsigned n = g_jcap ? g_jcap * 2 : 4096;
            Undo* p = realloc(g_j, n * sizeof *p);
            if (!p) { if (g_shadow) shadow_stop("out of memory"); g_jfull = 1; return; }
            g_j = p; g_jcap = n;
        }
        g_j[g_jn].addr = a + i; g_j[g_jn].old = mem_read8(a + i); g_jn++;
    }
}
void shadow_stop(const char* why) { if (g_shadow) { g_stop_why = why; longjmp(g_stop, 1); } }

/* one run's writes: each address once, with the byte before the run (old) and after it (now) */
typedef struct { uint32_t addr; uint8_t old, now; } Wrote;
static int cmp64(const void* x, const void* y) { uint64_t a = *(const uint64_t*)x, b = *(const uint64_t*)y; return a < b ? -1 : a > b; }
static Wrote* collect(unsigned* n) {
    unsigned m = g_jn;
    uint64_t* k = malloc((m ? m : 1) * sizeof *k); Wrote* w = malloc((m ? m : 1) * sizeof *w);
    if (!k || !w) { free(k); free(w); *n = 0; return NULL; }
    for (unsigned i = 0; i < m; i++) k[i] = ((uint64_t)g_j[i].addr << 32) | i;    /* by address, then in the order written */
    qsort(k, m, sizeof *k, cmp64);
    unsigned c = 0;
    for (unsigned i = 0; i < m; i++) {
        uint32_t a = (uint32_t)(k[i] >> 32);
        if (c && w[c - 1].addr == a) continue;           /* the first write to an address holds the byte from before */
        w[c].addr = a; w[c].old = g_j[(uint32_t)k[i]].old; w[c].now = mem_read8(a); c++;
    }
    free(k);
    *n = c; return w;
}

static const int REGS[] = { 0, 1, 4, 5, 6, 7, 8, 9, 10, 11, 13 };   /* (r0-r1: the first nret, the result) */

void shadow_compare(Cpu* c, void (*mine)(Cpu*), void (*theirs)(Cpu*), int nret, ShadowResult* r) {
    memset(r, 0, sizeof *r); r->reg = -1;
    if (g_shadow || g_mem_journal) { theirs(c); r->same = -1; r->skipped = "inside another check"; return; }
    Cpu start = *c; uint32_t cyc = g_cyc; uint32_t sp = c->r[13];
    /* mine, on the side */
    g_jn = 0; g_jfull = 0; g_mem_journal = 1; g_shadow = 1;
    volatile int stopped = 0;
    if (setjmp(g_stop)) stopped = 1;
    else mine(c);
    g_shadow = 0;
    Cpu after_mine = *c;
    unsigned nm = 0; Wrote* wm = stopped ? NULL : collect(&nm);
    g_mem_journal = 0;
    for (unsigned i = g_jn; i-- > 0; ) {                                      /* undo, newest first */
        uint32_t a = g_j[i].addr;
        if ((a >> 24) >= 5 && (a >> 24) <= 7) {                                /* (VRAM, palettes, OAM: 16-bit writes only) */
            uint16_t v = mem_read16(a & ~1u);
            v = (a & 1) ? (uint16_t)((v & 0x00FF) | (g_j[i].old << 8)) : (uint16_t)((v & 0xFF00) | g_j[i].old);
            mem_write16(a & ~1u, v);
        } else mem_write8(a, g_j[i].old);
    }
    g_mem_journal = 1;
    g_jn = 0;
    *c = start; g_cyc = cyc;
    /* theirs, for real */
    theirs(c);
    g_mem_journal = 0;
    unsigned nt = 0; Wrote* wt = collect(&nt);
    g_jn = 0;
    if (stopped || g_jfull) { r->same = -1; r->skipped = stopped ? g_stop_why : "too many writes"; free(wm); free(wt); return; }
    r->writes_mine = nm; r->writes_theirs = nt;
    r->same = 1;
    for (unsigned i = 0; i < sizeof REGS / sizeof REGS[0]; i++)
        if ((REGS[i] > 1 || REGS[i] < nret) && after_mine.r[REGS[i]] != c->r[REGS[i]]) {
            r->same = 0; r->reg = REGS[i]; r->reg_mine = after_mine.r[REGS[i]]; r->reg_theirs = c->r[REGS[i]]; break;
        }
    /* the bytes either wrote (not the scratch stack below sp: up to 64 KB under it) */
    if (r->same) {
        unsigned i = 0, j = 0;
        while (i < nm || j < nt) {
            uint32_t a = j >= nt || (i < nm && wm[i].addr < wt[j].addr) ? wm[i].addr : wt[j].addr;
            int in_m = i < nm && wm[i].addr == a, in_t = j < nt && wt[j].addr == a;
            int vm = in_m ? wm[i].now : -1, vt = in_t ? wt[j].now : -1;
            uint8_t before = in_t ? wt[j].old : wm[i].old;
            if (in_m) i++;
            if (in_t) j++;
            if (a < sp && a >= sp - 0x10000) continue;
            if ((vm < 0 ? before : vm) != (vt < 0 ? before : vt)) {
                r->same = 0; r->addr = a; r->byte_mine = vm; r->byte_theirs = vt; break;
            }
        }
    }
    free(wm); free(wt);
}
