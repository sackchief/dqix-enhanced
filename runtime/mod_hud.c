/* From DQIX-Enhanced-AR by mogelpeter (GPL-3.0): the battle overlay (mod_hud.h). Windows and Linux / Steam Deck (its buttons are the Battle cheats of the Cheats menu).
 *
 * What it draws, on the top screen's picture, in the window's own layer:
 *  - a life bar under every enemy (name, HP, a bar that goes green > yellow > red), and under it a chip for every status it is under: asleep (Zz), poisoned (Po), stunned (St),
 *    confused (Cf) and for every one of the eight effects that is up (green, +n) or down (red, -n): At De Ag Ch Mi Mh Mr Br (attack, defence, agility, charm, magical might,
 *    magical mending, magic resistance, breath resistance);
 *  - an "Effects" button in the picture's top right corner. It opens a panel: who (the party members and the enemies) and what to do to them (the Battle cheats' buttons:
 *    sleep, poison, stun, confuse, all buffs / debuffs, HP, defeat, revive ...). A click does what that cheat does (mod_hud_press), so it works in a session the same way.
 * Where an enemy stands: its actor's world x / z (mod_cheats.c mod_hud_scan) on the battle's resting camera, measured on three monsters (x -6143 / 0 / +6143 stand at DS pixels
 * 62 / 128 / 193, their feet at y 146). While the camera moves in an attack the bars stay where the enemies rest.
 * The mouse is polled by the caller: a click that begins and ends on the same button counts (the game gets no stylus from it: it is the top screen). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "mod_hud.h"
#include "text.h"
#include "mod_ui.h"

typedef struct { int x, y, w, h, kind, a; } Hit;
enum { H_BUTTON = 1, H_TARGET, H_EFFECT, H_PANEL };

static uint32_t* R; static uint8_t* A; static uint8_t* OUT; static int CAP, W, H;
static Hit g_hit[64]; static int g_nhit;
static int g_open, g_target = -1, g_hover = -1, g_press = -1, g_was_down, g_force = 1;
static float L[10], K;                                         /* the layout (mod_hud.h), window pixels per DS pixel */
static unsigned g_hash;
static unsigned g_flash; static int g_flash_hit = -1;          /* a pressed button lights up for a moment */

void mod_hud_invalidate(void) { g_force = 1; }

static void fill(int x, int y, int w, int h, uint32_t c, int a) {
    for (int j = y < 0 ? 0 : y; j < y + h && j < H; j++)
        for (int i = x < 0 ? 0 : x; i < x + w && i < W; i++) { R[j * W + i] = c; A[j * W + i] = (uint8_t)a; }
}
static void frame(int x, int y, int w, int h, int t, uint32_t c, int a) { fill(x, y, w, t, c, a); fill(x, y + h - t, w, t, c, a); fill(x, y, t, h, c, a); fill(x + w - t, y, t, h, c, a); }
/* the look of the in-game menu (menu_ingame.c): square windows, a dark blue ground, a white edge set in a little, gold titles, blue-grey rules; buttons are
 * dark blue with a grey edge, the chosen one lighter blue with a white edge; a switch that is on shows the menu's gold tick */
