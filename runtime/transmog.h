/* Transmog: characters look as if they wore other equipment (transmog.c). */
#pragma once
#include <stdint.h>

enum { TM_SLOTS = 8 };                        /* torso, legs, arms, feet, head, weapon, shield, accessory */
enum { TM_EMPTY = -2 };                       /* a look: as if nothing were worn there ("empty") */
extern const char* const g_tm_slot_names[TM_SLOTS];

int  transmog_ignored(void);                 /* looks in it that don't fit their slot (ignored) */
int  transmog_load(const char* path);        /* transmog.ini (NULL: the same file again); the number of looks in it */
int  transmog_save(void);
void transmog_enable(int on);                /* Mods > Transmog */
void transmog_refresh(void);                 /* the party's models are made again, at the next field frame */
void transmog_block(int blocked);            /* playing together: off */
int  transmog_active(void);
/* name: the character's name (text, as the game keeps it) */
int  transmog_get(const uint8_t* name, int slot);          /* item number, TM_EMPTY, or -1: as worn */
void transmog_set(const uint8_t* name, int slot, int item);

/* Outfits (Mods > Transmog > Outfits): up to TM_OUTFITS looks kept apart from any character, each in a text
 * file of its own next to transmog.ini (outfit_01.txt ... outfit_10.txt), so they can be shared, and put on
 * any party member. The first time (no outfit files yet) the first characters with looks in transmog.ini
 * become outfits 1-4. */
enum { TM_OUTFITS = 10, TM_PARTY = 4 };
typedef struct { char name[41]; int16_t look[TM_SLOTS]; } TmOutfit;   /* look: as transmog_get */
void transmog_outfit_path(int n, char* out, int size);     /* outfit n (1..TM_OUTFITS)'s file */
int  transmog_outfit_read(const char* path, TmOutfit* o);  /* 1: an outfit file (anything else: 0, o empty) */
int  transmog_outfit_write(const char* path, const TmOutfit* o);
int  transmog_party_name(int k, uint8_t* name);            /* party member k (0..3): 1 and its name (17 bytes), or 0 */
void transmog_outfit_take(const uint8_t* name, TmOutfit* o);       /* a character's looks, as an outfit */
void transmog_outfit_put_on(const uint8_t* name, const TmOutfit* o);   /* ...and back: written to transmog.ini */

/* Writes the item numbers of every piece of equipment, by slot, with their
 * names from the ROM in that language (1 English, 2 French, 3 German,
 * 4 Italian, 5 Spanish): the number of items, or -1 (transmog_items.c). */
int  transmog_write_items(const char* path, int language);
