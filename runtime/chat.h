/* The chat box while playing together (chat.c): who's in the session, the
 * messages, a line to type in (click it), Quick messages, and an arrow that
 * folds it into a small tab (which shows how many messages are new). */
#pragma once
#include <stdint.h>

void chat_frame(void);                     /* each frame: the session's state and new messages */
int chat_shown(void);                      /* a session: the box (or its tab) is on screen */
int chat_typing(void);                     /* the keyboard types into it (the game gets no keys) */
int chat_contains(int x, int y);           /* window pixels: on the box (clicks aren't the stylus) */
int chat_mouse_down(int x, int y);         /* 1 = the box used the click */
int chat_key(int scancode, int ctrl);      /* while typing: 1 = used (every key is) */
void chat_text(const char* utf8);          /* SDL_TEXTINPUT while typing */
void chat_toggle(void);                    /* fold it away / open it */
void chat_type(int with_osk);              /* start typing (with_osk: the on-screen keyboard, for a controller) */
void chat_quick(void);                     /* the Quick messages list */
/* Its layer for a window ww x wh: RGBA rows top-down, or NULL if unchanged; rect
 * gets where it goes (x, y, w, h in window pixels; w 0: not shown). */
const uint8_t* chat_draw(int ww, int wh, int* rect);
void chat_layer_size(int* w, int* h);