enum { BG = 0x101A3A, SEL = 0x2F4C8C, BTN = 0x1C2850, WHITE = 0xFFFFFF, GREY = 0x8A93AE, DIM = 0xC8D0E8, GOLD = 0xF8D860, RULE = 0x3A4670, FIELD = 0x060C22 };
static int edge_t(void) { return K >= 6.0f ? 3 : K >= 3.0f ? 2 : 1; }
/* a window: the ground, and the white edge one edge's width inside it */
static void window(int x, int y, int w, int h, int a) { int t = edge_t(); fill(x, y, w, h, BG, a); frame(x + t, y + t, w - 2 * t, h - 2 * t, t, WHITE, 255); }
/* a button: chosen (lighter, white edge) or not (dark, grey edge) */
static void button(int x, int y, int w, int h, int chosen, uint32_t ground) { fill(x, y, w, h, ground, 255); frame(x, y, w, h, 1, chosen ? WHITE : GREY, 255); }
static void tri_right(int x, int y, int s, uint32_t c) { for (int j = 0; j < s; j++) { int half = j < s / 2 ? j : s - 1 - j; fill(x, y + j, half + 1, 1, c, 255); } }
static void tick(int x, int y, int s, uint32_t c) {
    int t = s / 7 + 1;
    for (int i = 0; i <= s / 3; i++) fill(x + i, y + s / 2 + i, t, t, c, 255);
    for (int i = 0; i <= s * 2 / 3; i++) fill(x + s / 3 + i, y + s / 2 + s / 3 - i, t, t, c, 255);
}
static int tw(float px, const char* s) { return text_width(px, s); }
/* text goes into the colour plane only (text.h); its pixels get made solid in the alpha plane so that it stays readable on a translucent plate */
static void txt(int x, int y, float px, uint32_t c, const char* s) {
    int w = text_width(px, s) + 4, h = (int)px + 6; if (x < 0 || y < 0 || x + w > W || y + h > H || w <= 0) { text_draw(R, W, H, x, y, px, c, s); return; }
    uint32_t* keep = (uint32_t*)malloc((size_t)w * h * sizeof(uint32_t)); if (!keep) { text_draw(R, W, H, x, y, px, c, s); return; }
    for (int j = 0; j < h; j++) memcpy(keep + (size_t)j * w, R + (size_t)(y + j) * W + x, (size_t)w * 4);
    text_draw(R, W, H, x, y, px, c, s);
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) if (R[(size_t)(y + j) * W + x + i] != keep[(size_t)j * w + i] && A[(size_t)(y + j) * W + x + i] < 240) A[(size_t)(y + j) * W + x + i] = 240;
    free(keep);
}
static void ctxt(int x, int y, int w, int h, float px, uint32_t c, const char* s) { int t = tw(px, s); txt(x + (w - t) / 2, y + (h - (int)px) / 2 - (int)(px * 0.08f), px, c, s); }
static int hit_add(int x, int y, int w, int h, int kind, int a) { if (g_nhit >= 64) return -1; g_hit[g_nhit] = (Hit){ x, y, w, h, kind, a }; return g_nhit++; }

/* a point of the picture (DS pixels, the 3D picture's own) in window pixels */
static void to_win(float px, float py, float* X, float* Y) {
    *X = L[0] + (L[3] + (px - L[7]) * L[5] / L[8]) * L[2];
    *Y = L[1] + (L[4] + py * L[6] / 192.0f) * L[2];
}
/* An enemy's feet (world x, ground, depth) on the picture, with the matrices the 3D scene is drawn with right now (gpu3d_camera: its position matrix is the camera, and the
 * models' vertices are world coordinates / 16). cam = (v * pos) / 16 + translation, clip = cam * projection (the DS's own order), the screen = 128 + 128 * x / w. Checked on three
 * monsters on the resting camera (x -6143 / 0 / +6143 came out at 62 / 128 / 193, measured 61 / 126 / 192). */
int gpu3d_camera(int32_t* pos, int32_t* proj);
static int project(int wx, int wz, float* sx, float* sy) {
    int32_t m[16], p[16]; if (!gpu3d_camera(m, p)) return 0;
    double v[3] = { (double)wx, 0.0, (double)wz }, c[3], k[4];
    for (int i = 0; i < 3; i++) c[i] = (v[0] * m[i] + v[1] * m[4 + i] + v[2] * m[8 + i]) / 65536.0 + m[12 + i];
    for (int i = 0; i < 4; i++) k[i] = (c[0] * p[i] + c[1] * p[4 + i] + c[2] * p[8 + i] + 4096.0 * p[12 + i]) / 4096.0;
    if (k[3] <= 1.0) return 0;
    *sx = (float)(128.0 + 128.0 * k[0] / k[3]); *sy = (float)(96.0 - 96.0 * k[1] / k[3]);
    return 1;
}
static uint32_t hp_color(int hp, int mx) { return hp * 4 <= mx ? 0xE24A4A : hp * 2 <= mx ? 0xE8C84C : 0x4CD964; }

