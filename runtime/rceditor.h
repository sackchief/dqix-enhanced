/* The character re-creator's editing screen (rceditor.c): a panel over the game while it keeps
 * running, so the character changes on screen as the values do. Each value is a row of choices
 * (colour swatches, numbered faces and hairstyles, Man / Woman, sliders) for the mouse, or
 * up / down and left / right for the keyboard and a controller. Done keeps the changes, Cancel
 * puts back the looks from when the screen was opened. */
#pragma once
#include <stdint.h>

enum { RCED_UP = 1, RCED_DOWN, RCED_LEFT, RCED_RIGHT, RCED_OK, RCED_BACK };
enum { RCED_REQ_NONE = 0, RCED_REQ_RENAME, RCED_REQ_HELP };

const char* rced_open(void);               /* NULL: opened; else why it can't be now */
void rced_close(int keep);                 /* keep 0: Cancel (the looks from the opening back) */
int rced_shown(void);
int rced_folded(void);                     /* folded to a small tab: the game gets the keys (to walk or turn the camera and look) */
void rced_fold(int folded);
void rced_frame(void);                     /* each frame: the changes written, the state shown */
int rced_input(int action);                /* RCED_...: 1 used */
int rced_contains(int x, int y);           /* window pixels */
int rced_mouse_down(int x, int y);         /* 1 = used */
int rced_request(void);                    /* once: RCED_REQ_... the frontend does (a name to type, the help) */
void rced_set_name(const char* name);      /* the name typed (Rename): 1-10 letters, digits, spaces . - ' */
int rced_member(void);                     /* the party member being edited (0-3) */
const char* rced_last_note(void);          /* the panel's status line (tests) */
const uint8_t* rced_draw(int ww, int wh, int* rect);   /* RGBA, rows top-down, NULL unchanged; rect x y w h (w 0: none) */
void rced_layer_size(int* w, int* h);
