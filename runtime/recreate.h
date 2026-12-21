/* The character re-creator (recreate.c): a party member's look and name, changed while playing.
 * The game's own character record holds them; the model is made again the way transmog does it
 * (transmog_refresh), and the player saves as usual to keep the new look. */
#pragma once
#include <stdint.h>

#define RC_FACES         14     /* 1-10 the character creator's; 11 a man's extra, 12-14 a woman's three extras */
#define RC_HAIRS         14     /* the same for hairstyles (the extras have their own colour) */
#define RC_CREATOR       10     /* the creator's own: 1-10 */
#define RC_HAIR_COLOURS  10     /* 0-9 */
#define RC_EYES          10     /* 0-9 */
#define RC_SKINS         8      /* 0-7 */
#define RC_BODY_MIN      3584   /* the body's width and height: 1.0 = 4096, 87.5%-112.5% */
#define RC_BODY_MAX      4608
#define RC_BODY_STEP     128
#define RC_NAME_MAX      10

typedef struct {
    int woman;              /* 0 a man, 1 a woman */
    int face, hair;         /* 1-14 */
    int hair_colour, eye_colour, skin;
    int width, height;      /* the body: 1.0 = 4096 */
    uint8_t name[RC_NAME_MAX + 1];   /* the game's text, 0-terminated (letters, digits, space . - ') */
} RcLook;

int  recreate_read(int member, RcLook* out);          /* party member 0-3: 1, or 0 (no such member) */
int  recreate_write(int member, const RcLook* look);  /* 1: written, the model made again soon; 0: not now */
int  recreate_undo(int member);                       /* back to the look before the first change: 1 done */
int  recreate_can_undo(int member);
int  recreate_gear_blocks(int member, int woman, char* why, int n);   /* 1: worn gear doesn't fit that body (why) */
int  recreate_name_ok(const uint8_t* name);
int  recreate_choices(int woman, int* out);           /* the faces (or hairstyles: the same) that body has: out gets 1-14, returns how many */
int  recreate_fits(int woman, int n);                 /* face / hairstyle n has a model for that body */
int  recreate_fix(int woman, int n);                  /* n, or the nearest that body has (an extra: its first extra) */
const char* recreate_blocked(void);                   /* why it can't be used now, or NULL */
void recreate_frame(void);                            /* once a frame on the field (transmog's party hook) */
