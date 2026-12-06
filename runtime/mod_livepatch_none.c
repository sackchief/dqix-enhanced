/* No live code mods (runtime/livepatch.c): the tables when the build didn't make them. The game's build makes them
 * (tools/cheats/livepatch.py writes mod_livepatch_tab.c with the generated code), and those replace these; a build
 * without that step (build-windows.sh, recomp.bat) links with these, and the Cheats menu just has no code mods. */
#include <stdint.h>

__attribute__((weak)) const unsigned g_lp_nfn = 0, g_lp_nsite = 0;
__attribute__((weak)) const uint32_t g_lp_entry[1] = { 0 };
__attribute__((weak)) const uint16_t g_lp_first[1] = { 0 };
__attribute__((weak)) const uint16_t g_lp_count[1] = { 0 };
__attribute__((weak)) const uint16_t g_lp_site_fn[1] = { 0 };
__attribute__((weak)) const uint32_t g_lp_site_addr[1] = { 0 };
__attribute__((weak)) const uint32_t g_lp_words[1] = { 0 };
__attribute__((weak)) const uint16_t g_lp_wfirst[1] = { 0 };
__attribute__((weak)) const uint8_t g_lp_wcount[1] = { 0 };
