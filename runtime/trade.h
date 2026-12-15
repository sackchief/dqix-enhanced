/* Trade between players of a session, and its entry in the game's Misc. menu (trade.c). */
#pragma once
#include <stdint.h>
#include "mod_ui.h"

/* the player chose Trade in the Misc. menu (the game's own list, once per choice) */
void trade_choose(void);
/* mod_cheats.c, every frame of every copy of every console: `own` is this console's input of the frame, with the cheat word in it */
void trade_frame(uint32_t own);
/* frontend_sdl.c, every frame of the window: the lists of the trade in the in-game menu; toast shows a short message */
void trade_ui_tick(const ModUi* ui, void (*toast)(const char* title, const char* text));
