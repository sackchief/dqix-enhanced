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
    return fails || m != 1;
}
