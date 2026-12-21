/* tests/music_store: the catalog (through a redirect, in chunks), then each pack installed (modstore.c) */
#include "modstore.h"
#include "SDL.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char** argv) {
    (void)argc; (void)argv;
    SDL_Init(0);
    MsPack* p = NULL; char why[300] = "";
    int n = modstore_catalog(&p, why, sizeof why);
    printf("catalog: %d packs%s%s\n", n, n < 0 ? ": " : "", n < 0 ? why : "");
    if (n < 2) return 1;
    int fails = 0;
    for (int i = 0; i < n; i++) {
        printf("pack \"%s\" by %s (%s): ", p[i].name, p[i].by, p[i].link);
        if (!modstore_install_start(&p[i])) { printf("not started\n"); return 1; }
        char t[300]; int ok = 0, st;
        while ((st = modstore_poll(t, sizeof t, &ok)) == 1) SDL_Delay(20);
        char folder[48]; int k = ok ? modstore_last(folder, sizeof folder) : 0;
        printf("%s: %s%s%s\n", ok ? "installed" : "not installed", t, ok ? " -> " : "", ok ? folder : "");
        if (ok != (i == 0)) fails++;                                  /* the first is good, the second a web page */
        (void)k;
    }
    char names[8][48]; int m = modstore_installed(names, 8);
    printf("installed: %d (%s)\n", m, m ? names[0] : "");
    if (fails || m != 1) return 1;
    /* sharing: the installed pack's recordings zipped again (with a pack.txt), then the two links checked */
    char dir[300]; modstore_folder(names[0], dir, sizeof dir);
    printf("songs in %s: %d\n", dir, modstore_count_songs(dir));
    if (!modstore_share_start(dir, "My Pack", "Me", "A test")) { printf("share not started\n"); return 1; }
    char t[400]; int ok = 0, songs = 0; unsigned long long bytes = 0;
    while (modstore_share_poll(t, sizeof t, &ok, &songs, &bytes) == 1) SDL_Delay(20);
    printf("share: %s %s (%d songs, %llu bytes)\n", ok ? "made" : "not made", t, songs, bytes);
    if (!ok || songs != 2) return 1;
    if (argc > 2) {
        char why[300] = "";
        int good = modstore_check_link(argv[1], why, sizeof why);
        printf("link %s: %s %s\n", argv[1], good ? "gives the zip" : "no:", why);
        why[0] = 0; int bad = modstore_check_link(argv[2], why, sizeof why);
        printf("link %s: %s %s\n", argv[2], bad ? "gives the zip" : "no:", why);
        if (!good || bad) return 1;
    }
    return 0;
}
