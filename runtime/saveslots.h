/* Save slots (Game > Save file > Save slots): up to ten adventures side by side.
 * The game itself only ever sees one save; these choose which file that is,
 * when the game starts. Slot 1 is the save the game was started with (dqix.sav);
 * slot N is the same name with -slotN (dqix-slot2.sav), next to it. Which slot is
 * in use and the names given to slots are kept in dqix-slots.ini, next to them. */
#pragma once
#include <stddef.h>
#include <time.h>

#define SLOTS_MAX 10

void slots_init(const char* base);              /* at start: the save file named on the command line */
const char* slots_boot_path(void);              /* the file of the slot in use */
int slots_active(void);                         /* 1..SLOTS_MAX */
void slots_set_active(int n);                   /* (written at once; takes effect when the game starts again) */
void slot_path(int n, char* out, size_t size);
const char* slot_name(int n);                   /* the player's name for it, or "" */
void slot_set_name(int n, const char* name);

typedef struct {
    int exists;          /* there is a file */
    int adventure;       /* ...holding an adventure (a hero has been made) */
    char hero[32];       /* the hero's name (UTF-8), if adventure */
    time_t saved;        /* when the file was last written */
} SlotInfo;
void slot_info(int n, SlotInfo* out);