static const char* const EFF[8] = { "At", "De", "Ag", "Ch", "Mi", "Mh", "Mr", "Br" };
typedef struct { const char* sfx; const char* label; int toggle; } Eff;
static const Eff E_ENEMY[] = { {"sleep","Sleep",0}, {"poison","Poison",0}, {"stun","Stun",0}, {"confuse","Confuse",0}, {"buffs","All buffs",0}, {"debuffs","All debuffs",0},
                               {"hp1","HP 1",0}, {"refill","Refill HP",0}, {"lasting","Effects last",1}, {"defeat","Defeat",0} };
static const Eff E_PARTY[] = { {"revive","Revive",0}, {"keep","Never go down",1}, {"invincible","Invincible",0}, {"max","HP/MP 999",0}, {"tension","High tension",0}, {"coup","Coup ready",0},
                               {"buffs","All buffs",0}, {"debuffs","All debuffs",0}, {"lasting","Effects last",1}, {"defeat_none","",0} };
#define NE (int)(sizeof E_ENEMY / sizeof E_ENEMY[0])
#define NP (int)(sizeof E_PARTY / sizeof E_PARTY[0] - 1)

static void who_of(int target, char* out) { if (target >= 0 && target < 4) snprintf(out, 16, "p%d", target + 1); else snprintf(out, 16, "e%d", target >= 4 && target < 10 ? target - 3 : 1); }
static void eff_id(int target, const char* sfx, char* out, size_t n) { char w[16]; who_of(target, w); snprintf(out, n, "live:battle:%s:%s", w, sfx); }

static unsigned mix(unsigned h, unsigned v) { return (h ^ v) * 16777619u; }

/* One enemy's block at the top of the screen: a plate with its tag, name, HP and a thin HP bar, and under the bar, still on the plate, a chip for every status and effect it is
 * under. The blocks keep their places: slot n of the row belongs to enemy n (E1 left ... ), whatever the enemies do on the picture, so nothing moves while the fight goes on. */
