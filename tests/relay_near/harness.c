/* tests/relay_near: relay_near's answer (argv[1]: the expected result, 1 or 0), then a host's
 * connection carrying its home address (relay_set_lan) */
#include "relay.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void say(const char* l) { fprintf(stderr, "%s\n", l); }
int main(int argc, char** argv) {
    relay_set_log(say);
    char out[64], why[200];
    int r = relay_near("ABCD2345", out, sizeof out);
    printf("near: %d \"%s\"\n", r, out);
    if (r != atoi(argv[1])) return 1;
    relay_set_lan("192.168.1.5:5000");
    if (!relay_host_start("ABCD2345", 5000, why, sizeof why)) { printf("host: %s\n", why); return 1; }
    printf("host: connected\n");
    return 0;
}
