/* Downloading a file over https (or http), following redirects (download.c): the music pack
 * store's packs and catalog. Windows: WinHTTP; elsewhere: sockets + relay_tls.c (OpenSSL). */
#pragma once
#include <stddef.h>

/* url -> the file at path (written as path.part, renamed when complete). max: the most bytes
 * (0: no limit). progress (may be NULL): bytes so far and the total (0 if unknown); it returns
 * nonzero to stop. 1 = done; 0 = not (why says so: plain words for the player). Blocks. */
int download_file(const char* url, const char* path, unsigned long long max,
                  int (*progress)(unsigned long long got, unsigned long long total, void* user), void* user,
                  char* why, size_t wn);

/* A share link turned into one that gives the file itself: Google Drive's
 * (drive.google.com/file/d/ID/..., open?id=ID, uc?id=ID) and Dropbox's (dl=0 -> dl=1); others as they are. */
void download_direct_link(const char* link, char* out, size_t n);

/* The first n bytes a link gives (into first), the rest not downloaded (tmp: a file it may use meanwhile, removed):
 * how many bytes it gave, or -1 if it couldn't be reached (why). To see if a share link gives the file to anyone. */
int download_peek(const char* url, const char* tmp, unsigned char* first, size_t n, char* why, size_t wn);