static float enemy_fs(void) { float fs = 5.4f * K; return fs < 10 ? 10 : fs; }
static float chip_fs(void) { float cs = 5.0f * K; return cs < 9 ? 9 : cs; }
static int present(const ModHud* d, int n) { return d->e[n].alive || (d->e[n].sp > 0 && d->e[n].hpmax > 0); }
/* the name in the game's language; several of one species get the game's own letters: Slime A, Slime B ... (in the order of the game's list of enemies) */
static void enemy_text(const ModHud* d, int n, char* name, size_t nn, char* nums, size_t mn) {
    const char* nm = mod_hud_enemy_name(d->e[n].sp);
    int same = 0, rank = 0;
    for (int k = 0; k < 6; k++) if (d->e[k].sp && d->e[k].sp == d->e[n].sp && present(d, k)) { if (k < n) rank++; same++; }
    if (!nm) snprintf(name, nn, "?");
    else if (same > 1) snprintf(name, nn, "%s %c", nm, 'A' + rank);
    else snprintf(name, nn, "%s", nm);
    snprintf(nums, mn, "%d/%d", d->e[n].hp, d->e[n].hpmax);
}
/* the tag of an enemy: E1, E2 ... the same as on the panel's target chips (the order of the game's own list of enemies, not of where they stand) */
static int tag_w(float fs) { return tw(fs, "E0") + (int)(4 * K); }
static int enemy_w(const ModHud* d, int n) {
    char name[40], nums[24]; enemy_text(d, n, name, sizeof name, nums, sizeof nums);
    char most[24]; snprintf(most, sizeof most, "%d/%d", d->e[n].hpmax, d->e[n].hpmax);          /* (as wide as the full HP, so the plate stays as the HP go down) */
    float fs = enemy_fs(); int w = tag_w(fs) + tw(fs, name) + (int)(8 * K) + (tw(fs, most) > tw(fs, "000/000") ? tw(fs, most) : tw(fs, "000/000"));
    if (w < (int)(70 * K)) w = (int)(70 * K);
    return w;
}
static int plate_h(int rows) {                                     /* a plate with `rows` rows of chips (at least one, so an empty plate keeps its size) */
    float fs = enemy_fs(); int bh = (int)(2.2f * K); if (bh < 4) bh = 4;
    int th = (int)fs + (int)(3 * K), pd = (int)(2 * K), rowh = (int)chip_fs() + 3;
    if (rows < 1) rows = 1;
    return th + bh + pd * 3 + 1 + rows * rowh + (rows - 1) * 2;
}
static int g_plates_h;                                             /* the tallest plate drawn this time (the panel goes below it) */
static void draw_enemy(const ModHud* d, int n, int x0, int y, int plate_w) {
    const int hpmax = d->e[n].hpmax > 0 ? d->e[n].hpmax : 1;
    float fs = enemy_fs();
    char name[40], nums[24], tag[8]; enemy_text(d, n, name, sizeof name, nums, sizeof nums); snprintf(tag, sizeof tag, "E%d", n + 1);
    int bh = (int)(2.2f * K); if (bh < 4) bh = 4; int th = (int)fs + (int)(3 * K), pd = (int)(2 * K);
    /* chips: status first, then effects */
    struct { const char* t; uint32_t c; } ch[16]; int nc = 0;
    if (d->e[n].b14 & 0x10) { ch[nc].t = "Zz"; ch[nc++].c = 0x3A5CB8; }
    if (d->e[n].b14 & 0x02) { ch[nc].t = "Po"; ch[nc++].c = 0x7A3AA8; }
    if (d->e[n].b14 & 0x08) { ch[nc].t = "St"; ch[nc++].c = 0xA8882C; }
    if (d->e[n].b14 & 0x20) { ch[nc].t = "Cf"; ch[nc++].c = 0xB8602C; }
    char el[8][8];
    for (int j = 0; j < 8; j++) {
        int lv = (int)((d->e[n].lvl >> (3 * j)) & 7);
        if (!lv || lv == 4) continue;                                                  /* the effect's level (4 = none): the flag bit in +0x15 / +0x16 is not needed */
        int up = lv < 4; snprintf(el[j], sizeof el[j], "%s%s%d", EFF[j], up ? "+" : "-", up ? lv : 8 - lv);
        ch[nc].t = el[j]; ch[nc++].c = up ? 0x2A7A44 : 0x9A3434;
    }
    float cs = chip_fs();
    int cxo[16], cyo[16], cw[16], rows = 1;                                             /* laid out in rows, as many as they need: none is left out */
    for (int c = 0, x = 0; c < nc; c++) {
        cw[c] = tw(cs, ch[c].t) + 6;
        if (x && x + cw[c] > plate_w - 2 * pd) { x = 0; rows++; }
        cxo[c] = x; cyo[c] = rows - 1; x += cw[c] + 2;
    }
    int ph = plate_h(rows);
    if (ph > g_plates_h) g_plates_h = ph;
    window(x0, y, plate_w, ph, 225);                                                    /* a small window of the menu's kind */
    int tgw = tag_w(fs), mw = tw(fs, nums);
    fill(x0 + pd, y + pd, tgw, th - pd, SEL, 255);                                      /* the tag */
    ctxt(x0 + pd, y + pd, tgw, th - pd, fs, GOLD, tag);
    txt(x0 + pd + tgw + (int)(2 * K), y + pd + (th - pd - (int)fs) / 2, fs, WHITE, name);
    if (pd + tgw + (int)(2 * K) + tw(fs, name) + mw + (int)(4 * K) <= plate_w) txt(x0 + plate_w - pd - mw, y + pd + (th - pd - (int)fs) / 2, fs, DIM, nums);
    int bx = x0 + pd, by = y + th + pd - 1, bww = plate_w - 2 * pd;
    fill(bx, by, bww, bh, FIELD, 255); frame(bx, by, bww, bh, 1, GREY, 255);            /* the bar: a field like the menu's text box, filled from the left */
    int fw = (int)((double)(bww - 2) * (d->e[n].hp > hpmax ? hpmax : d->e[n].hp) / hpmax); if (d->e[n].hp > 0 && fw < 2) fw = 2;
    if (d->e[n].hp > 0) fill(bx + 1, by + 1, fw, bh - 2, hp_color(d->e[n].hp, hpmax), 255);
    int rowh = (int)cs + 3;
    for (int c = 0; c < nc; c++) {
        int cx = x0 + pd + cxo[c], cy = by + bh + pd + cyo[c] * (rowh + 2);
        fill(cx, cy, cw[c], rowh, ch[c].c, 255); frame(cx, cy, cw[c], rowh, 1, GREY, 255);
        ctxt(cx, cy, cw[c], rowh, cs, WHITE, ch[c].t);
    }
}
/* the row along the top of the top screen: one slot per enemy of the fight, slot n for enemy n (E1 left), as wide as the longest of them, so that nothing moves while the
 * enemies do; the slots shrink when there is not room for them all before the Effects button (the right edge, `limit`) */
