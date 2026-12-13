/* The ROM's own files, for features that read the game's data (transmog_items.c). */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* A file of the ROM's file system by its path (in the ROM, not a copy), or NULL. */
const uint8_t* rom_file(const char* path, uint32_t* len);
/* An inner file of a Level-5 GPC archive by its name, unpacked (or copied, if the archive keeps its files as they are; free it), or NULL. */
uint8_t* gpc_file(const uint8_t* g, uint32_t glen, const char* name, uint32_t* outlen);
/* One of the game's texts as UTF-8 (<'e> and the like, grammar tags left out), first letter a capital. */
void decode_name(const char* s, char* out, size_t cap);
