/* Taking files out of a .zip (unzip.c): stored or deflated entries, no encryption, no zip64.
 * For the music pack store: the pack's audio files into a folder. */
#pragma once
#include <stddef.h>

/* Every entry whose name keep() accepts (its name without folders; it may change it: out, n) is written
 * into dir. Returns how many were written, or -1 (why: not a zip, damaged, too big). Names are checked:
 * no folders, no ".." or drive letters; files over max_file bytes are refused. */
int unzip_to(const char* zip, const char* dir, unsigned long long max_file,
             int (*keep)(const char* name, char* out, size_t n), char* why, size_t wn);

/* Raw deflate (RFC 1951): in -> out (out_n bytes expected). 1 = ok. */
int unzip_inflate(const unsigned char* in, size_t in_n, unsigned char* out, size_t out_n);