static void draw_enemies(const ModHud* d, int y, int left, int limit) {
    int total = 0, sw = 0, gap = (int)(2 * K);
    g_plates_h = 0;
    for (int n = 0; n < 6; n++) if (present(d, n)) { total = n + 1; int w = enemy_w(d, n); if (w > sw) sw = w; }
    if (!total) return;
    if (total * sw + (total - 1) * gap > limit - left) sw = (limit - left - (total - 1) * gap) / total;
    for (int n = 0; n < total; n++) if (d->e[n].alive) draw_enemy(d, n, left + n * (sw + gap), y, sw);
}

static void draw_panel(const ModHud* d) {
    float fs = 6.4f * K; if (fs < 11) fs = 11;
    float X0, Y0, X1, Y1; to_win(L[7] + L[8], 0, &X1, &Y0); to_win(L[7], 192, &X0, &Y1);
    int bw = (int)(40 * K), bh = (int)(12 * K), bx = (int)X1 - bw - (int)(4 * K), by = (int)Y0 + (int)(4 * K), t = edge_t();
    int hb = hit_add(bx, by, bw, bh, H_BUTTON, 0);
    int hov = g_hover == hb;
    fill(bx, by, bw, bh, g_open || hov ? SEL : BG, 235); frame(bx + t, by + t, bw - 2 * t, bh - 2 * t, t, WHITE, 255);
    ctxt(bx, by, bw, bh, fs, g_open ? GOLD : WHITE, "Effects");
    if (!g_open) return;
    /* the panel: a window as the in-game menu draws one (the ground, the white edge, a gold title over a rule), its buttons as the menu's */
    int pw = (int)(150 * K), pad = (int)(3.2f * K), chw = (int)(22 * K), chh = (int)(11 * K), ew = (pw - 3 * pad) / 2, eh = (int)(12.5f * K);
    int px = bx + bw - pw, py = by + (g_plates_h > bh ? g_plates_h : bh) + (int)(5 * K);          /* below the enemies' blocks and their status chips */
    int nt = 0, tg[10]; for (int i = 0; i < 4; i++) if (d->p[i].here) tg[nt++] = i; for (int n = 0; n < 6; n++) if (d->e[n].alive) tg[nt++] = 4 + n;
    /* the targets: a button each, as wide as its whole name (the party members' names, E1 ... for the enemies), in rows as many as fit */
    char tl[10][16]; int tx[10], ty[10], twd[10], ntr = nt ? 1 : 0;
    { int x = 0, gap = pad / 2, room = pw - 2 * pad;
      for (int k = 0; k < nt; k++) {
          int i = tg[k];
          if (i < 4) snprintf(tl[k], sizeof tl[k], "%s", d->p[i].name[0] ? d->p[i].name : "?"); else snprintf(tl[k], sizeof tl[k], "E%d", i - 3);
          int w = tw(fs * 0.92f, tl[k]) + (int)(6 * K); if (w < chw) w = chw; if (w > room) w = room;
          if (x && x + w > room) { x = 0; ntr++; }
          tx[k] = x; ty[k] = ntr - 1; twd[k] = w; x += w + gap;
      } }
    int ne = g_target >= 4 ? NE : NP, er = (ne + 1) / 2;
    int head = (int)(11 * K);
    int ph = pad + head + ntr * (chh + pad) + er * (eh + pad) + pad;
    window(px, py, pw, ph, 240);
    hit_add(px, py, pw, ph, H_PANEL, 0);
    int y = py + pad;
    txt(px + pad + 2, y + (head - (int)fs) / 2 - (int)(K), fs * 1.05f, GOLD, g_target >= 4 ? "Do to this enemy" : "Do to this party member");
    fill(px + pad, y + head - t - (int)(1.5f * K), pw - 2 * pad, t, RULE, 255); y += head;
    for (int k = 0; k < nt; k++) {
        int x = px + pad + tx[k], yy = y + ty[k] * (chh + pad);
        int i = tg[k], sel = i == g_target;
        int hi = hit_add(x, yy, twd[k], chh, H_TARGET, i);
        button(x, yy, twd[k], chh, sel, sel || g_hover == hi ? SEL : BTN);
        ctxt(x, yy, twd[k], chh, fs * 0.92f, sel ? GOLD : i < 4 ? WHITE : DIM, tl[k]);
    }
    y += ntr * (chh + pad);
    const Eff* E = g_target >= 4 ? E_ENEMY : E_PARTY;
    for (int e = 0; e < ne; e++) {
        int x = px + pad + (e % 2) * (ew + pad), yy = y + (e / 2) * (eh + pad);
        char id[64]; eff_id(g_target, E[e].sfx, id, sizeof id);
        int on = E[e].toggle ? mod_hud_is_on(id) : 0, known = mod_hud_is_on(id) >= 0;
        int hi = hit_add(x, yy, ew, eh, H_EFFECT, e);
        int flash = g_flash_hit == e && g_flash > 0, lit = known && (flash || g_hover == hi);
        button(x, yy, ew, eh, flash, lit ? SEL : BTN);
        float bp = fs * 0.95f; int ty = yy + (eh - (int)bp) / 2 - (int)(bp * 0.08f);
        if (lit) tri_right(x + (int)(1.5f * K), yy + (eh - (int)(bp * 0.6f)) / 2, (int)(bp * 0.6f), WHITE);   /* the menu's pointer */
        txt(x + (int)(5 * K), ty, bp, !known ? GREY : flash ? GOLD : lit ? WHITE : DIM, E[e].label);
        if (on > 0) tick(x + ew - (int)(bp * 0.8f) - (int)(3 * K), yy + (eh - (int)(bp * 0.8f)) / 2 - (int)(bp * 0.1f), (int)(bp * 0.8f), GOLD);   /* a switch that is on: the menu's tick */
    }
}

