/* Snapshots (save states): the whole running game written to a file at a moment between two frames and loaded back later, like an
 * emulator's save states. Every part of the machine writes and reads its state through one function per file (mem_snap, io_snap,
 * ...): the same code does both directions, so what is saved is exactly what is loaded.
 *
 * A snapshot is taken at the moment both CPUs wait in a Halt (the games' idle loops: most frames have such a moment right after the
 * picture was drawn). Everything the running code holds on the host's own stacks is then nothing but "continue after this Halt", so
 * the file holds only the machine's own state: memory, registers, timers, the 3D engine's state and so on, no host addresses.
 * Loading starts the two CPUs again from there in the interpreter (interp.c) and lets the game's own thread switches bring
 * every other game thread back from the context the game keeps in its memory (threads.c). That makes a file independent of the
 * system, the compiler and the window it was made with: it loads on any other PC running the same version and ROM.
 *
 * The game's own save (the save chip's contents) is never part of a snapshot: loading one never changes dqix.sav.
 * GPL-3.0-or-later. */
#pragma once
#include <stdint.h>
#include <stddef.h>

typedef struct Snap { int loading; uint8_t *buf; size_t len, cap, pos; int err; int trusted; } Snap;   /* trusted: the machine's own state (a rollback): no value checks */
void snap_bytes(Snap *s, void *p, size_t n);
#define SNAP(s, v) snap_bytes((s), &(v), sizeof(v))
/* a snapshot file is untrusted input: every loaded index / count is checked against its array; a failed check refuses the file and
   the state from before the load is put back */
#define SNAP_OK(s, cond) do { if ((s)->loading && !(s)->trusted && !(cond)) (s)->err = 1; } while (0)

/* one function per part of the machine (both directions) */
void mem_snap(Snap *s);         /* mem.c: main RAM, TCMs, shared WRAM, ARM7 WRAM, palettes, VRAM, OAM */
void io_snap(Snap *s);          /* io.c: the ARM9's registers, time, interrupts, timers, DMA of both CPUs */
void io7_snap(Snap *s);         /* io7.c: the ARM7's registers, SPI (power, touch), RTC */
void ipc_snap(Snap *s);         /* ipc.c: the sync register and both FIFOs */
void card_snap(Snap *s);        /* card.c: the card's transfer and the save chip's bus state (not its contents) */
void cpu_snap(Snap *s);         /* cpu_bios.c: both CPUs' registers, CP15, the cycle counters, the threads' current contexts */
void gx_snap(Snap *s);          /* gpu3d.c: the 3D engine's state and the polygons collected for the next picture */
void audio_snap(Snap *s);       /* sound.c: the mixer's channels and capture units */
void wifi_snap(Snap *s);        /* wifi.c: the Wi-Fi chip's registers (the radio is off while a snapshot is taken) */
void text_snap(Snap *s);        /* text_hd.c: HD text: which letters are where */
void snap_after_load(void);     /* what is derived from the state, made again (VRAM mapping, caches, the 3D picture) */

#define SNAP_PREV_W 128         /* the preview: both screens at half size, the top one above the bottom one */
#define SNAP_PREV_H 192

typedef struct {
    char version[16];           /* the game's version that made it */
    char game[5];               /* YDQE / YDQP */
    int language;               /* the game's language in it */
    int64_t when;               /* unix time it was made */
    uint64_t frames;            /* frames the game had run since it was started */
    uint32_t preview[SNAP_PREV_W * SNAP_PREV_H];   /* 0xFFRRGGBB */
} SnapInfo;

/* Writes a snapshot of the running game (call when both CPUs wait in a Halt: snapshot_poll() does). top / bottom: the screens as shown (256 x 192
   XRGB) for the preview, NULL for none. Returns NULL on success, otherwise a message. The file is written under a temporary name and
   then put in place. */
const char *rt_snap_write(const char *path, const char *version, const uint32_t *top, const uint32_t *bottom);
/* Reads a snapshot's header and preview (not its state). NULL on success. */
const char *rt_snap_info(const char *path, SnapInfo *info);
/* Puts a snapshot's state into the machine (call at the moment snapshot_poll() does). Returns 0 = done (the CPUs are started again
   by snapshot_poll), 1 = refused / failed (msg says why; the game was not changed). */
int rt_snap_load(const char *path, const char *version, char *msg, size_t msg_n);

/* ---- asking for a snapshot or a load (the window) and doing it (the emulation, io.c: once after every scanline) ---- */
typedef struct { unsigned seq; int kind, ok; char msg[400]; char path[1100]; } SnapResult;   /* kind: 1 taken, 2 loaded */
void snapshot_take(const char *path);                       /* at the next moment the machine is idle (a few frames) */
void snapshot_load(const char *path, const char *undo_path);/* undo_path: first keep the game as it is there (NULL: not) */
int snapshot_busy(void);                                    /* a request is waiting */
unsigned snapshot_result(SnapResult *r);                    /* the last finished request; changes whenever one finishes */
void snapshot_block(int on);                                /* on: not possible now (a multiplayer session): requests fail */
void snapshot_poll(void);
