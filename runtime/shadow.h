/* Shadow runs (testing): run a replacement for one of the game's functions "on the side" and compare it
 * with the game's own, without the replacement changing anything.
 *
 *   shadow_compare(c, mine, theirs, nret, &r)
 *
 * runs mine(c) with every memory write recorded, then undoes those writes and puts the registers and the
 * cycle count back; then runs theirs(c) (the game's function) for real, recording its writes too. r says
 * whether both left the same registers (the result: nret registers from r0, 0 to 2; r4-r11, sp) and the same bytes wherever either wrote (the
 * stack below sp, the callee's scratch space, is left out). The game goes on exactly as if only theirs had
 * run: a replay or a session still reproduces.
 *
 * While mine runs, nothing outside the game's memory may change: no time passes (no interrupts), no
 * hardware register is written, no thread switch. If mine tries, it's stopped there and undone, and r says
 * why (r.skipped): the call can't be checked this way. Runtime hooks on functions mine calls (wrap.txt)
 * still run their own code twice, once for each. */
#pragma once
#include <stdint.h>
#include "cpu.h"

typedef struct ShadowResult {
    int same;                  /* 1: same registers and memory; 0: different (below); -1: skipped */
    const char* skipped;       /* why mine couldn't run on the side (an I/O write, a thread switch...) */
    int reg;                   /* the first different register (-1: none) */
    uint32_t reg_mine, reg_theirs;
    uint32_t addr;             /* the first different byte (when reg < 0) */
    int byte_mine, byte_theirs;   /* -1: not written by that one (its value is what memory held) */
    unsigned writes_mine, writes_theirs;
} ShadowResult;

extern int g_shadow;           /* mine is running on the side */
void shadow_compare(Cpu* c, void (*mine)(Cpu*), void (*theirs)(Cpu*), int nret, ShadowResult* r);

/* the runtime's side (mem.c, dispatch.c, threads.c) */
extern int g_mem_journal;
void shadow_note_write(uint32_t addr, unsigned size);   /* before a write: keep the old bytes */
void shadow_stop(const char* why);                      /* mine did something that can't be undone */
