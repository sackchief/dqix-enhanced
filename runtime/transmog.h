/* Transmog: characters look as if they wore other equipment (transmog.c). */
#pragma once
#include <stdint.h>
#include <stddef.h>

enum { TM_SLOTS = 8 };                        /* torso, legs, arms, feet, head, weapon, shield, accessory */
enum { TM_EMPTY = -2 };                       /* a look: as if nothing were worn there ("empty") */
extern const char* const g_tm_slot_names[TM_SLOTS];

int  transmog_load(const char* path);        /* wearing.ini (NULL: the same file again, and the outfits); the number of looks.
                                              * The first time, an old transmog.ini next to it becomes outfits (transmog_old.ini). */
int  transmog_save(void);
void transmog_enable(int on);                /* Mods > Transmog */
void transmog_refresh(void);                 /* the party's models are made again, at the next field frame */
void transmog_block(int blocked);            /* playing together: off */
int  transmog_active(void);
/* name: the character's name (text, as the game keeps it) */

/* Outfits (Mods > Transmog > Outfits): up to TM_OUTFITS looks, each in a text file of its own next to
 * wearing.ini (outfit_01.txt ... outfit_10.txt), so they can be shared, and put on any party member;
 * wearing.ini keeps who wears which. */
enum { TM_OUTFITS = 10, TM_PARTY = 4 };
typedef struct {
    char name[41];
    int16_t look[TM_SLOTS];          /* item number, TM_EMPTY, or -1: as worn */
    int16_t bad[TM_SLOTS];           /* read: a number in the file that was ignored (not of that slot, or no such item); 0 none */
} TmOutfit;
void transmog_outfit_path(int n, char* out, int size);     /* outfit n (1..TM_OUTFITS)'s file */
int  transmog_outfit_read(const char* path, TmOutfit* o);  /* 1: an outfit file (anything else: 0, o empty) */
int  transmog_outfit_write(const char* path, const TmOutfit* o);   /* every slot in order, item names as comments */
int  transmog_outfit_tidy(const char* path);                /* an outfit file written again the game's way, if it isn't */
void transmog_set_item_names(const char* (*fn)(int id));    /* where the names in the files come from: the name, "" (no such
                                                              * item: ignored when read) or NULL (no list: every number of its slot) */
int  transmog_item_slot(int id);                            /* the slot an item number belongs to, or -1 */
int  transmog_party_name(int k, uint8_t* name);            /* party member k (0..3): 1 and its name (17 bytes), or 0 */
void transmog_outfit_take(const uint8_t* name, TmOutfit* o);       /* a character's looks, as an outfit */
void transmog_wear(const uint8_t* name, int n);            /* the character wears outfit n (0: none); wearing.ini written */
int  transmog_wearing(const uint8_t* name);                 /* the outfit they wear, or 0 */
void transmog_worn_by(int n, char* out, int size);         /* the names of those wearing outfit n, with commas */
void transmog_outfit_emptied(int n);                       /* outfit n's file is gone: taken off whoever wore it */
int  transmog_converted(char* where, int size);            /* once: how many outfits an old transmog.ini became (where it is now) */
int  transmog_reload_if_changed(void);                     /* the files again; the party dressed again if a look changed */

/* Writes the item numbers of every piece of equipment, by slot, with their
 * names from the ROM in that language (1 English, 2 French, 3 German,
 * 4 Italian, 5 Spanish): the number of items, or -1 (transmog_items.c). */
int  transmog_write_items(const char* path, int language);
/* The name of any item number, in the game's language, as UTF-8: 1 found, 0 no such item (transmog_items.c). */
int  item_name_get(int id, char* out, size_t cap);
