/* Battle log (Mods > Battle log): the lines the game shows in battles, in order:
 * the battle's last lines in a panel, and (keep_file = 1) the last 5 battles in files. */
#pragma once
#include <stdint.h>

void battle_log_set(int on);                /* kept and shown at all (Mods > Battle log) */
void battle_log_opacity(float a);           /* widescreen's small screen opacity (O), 0.1-1: the background follows it if set */
/* battle_log.ini: how many lines the panel shows, whether the battles' files are written (in the
 * ini's folder); written with the defaults if missing. */
void battle_log_load(const char* path);
const char* battle_log_file(void);          /* the newest battle's file (none yet: battle_log.ini) */
void battle_log_frame(void);                /* once a frame: reads the message being shown */
void battle_log_save(void);                 /* keep_file = 1: writes what the current battle has so far (at exit) */
/* Its layer for a window ww x wh: RGBA rows top-down, or NULL if unchanged; rect gets
 * where it goes (x, y, w, h in window pixels; w 0: not shown). */
const uint8_t* battle_log_draw(int ww, int wh, int* rect);
void battle_log_layer_size(int* w, int* h);
/* Scrolling back: notches > 0 older lines, < 0 newer, 0 back to the newest (End). */
void battle_log_scroll(int notches);
/* Whether the panel is on the screen now, and where (x, y, w, h in window pixels). */
int battle_log_shown(int* rect);
