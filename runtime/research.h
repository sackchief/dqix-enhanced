/* Research mode (research.c): play sessions recorded so they can be replayed exactly, sent to the relay
 * when the game closes (with the player's consent: Help > Research mode). Also DQIX_COVER for development. */
#pragma once
#include <stdint.h>
#include <stddef.h>

extern int g_cov_on;                              /* dispatch.c: record function entries (coverage) */
void research_cov_add(uint32_t addr, int arm7);
int research_cov_count(void);                     /* the game's functions that ran so far */

void research_init(void);                         /* at start (DQIX_COVER) */
void research_set_on(int on);
int research_on(void);
void research_taint(const char* why);             /* this session can't be replayed: not kept */
const char* research_tainted(void);               /* why, or NULL */

/* every name in a save image replaced (the same length), its checksums written again */
void research_scrub(uint8_t* img, uint32_t size);
/* this session in research/<version>-<date>.zip; settings: the settings that matter for a replay.
 * 1 = written (out gets its path). */
int research_package(const char* settings, char* out, size_t outn);
void research_places_tick(void);                 /* each frame: where the player is, for places.txt */

/* Which of this project's features the session used (features.txt): a short fixed name each time one is
 * used ("recreate_change", "store_download"...), counted, with the first and last frame. Names only: never
 * text the player typed. */
void research_note(const char* feature);