static int pick_target(const ModHud* d) {
    if (g_target >= 4 && d->e[g_target - 4].alive) return g_target;
    if (g_target >= 0 && g_target < 4 && d->p[g_target].here) return g_target;
    for (int n = 0; n < 6; n++) if (d->e[n].alive) return 4 + n;
    for (int i = 0; i < 4; i++) if (d->p[i].here) return i;
    return -1;
}

/* The field overlays (Cheats > Grotto overlay, Alchemy overlay): one small plate in the picture's top left corner. In a grotto: its name, rank and level, seed, type, floors, boss
 * and the lowest monster rank (rngseed.c mod_grotto_now, the same as the Seed page); in the Krak Pot: the Alchemiracle chance the game worked out for the last mix (mod_alchemy_now). */
static const uint8_t* field_draw(int ww, int wh, const float* lay, int* shown) {
    char ln[5][96]; int n = 0;
    ModGrotto g; ModAlchemy al;
    if (mod_alchemy_pot_open()) {
        if (mod_overlay_field(2) && mod_alchemy_now(&al)) snprintf(ln[n++], sizeof ln[0], "Alchemiracle chance: %d%%", al.chance);
    } else if (mod_overlay_field(1) && mod_grotto_now(&g)) {
        snprintf(ln[n++], sizeof ln[0], "%s", g.name[0] ? g.name : "Grotto");
        snprintf(ln[n++], sizeof ln[0], "Rank %d (%c)  Lv %d  Seed %04X", g.rank, mod_rank_letter(g.rank), g.level, g.seed);
        snprintf(ln[n++], sizeof ln[0], "%s, %d floors", mod_grotto_kind(g.type), g.floors);
        snprintf(ln[n++], sizeof ln[0], "Boss: %s", mod_grotto_boss(g.boss));
        snprintf(ln[n++], sizeof ln[0], "Monsters from rank %d (%c)", g.mrank, mod_rank_letter(g.mrank));
    }
    if (!n || !text_ready() || ww < 64 || wh < 64 || lay[5] <= 0 || lay[8] <= 0) { if (g_hash) g_force = 1; g_hash = 0; return NULL; }
    memcpy(L, lay, sizeof L); K = L[2] * L[5] / L[8];
    unsigned h = 2166136261u;
    h = mix(h, (unsigned)ww); h = mix(h, (unsigned)wh); for (int i = 0; i < 10; i++) h = mix(h, (unsigned)(int)(lay[i] * 8));
    for (int i = 0; i < n; i++) for (const char* c = ln[i]; *c; c++) h = mix(h, (unsigned char)*c);
    *shown = 1;
    if (h == g_hash && !g_force) return NULL;
    g_hash = h; g_force = 0;
    if (ww * wh > CAP) { free(R); free(A); free(OUT); CAP = ww * wh; R = (uint32_t*)malloc((size_t)CAP * 4); A = (uint8_t*)malloc((size_t)CAP); OUT = (uint8_t*)malloc((size_t)CAP * 4); if (!R || !A || !OUT) { CAP = 0; return NULL; } }
    W = ww; H = wh; memset(R, 0, (size_t)W * H * 4); memset(A, 0, (size_t)W * H);
    g_nhit = 0;
    float px = 7.0f * K; if (px < 12) px = 12; int pad = (int)(px * 0.5f), lh = (int)(px * 1.25f), tmax = 0;
    for (int i = 0; i < n; i++) { int t = tw(px, ln[i]); if (t > tmax) tmax = t; }
    int w = tmax + 2 * pad, hh = n * lh + 2 * pad - (lh - (int)px), mg = (int)(4 * K), x = mg, y = wh - hh - mg;   /* the window's bottom left corner: the 3D picture fills the window (widescreen) whichever DS screen it is on */
    window(x, y, w, hh, 215);
    for (int i = 0; i < n; i++) txt(x + pad, y + pad + i * lh, px, i == 0 && n > 1 ? GOLD : WHITE, ln[i]);
    for (int i = 0; i < W * H; i++) { uint32_t c = R[i]; OUT[i * 4] = (uint8_t)(c >> 16); OUT[i * 4 + 1] = (uint8_t)(c >> 8); OUT[i * 4 + 2] = (uint8_t)c; OUT[i * 4 + 3] = A[i]; }
    return OUT;
}

