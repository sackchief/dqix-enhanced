/* Enemy info (Mods > Enemy info in battles): the enemies' HP and MP, weaknesses
 * and resistances in a panel during battles (while Examine is open), learned by trying
 * elements and status effects on them (or by defeating them). */
#pragma once
#include <stdint.h>

void enemy_info_set(int on);                /* shown at all (Mods > Enemy info in battles) */
int  enemy_info_reveal_all(void);           /* the cheat: everything about every monster shown at once */
void enemy_info_set_reveal_all(int on);     /* ...switched (and kept in enemy_info.ini as reveal_all) */
void enemy_info_opacity(float a);          /* widescreen's small screen opacity (O), 0.1-1: the background follows it if set */
/* enemy_info.ini (mods/enemy_info/ next to the game): the defeats before HP and MP show, whether it shows
 * only while Examine is open, the reveal_all cheat; written with the defaults if missing. Also
 * reads enemy_info_learned.txt (what is known of each monster) from the same folder. */
void enemy_info_load(const char* path);
/* Its layer for a window ww x wh: RGBA rows top-down, or NULL if unchanged; rect gets
 * where it goes (x, y, w, h in window pixels; w 0: not shown). */
/* The panel (in the top right corner) stays right of this x, in window pixels: the right edge of the
 * small screen in the top left corner (widescreen), or of the left screen (side by side); 0: none. */
void enemy_info_left(int x);
const uint8_t* enemy_info_draw(int ww, int wh, int* rect);
void enemy_info_layer_size(int* w, int* h);
void enemy_info_frame(void);              /* once a frame: notes the drops of a battle just won */
int enemy_info_battle_names(char (*out)[64], int max);   /* the battle's kinds of monster, by name (the battle log's colours) */
struct Cpu; void enemy_info_damage(const struct Cpu* c);   /* from cheats.c's wrap_damage: the damage code's arguments */
void enemy_info_save(void);               /* writes enemy_info_learned.txt now if something changed */
void enemy_info_log(void);                  /* tests: DQIX_ENEMYINFO=1 prints it once a second */
