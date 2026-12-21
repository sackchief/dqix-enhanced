/* The music pack store (modstore.c): a list of packs that players share from their own storage
 * (Google Drive, Dropbox, GitHub...). The list is a text file in the project's repository
 * (mods/music-catalog.txt): the project hosts no music, only the links; a pack is added when the
 * project accepts it (docs/MUSIC-STORE.md). The game downloads a pack from its creator's link, takes
 * its BG_ / ME_ recordings out of the zip into music/packs/<name>/, and plays from there when chosen. */
#pragma once
#include <stddef.h>

typedef struct {
    char name[48], by[48], about[400], link[600], size[24], songs[16];
} MsPack;

/* The catalog (blocks): *out malloc'd, the number of packs; -1 if it couldn't be had (why). */
int modstore_catalog(MsPack** out, char* why, size_t wn);

/* Installing one, on a thread of its own: started (1) or one is already going (0). */
int modstore_install_start(const MsPack* p);
/* While it goes: 1 and the text to show (downloading 40%, unpacking...); when it ended: 0 with
 * *ok and the result's text (the folder, or why not), once; -1 nothing going on. */
int modstore_poll(char* text, size_t n, int* ok);
void modstore_cancel(void);
/* After one ended well: its folder's name (under music/packs) and how many recordings. */
int modstore_last(char* folder, size_t n);

/* The packs installed (their folder names under music/packs): how many, at most max. */
int modstore_installed(char names[][48], int max);
/* A pack's folder ("music/packs/<name>"), or "music" for an empty name (the player's own). */
void modstore_folder(const char* name, char* out, size_t n);

/* Sharing a pack of one's own: a zip of folder's BG_ / ME_ recordings (and a pack.txt with the name,
 * by, about) made in music/share/<name>.zip on a thread. Started: 1 (0: one is being made). */
int modstore_share_start(const char* folder, const char* name, const char* by, const char* about);
/* 1 still going (text), 0 ended once (text: the zip, or why not; songs; bytes), -1 nothing going on. */
int modstore_share_poll(char* text, size_t n, int* ok, int* songs, unsigned long long* bytes);
int modstore_count_songs(const char* folder);     /* the BG_ / ME_ recordings in a folder */
/* 1 if the link gives the zip itself to anyone (downloads only its first bytes); else 0 and why. Blocks. */
int modstore_check_link(const char* link, char* why, size_t wn);