const uint8_t* mod_hud_draw(int ww, int wh, const float* lay, int mx, int my, int down, int* shown) {
    *shown = 0;
    ModHud d; mod_hud_scan(&d);
    if (!d.inbattle || !mod_overlay_on() || !text_ready() || ww < 64 || wh < 64 || lay[5] <= 0 || lay[8] <= 0 || lay[9] < 0) { g_open = 0; g_nhit = 0; g_press = -1; g_was_down = down; if (d.inbattle) { g_force = 1; return NULL; } return field_draw(ww, wh, lay, shown); }
    memcpy(L, lay, sizeof L); K = L[2] * L[5] / L[8];
    /* mouse: which button is under it, and a click (down and up on the same one) */
    int hover = -1;
    for (int i = g_nhit - 1; i >= 0; i--) if (mx >= g_hit[i].x && mx < g_hit[i].x + g_hit[i].w && my >= g_hit[i].y && my < g_hit[i].y + g_hit[i].h) { hover = g_hit[i].kind == H_PANEL ? -2 : i; break; }
    if (down && !g_was_down) g_press = hover;
    if (!down && g_was_down) {
        if (g_press >= 0 && g_press == hover) {
            Hit h = g_hit[hover];
            if (h.kind == H_BUTTON) g_open = !g_open;
            else if (h.kind == H_TARGET) g_target = h.a;
            else if (h.kind == H_EFFECT && g_target >= 0) {
                const Eff* E = g_target >= 4 ? E_ENEMY : E_PARTY; char id[64]; eff_id(g_target, E[h.a].sfx, id, sizeof id);
                if (mod_hud_press(id)) { g_flash_hit = h.a; g_flash = 12; }
            }
            g_force = 1;
        }
        g_press = -1;
    }
    g_was_down = down;
    g_target = pick_target(&d);
    if (g_flash > 0) {                                                  /* (a long code is still being sent: the button stays lit until it is through) */
        extern int mod_cheats_pending(void);
        if (g_flash <= 2 && g_flash_hit >= 0 && mod_cheats_pending()) g_flash = 2; else g_flash--;
        if (!g_flash) g_flash_hit = -1;
        g_force = 1;
    }
    if (hover == -2) hover = -1;
    /* did anything change? */
    unsigned h = 2166136261u;
    h = mix(h, (unsigned)ww); h = mix(h, (unsigned)wh); for (int i = 0; i < 10; i++) h = mix(h, (unsigned)(int)(lay[i] * 8));
    { int32_t cm[16], cp[16]; if (gpu3d_camera(cm, cp)) for (int i = 0; i < 16; i++) { h = mix(h, (unsigned)cm[i]); h = mix(h, (unsigned)cp[i]); } }      /* (the camera moves: the bars follow) */
    h = mix(h, (unsigned)g_open); h = mix(h, (unsigned)g_target); h = mix(h, (unsigned)hover); h = mix(h, (unsigned)g_flash);
    for (int n = 0; n < 6; n++) { h = mix(h, (unsigned)d.e[n].alive); if (!d.e[n].alive) continue; h = mix(h, (unsigned)d.e[n].hp); h = mix(h, (unsigned)d.e[n].hpmax); h = mix(h, (unsigned)d.e[n].x); h = mix(h, (unsigned)d.e[n].z);
        h = mix(h, d.e[n].b14 | d.e[n].b15 << 8 | (unsigned)d.e[n].b16 << 16); h = mix(h, d.e[n].lvl); }
    for (int i = 0; i < 4; i++) { h = mix(h, (unsigned)d.p[i].here); h = mix(h, (unsigned)d.p[i].hp); }
    if (g_open && g_target >= 0) { const Eff* E = g_target >= 4 ? E_ENEMY : E_PARTY; int ne = g_target >= 4 ? NE : NP; for (int e = 0; e < ne; e++) { char id[64]; eff_id(g_target, E[e].sfx, id, sizeof id); h = mix(h, (unsigned)(mod_hud_is_on(id) + 2)); } }
    *shown = 1;
    if (h == g_hash && !g_force) { g_hover = hover; return NULL; }
    g_hash = h; g_force = 0; g_hover = hover;
    if (ww * wh > CAP) { free(R); free(A); free(OUT); CAP = ww * wh; R = (uint32_t*)malloc((size_t)CAP * 4); A = (uint8_t*)malloc((size_t)CAP); OUT = (uint8_t*)malloc((size_t)CAP * 4); if (!R || !A || !OUT) { CAP = 0; return NULL; } }
    W = ww; H = wh; memset(R, 0, (size_t)W * H * 4); memset(A, 0, (size_t)W * H);
    g_nhit = 0;
    { float aX, aY, bX, bY; to_win(L[7], 0, &aX, &aY); to_win(L[7] + L[8], 0, &bX, &bY);
      draw_enemies(&d, (int)aY + (int)(4 * K), (int)aX + (int)(4 * K), (int)bX - (int)(40 * K) - (int)(8 * K)); }
    draw_panel(&d);
    /* hover over what was just laid out */
    hover = -1;
    for (int i = g_nhit - 1; i >= 0; i--) if (mx >= g_hit[i].x && mx < g_hit[i].x + g_hit[i].w && my >= g_hit[i].y && my < g_hit[i].y + g_hit[i].h) { hover = g_hit[i].kind == H_PANEL ? -1 : i; break; }
    for (int i = 0; i < W * H; i++) { uint32_t c = R[i]; OUT[i * 4] = (uint8_t)(c >> 16); OUT[i * 4 + 1] = (uint8_t)(c >> 8); OUT[i * 4 + 2] = (uint8_t)c; OUT[i * 4 + 3] = A[i]; }
    return OUT;
}
