/* The character re-creator's editing screen (rceditor.h). The game keeps running underneath, so a
 * change shows on the character after a moment (the model is made again by transmog_refresh, which
 * waits until the game isn't making a model). Changes are written a few frames after the last one,
 * so holding an arrow doesn't ask for a new model each frame. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rceditor.h"
#include "recreate.h"
#include "research.h"
#include "text.h"

extern uint64_t g_frame;

/* The swatches: the colours as the game draws them (sampled from the game's own frames, lit). */
static const uint32_t HAIR_RGB[RC_HAIR_COLOURS] = { 0x5D453C, 0x7D4D24, 0xB22C2A, 0xC54D6B, 0xC58C1C, 0x2C7534, 0x225D96, 0x753A92, 0x248286, 0x8E8A8A };
static const uint32_t EYE_RGB[RC_EYES] = { 0x756159, 0xA6654D, 0xCF594D, 0xCBA224, 0x6D8E51, 0x6171AA, 0xB265A2, 0xAA968E, 0x6D4941, 0x458E24 };
static const uint32_t SKIN_RGB[RC_SKINS] = { 0xF7B696, 0xFFAE8E, 0xF7A67D, 0xEF9E6D, 0xDF9E65, 0xCF8E5D, 0xBE865D, 0xAE754D };

enum { R_WHO, R_BODY, R_FACE, R_HAIR, R_HAIRCOL, R_EYES, R_SKIN, R_HEIGHT, R_WIDTH, R_NAME, R_BUTTONS, R_N };
static const char* const LABEL[R_N] = { "Character", "Body", "Face", "Hairstyle", "Hair colour", "Eye colour", "Skin", "Height", "Width", "Name", "" };
enum { B_DONE, B_CANCEL, B_HELP, B_N };
static const char* const BUTTON[B_N] = { "Done", "Cancel", "Help" };

#define MAX_HITS 96
typedef struct { int r[4]; int row, value; } Hit;   /* value: a choice's own value; -1 the left arrow, -2 the right one; 100+ a button */

static struct {
    int shown, folded, member, sel, button;
    int r_fold[4], r_tab[4];
    RcLook want, orig[4]; int have_orig[4];
    int pending; uint64_t changed_at;
    int request;
    char note[200]; uint64_t note_at;
    int dirty, w, h, rect[4];
    Hit hits[MAX_HITS]; int nhits;
    uint64_t blocked_seen;
} E;

static void note(const char* s) { snprintf(E.note, sizeof E.note, "%s", s); E.note_at = g_frame; E.dirty = 1; }
const char* rced_last_note(void) { return E.note; }
int rced_shown(void) { return E.shown; }
int rced_folded(void) { return E.shown && E.folded; }
void rced_fold(int f) { if (E.shown && E.folded != (f != 0)) { E.folded = f != 0; E.dirty = 1; } }
int rced_member(void) { return E.member; }
int rced_request(void) { int r = E.request; E.request = RCED_REQ_NONE; return r; }

static void flush(void) {
    if (!E.pending) return;
    if (recreate_write(E.member, &E.want)) { E.pending = 0; recreate_read(E.member, &E.want); }
}

static int pick_member(int k) {
    RcLook l;
    if (!recreate_read(k, &l)) return 0;
    flush();
    E.member = k; E.want = l;
    if (!E.have_orig[k]) { E.orig[k] = l; E.have_orig[k] = 1; }
    E.dirty = 1;
    return 1;
}

const char* rced_open(void) {
    if (E.shown) { rced_fold(0); return NULL; }              /* (folded: opened again) */
    const char* why = recreate_blocked();
    if (why) return why;
    E.folded = 0;
    memset(E.have_orig, 0, sizeof E.have_orig);
    E.pending = 0;
    if (!pick_member(E.member) && !pick_member(0)) return "There is no party yet: load your adventure first.";
    research_note("recreate_screen");
    E.shown = 1; E.sel = R_FACE; E.button = B_DONE; E.request = 0;
    note("Changes show on the character after a moment.");
    return NULL;
}

void rced_close(int keep) {
    if (!E.shown) return;
    if (keep) flush();
    else {
        E.pending = 0;
        for (int k = 0; k < 4; k++) {
            if (!E.have_orig[k]) continue;
            RcLook now;
            if (recreate_read(k, &now) && memcmp(&now, &E.orig[k], sizeof now)) recreate_write(k, &E.orig[k]);
        }
    }
    E.shown = 0; E.dirty = 1;
}

static void changed(void) { E.pending = 1; E.changed_at = g_frame; E.dirty = 1; }

void rced_set_name(const char* s) {
    if (!E.shown) return;
    uint8_t nm[RC_NAME_MAX + 1] = { 0 };
    size_t n = strlen(s);
    if (n > RC_NAME_MAX) { note("Not changed: a name has up to 10 letters."); return; }
    memcpy(nm, s, n);
    if (!recreate_name_ok(nm)) { note("Not changed: use letters, digits, spaces and . - ' (not starting with a space)."); return; }
    memcpy(E.want.name, nm, sizeof E.want.name);
    changed();
    note("Renamed. Save in the game to keep it.");
}

void rced_frame(void) {
    if (!E.shown) return;
    const char* why = recreate_blocked();
    if (why) {                                                   /* a battle or a scene began: wait (the changes so far are kept) */
        if (!E.blocked_seen) { E.blocked_seen = g_frame; note(why); }
        return;
    }
    if (E.blocked_seen) { E.blocked_seen = 0; note("Changes show on the character after a moment."); pick_member(E.member); }
    if (E.pending && g_frame - E.changed_at >= 8) flush();
    if (E.note[0] && E.note_at && g_frame - E.note_at > 600) { E.note_at = 0; snprintf(E.note, sizeof E.note, "Changes show on the character after a moment."); E.dirty = 1; }
}

static int wrap(int v, int d, int lo, int hi) { v += d; return v < lo ? hi : v > hi ? lo : v; }
static int body_step(int v, int d) {
    v = ((v + RC_BODY_STEP / 2) / RC_BODY_STEP) * RC_BODY_STEP + d * RC_BODY_STEP;
    return v < RC_BODY_MIN ? RC_BODY_MIN : v > RC_BODY_MAX ? RC_BODY_MAX : v;
}
static int choice_step(int woman, int cur, int d) {           /* the next face / hairstyle that body has */
    int c[RC_FACES], n = recreate_choices(woman, c), at = 0;
    for (int i = 0; i < n; i++) if (c[i] == cur) at = i;
    return c[(at + d + n) % n];
}

static void set_body(int woman) {
    if (woman == E.want.woman) return;
    char why[200];
    flush();
    if (recreate_gear_blocks(E.member, woman, why, sizeof why)) { note(why); return; }
    E.want.woman = woman;
    E.want.face = recreate_fix(woman, E.want.face);
    E.want.hair = recreate_fix(woman, E.want.hair);
    changed();
}

static void adjust(int row, int d) {
    RcLook* l = &E.want;
    switch (row) {
    case R_WHO: for (int i = 1; i <= 4; i++) if (pick_member((E.member + d * i + 8) % 4)) break; return;
    case R_BODY: set_body(!l->woman); return;
    case R_FACE: l->face = choice_step(l->woman, l->face, d); break;
    case R_HAIR: l->hair = choice_step(l->woman, l->hair, d); break;
    case R_HAIRCOL: if (l->hair > RC_CREATOR) { note("This hairstyle has its own colour: choose one of 1-10 to colour it."); return; }
                    l->hair_colour = wrap(l->hair_colour, d, 0, RC_HAIR_COLOURS - 1); break;
    case R_EYES: l->eye_colour = wrap(l->eye_colour, d, 0, RC_EYES - 1); break;
    case R_SKIN: l->skin = wrap(l->skin, d, 0, RC_SKINS - 1); break;
    case R_HEIGHT: l->height = body_step(l->height, d); break;
    case R_WIDTH: l->width = body_step(l->width, d); break;
    case R_NAME: E.request = RCED_REQ_RENAME; return;
    case R_BUTTONS: E.button = wrap(E.button, d, 0, B_N - 1); E.dirty = 1; return;
    default: return;
    }
    changed();
}

static void press_button(int b) {
    if (b == B_DONE) { rced_close(1); E.request = RCED_REQ_NONE; }
    else if (b == B_CANCEL) rced_close(0);
    else E.request = RCED_REQ_HELP;
}

int rced_input(int a) {
    if (!E.shown || E.folded) return 0;
    if (recreate_blocked() && a != RCED_BACK && !(a == RCED_OK && E.sel == R_BUTTONS)) return 1;
    switch (a) {
    case RCED_UP: E.sel = wrap(E.sel, -1, 0, R_N - 1); E.dirty = 1; break;
    case RCED_DOWN: E.sel = wrap(E.sel, 1, 0, R_N - 1); E.dirty = 1; break;
    case RCED_LEFT: adjust(E.sel, -1); break;
    case RCED_RIGHT: adjust(E.sel, 1); break;
    case RCED_OK:
        if (E.sel == R_BUTTONS) press_button(E.button);
        else if (E.sel == R_NAME) E.request = RCED_REQ_RENAME;
        else if (E.sel == R_BODY) adjust(R_BODY, 1);
        else { E.sel = R_BUTTONS; E.button = B_DONE; E.dirty = 1; }
        break;
    case RCED_BACK: rced_close(1); break;
    }
    return 1;
}

static int in(const int* r, int x, int y) { return r[2] > 0 && x >= r[0] && x < r[0] + r[2] && y >= r[1] && y < r[1] + r[3]; }
int rced_contains(int x, int y) { return E.shown && in(E.rect, x, y); }   /* (folded: the tab) */

static void choose(int row, int v) {
    RcLook* l = &E.want;
    switch (row) {
    case R_BODY: set_body(v); return;
    case R_FACE: l->face = v; break;
    case R_HAIR: l->hair = v; break;
    case R_HAIRCOL: if (l->hair > RC_CREATOR) { note("This hairstyle has its own colour: choose one of 1-10 to colour it."); return; } l->hair_colour = v; break;
    case R_EYES: l->eye_colour = v; break;
    case R_SKIN: l->skin = v; break;
    default: return;
    }
    changed();
}

int rced_mouse_down(int x, int y) {
    if (!rced_contains(x, y)) return 0;
    if (E.folded) { rced_fold(0); return 1; }
    if (in(E.r_fold, x, y)) { rced_fold(1); return 1; }
    for (int i = 0; i < E.nhits; i++) {
        Hit* h = &E.hits[i];
        if (!in(h->r, x, y)) continue;
        E.sel = h->row; E.dirty = 1;
        if (recreate_blocked() && h->row != R_BUTTONS) return 1;
        if (h->value >= 100) { E.button = h->value - 100; press_button(E.button); }
        else if (h->value == -1) adjust(h->row, -1);
        else if (h->value == -2) adjust(h->row, 1);
        else if (h->row == R_NAME) E.request = RCED_REQ_RENAME;
        else choose(h->row, h->value);
        return 1;
    }
    return 1;
}

/* ---- drawing ---- */
static uint32_t* g_rgb; static uint8_t* g_a; static uint8_t* g_out; static int g_cap;
static int LW, LH, OX, OY;
static int grow(int w, int h) {
    if ((size_t)w * h > (size_t)g_cap) {
        free(g_rgb); free(g_a); free(g_out);
        g_cap = w * h; g_rgb = malloc((size_t)g_cap * 4); g_a = malloc((size_t)g_cap); g_out = malloc((size_t)g_cap * 4);
        if (!g_rgb || !g_a || !g_out) { g_cap = 0; return 0; }
    }
    LW = w; LH = h;
    return 1;
}
static void fill(int x, int y, int w, int h, uint32_t c, int a) {
    for (int j = y < 0 ? 0 : y; j < y + h && j < LH; j++)
        for (int i = x < 0 ? 0 : x; i < x + w && i < LW; i++) { g_rgb[j * LW + i] = c; g_a[j * LW + i] = (uint8_t)a; }
}
static void frame(int x, int y, int w, int h, int t, uint32_t c) {
    fill(x, y, w, t, c, 255); fill(x, y + h - t, w, t, c, 255); fill(x, y, t, h, c, 255); fill(x + w - t, y, t, h, c, 255);
}
static void tri(int x, int y, int s, int right, uint32_t c) {         /* an arrow pointing left or right */
    for (int i = 0; i < s / 2 + 1; i++) {
        int hgt = s - 2 * i; if (hgt < 1) hgt = 1;
        fill(right ? x + i : x + s / 2 - i, y + i, 1, hgt, c, 255);
    }
}
static void hit(int row, int value, int x, int y, int w, int h) {
    if (E.nhits >= MAX_HITS) return;
    Hit* t = &E.hits[E.nhits++];
    t->row = row; t->value = value; t->r[0] = OX + x; t->r[1] = OY + y; t->r[2] = w; t->r[3] = h;
}
static void text_c(int x, int y, int w, float px, uint32_t c, const char* s) { text_draw(g_rgb, LW, LH, x + (w - text_width(px, s)) / 2, y, px, c, s); }

static const uint32_t BG = 0x0E1428, EDGE = 0x5A6CA8, GREY = 0x9AA3BE, DIM = 0x5C6684, WHITE = 0xFFFFFF, GOLD = 0xF8D860, CHIP = 0x22305C, CHIP_ON = 0x3A62B0;

/* a row of chips (numbers or colours): the one chosen outlined in gold */
static int chips(int row, int x, int y, int h, int cw, int gap, int n, const int* values, const char* const* labels, const uint32_t* colours, int chosen, int off, float px) {
    for (int i = 0; i < n; i++) {
        int cx = x + i * (cw + gap), on = values[i] == chosen && !off;
        if (colours) {
            fill(cx, y, cw, h, colours[i], off ? 90 : 255);
            if (on) { frame(cx - 2, y - 2, cw + 4, h + 4, 2, GOLD); frame(cx, y, cw, h, 1, 0x000000); }
            else frame(cx, y, cw, h, 1, 0x101010);
        } else {
            fill(cx, y, cw, h, on ? CHIP_ON : CHIP, 245);
            frame(cx, y, cw, h, on ? 2 : 1, on ? GOLD : 0x3A4670);
            text_c(cx, y + (h - (int)px) / 2 - (int)(px * 0.1f), cw, px, on ? WHITE : off ? DIM : 0xD0D6E8, labels[i]);
        }
        hit(row, values[i], cx, y, cw, h);
    }
    return x + n * (cw + gap);
}

const uint8_t* rced_draw(int ww, int wh, int* rect) {
    if (!E.shown || !text_ready()) { rect[0] = rect[1] = rect[2] = rect[3] = 0; E.rect[2] = 0; return NULL; }
    if (ww != E.w || wh != E.h) { E.w = ww; E.h = wh; E.dirty = 1; }
    float px = wh * 0.024f; if (px < 13) px = 13; if (px > 28) px = 28;
    if (E.folded) {                                              /* a tab: click it (or H) to open the screen again */
        const char* t = "Recreate a character  (H: open)";
        int pad = (int)(px * 0.6f), tw = text_width(px * 0.9f, t) + 2 * pad, th = (int)(px * 2.0f), m = (int)(px * 0.8f);
        E.rect[0] = m; E.rect[1] = m; E.rect[2] = tw; E.rect[3] = th;
        memcpy(rect, E.rect, sizeof E.rect);
        if (!E.dirty) return NULL;
        E.dirty = 0;
        if (!grow(tw, th)) return NULL;
        fill(0, 0, tw, th, BG, 220); frame(0, 0, tw, th, 2, GOLD);
        text_draw(g_rgb, LW, LH, pad, (th - (int)(px * 0.9f)) / 2 - (int)(px * 0.1f), px * 0.9f, WHITE, t);
        goto out;
    }
    int pad = (int)(px * 0.6f), lh = (int)(px * 2.1f), head = (int)(px * 2.2f), labw = (int)(px * 6.2f);
    int pw = (int)(px * 26); if (pw > ww * 11 / 20) pw = ww * 11 / 20; if (pw > ww - 2 * pad) pw = ww - 2 * pad;
    int ph = head + R_N * lh + (int)(px * 1.6f) + 2 * pad + (int)(px * 1.4f);
    int m = (int)(px * 0.8f);
    E.rect[0] = m; E.rect[1] = (wh - ph) / 2 > m ? (wh - ph) / 2 : m; E.rect[2] = pw; E.rect[3] = ph;
    memcpy(rect, E.rect, sizeof E.rect);
    if (!E.dirty) return NULL;
    E.dirty = 0;
    if (!grow(pw, ph)) return NULL;
    OX = E.rect[0]; OY = E.rect[1]; E.nhits = 0;
    int blocked = recreate_blocked() != NULL;
    const RcLook* l = &E.want;
    fill(0, 0, pw, ph, BG, 225);
    frame(0, 0, pw, ph, px > 20 ? 2 : 1, EDGE);
    fill(1, 1, pw - 2, head - 1, 0x1B2650, 235);
    text_draw(g_rgb, LW, LH, pad, (head - (int)px) / 2 - (int)(px * 0.1f), px * 1.05f, WHITE, "Recreate a character");
    {   /* "Hide" (H, Y): folds it to a tab, to walk or turn the camera and look */
        const char* hb = "Hide to look (H)"; float hp = px * 0.75f;
        int bw = text_width(hp, hb) + pad * 2, bh = (int)(head * 0.66f), bx = pw - pad - bw, by = (head - bh) / 2;
        fill(bx, by, bw, bh, CHIP, 245); frame(bx, by, bw, bh, 1, 0x5A6CA8);
        text_c(bx, by + (bh - (int)hp) / 2 - (int)(hp * 0.1f), bw, hp, WHITE, hb);
        E.r_fold[0] = OX + bx; E.r_fold[1] = OY + by; E.r_fold[2] = bw; E.r_fold[3] = bh; }
    int cx0 = pad + labw, avail = pw - cx0 - pad;
    int ch = (int)(lh * 0.66f), ar = (int)(px * 1.2f);
    for (int row = 0; row < R_N; row++) {
        int y = head + row * lh + pad / 2, cy = y + (lh - ch) / 2, ty = y + (lh - (int)px) / 2 - (int)(px * 0.1f);
        int sel = row == E.sel;
        if (sel) { fill(2, y, pw - 4, lh, 0x1E2C5C, 235); fill(2, y, (int)(px * 0.25f), lh, GOLD, 255); }
        if (row != R_BUTTONS) text_draw(g_rgb, LW, LH, pad + (int)(px * 0.4f), ty, px * 0.9f, blocked ? DIM : sel ? GOLD : 0xE6E6E6, LABEL[row]);
        char t[96];
        switch (row) {
        case R_WHO: case R_HEIGHT: case R_WIDTH: {           /* < value > */
            tri(cx0, cy + (ch - ar) / 2, ar, 0, sel ? GOLD : WHITE); hit(row, -1, cx0 - 4, y, ar + 8, lh);
            int vx = cx0 + ar + pad, vw = avail - 2 * (ar + pad);
            if (row == R_WHO) {
                RcLook o; int n = 0; for (int k = 0; k < 4; k++) if (recreate_read(k, &o)) n++;
                snprintf(t, sizeof t, "%s  (%d of %d)", (const char*)l->name, E.member + 1, n);
                text_c(vx, ty, vw, px, WHITE, t);
            } else {
                int v = row == R_HEIGHT ? l->height : l->width, pct = (v * 100 + 2048) / 4096;
                int bx = vx, bw = vw - (int)(px * 3.6f), by = cy + ch / 2 - 3;
                fill(bx, by, bw, 6, 0x2A3A66, 255);
                int pos = bx + (int)((long long)(v - RC_BODY_MIN) * (bw - 1) / (RC_BODY_MAX - RC_BODY_MIN));
                fill(bx, by, pos - bx, 6, 0x5A7AC8, 255);
                fill(pos - 4, cy + 2, 9, ch - 4, sel ? GOLD : WHITE, 255);
                int mid = bx + (int)((long long)(4096 - RC_BODY_MIN) * (bw - 1) / (RC_BODY_MAX - RC_BODY_MIN));
                fill(mid, by - 4, 1, 14, GREY, 255);
                snprintf(t, sizeof t, "%d%%", pct);
                text_draw(g_rgb, LW, LH, bx + bw + pad, ty, px, WHITE, t);
            }
            tri(cx0 + avail - ar, cy + (ch - ar) / 2, ar, 1, sel ? GOLD : WHITE); hit(row, -2, cx0 + avail - ar - 4, y, ar + 8, lh);
            break;
        }
        case R_BODY: {
            static const int v[2] = { 0, 1 }; static const char* const lb[2] = { "Man", "Woman" };
            chips(row, cx0, cy, ch, (int)(px * 5), pad, 2, v, lb, NULL, l->woman, 0, px * 0.9f);
            break;
        }
        case R_FACE: case R_HAIR: {
            int vals[RC_FACES], n = recreate_choices(l->woman, vals);
            static char lbuf[RC_FACES][16]; const char* lb[RC_FACES];
            int extra = 0;
            for (int i = 0; i < n; i++) {
                if (vals[i] <= RC_CREATOR) snprintf(lbuf[i], sizeof lbuf[i], "%d", vals[i]);
                else snprintf(lbuf[i], sizeof lbuf[i], "+%d", ++extra);
                lb[i] = lbuf[i];
            }
            int gap = 3, cw = (avail - (n - 1) * gap) / n; if (cw > (int)(px * 2.2f)) cw = (int)(px * 2.2f);
            int cur = row == R_FACE ? l->face : l->hair;
            chips(row, cx0, cy, ch, cw, gap, n, vals, lb, NULL, cur, 0, px * 0.78f);
            break;
        }
        case R_HAIRCOL: case R_EYES: case R_SKIN: {
            int n = row == R_SKIN ? RC_SKINS : RC_HAIR_COLOURS, vals[10];
            for (int i = 0; i < n; i++) vals[i] = i;
            const uint32_t* col = row == R_HAIRCOL ? HAIR_RGB : row == R_EYES ? EYE_RGB : SKIN_RGB;
            int cur = row == R_HAIRCOL ? l->hair_colour : row == R_EYES ? l->eye_colour : l->skin;
            int off = row == R_HAIRCOL && l->hair > RC_CREATOR;
            int gap = 4, cw = (avail - (n - 1) * gap) / n; if (cw > (int)(px * 2.2f)) cw = (int)(px * 2.2f);
            chips(row, cx0, cy, ch, cw, gap, n, vals, NULL, col, cur, off, px);
            if (off) text_draw(g_rgb, LW, LH, cx0 + pad, ty, px * 0.8f, WHITE, "Set by this hairstyle");
            break;
        }
        case R_NAME: {
            text_draw(g_rgb, LW, LH, cx0, ty, px, WHITE, (const char*)l->name);
            const char* b = "Rename..."; int bw = text_width(px * 0.85f, b) + 2 * pad, bx = cx0 + avail - bw;
            fill(bx, cy, bw, ch, sel ? CHIP_ON : CHIP, 245); frame(bx, cy, bw, ch, 1, sel ? GOLD : 0x3A4670);
            text_c(bx, cy + (ch - (int)(px * 0.85f)) / 2 - (int)(px * 0.1f), bw, px * 0.85f, WHITE, b);
            hit(row, 0, bx, cy, bw, ch);
            break;
        }
        case R_BUTTONS: {
            int bw = (pw - 2 * pad - 2 * pad) / 3, bh = (int)(lh * 0.78f), by = y + (lh - bh) / 2;
            for (int b = 0; b < B_N; b++) {
                int bx = pad + b * (bw + pad), on = sel && E.button == b;
                fill(bx, by, bw, bh, b == B_DONE ? (on ? 0x3A8A5A : 0x2A6A44) : on ? CHIP_ON : CHIP, 245);
                frame(bx, by, bw, bh, on ? 2 : 1, on ? GOLD : 0x3A4670);
                text_c(bx, by + (bh - (int)px) / 2 - (int)(px * 0.1f), bw, px, WHITE, BUTTON[b]);
                hit(row, 100 + b, bx, by, bw, bh);
            }
            break;
        }
        }
    }
    {   /* the status line, and what the selected row means */
        int y = head + R_N * lh + pad;
        const char* tip = "";
        switch (E.sel) {
        case R_WHO: tip = "Who to change: any party member."; break;
        case R_BODY: tip = "Changing the body: gear only the other body can wear has to come off first."; break;
        case R_FACE: tip = l->woman ? "1-10: the character creator's faces. +1 to +3: three it doesn't offer." : "1-10: the character creator's faces. +1: one it doesn't offer."; break;
        case R_HAIR: tip = l->woman ? "1-10: the creator's hairstyles. +1 to +3: three more, in their own colours." : "1-10: the creator's hairstyles. +1: one more, in its own colour."; break;
        case R_HAIRCOL: case R_EYES: case R_SKIN: tip = "The colours as the game's character creator has them."; break;
        case R_HEIGHT: case R_WIDTH: tip = "88% to 113%. The line marks 100%."; break;
        case R_NAME: tip = "Up to 10 letters, digits, spaces and . - '"; break;
        default: tip = "Done keeps the changes. Cancel puts back the looks from when this opened."; break;
        }
        text_draw(g_rgb, LW, LH, pad, y, px * 0.78f, GREY, tip);
        text_draw(g_rgb, LW, LH, pad, y + (int)(px * 1.3f), px * 0.78f, blocked ? GOLD : 0xC8D0E8, E.note[0] ? E.note : "");
        if (!blocked) text_draw(g_rgb, LW, LH, pw - pad - text_width(px * 0.7f, "Save in the game to keep it"), y + (int)(px * 1.35f), px * 0.7f, DIM, "Save in the game to keep it");
    }
out:
    for (int i = 0; i < LW * LH; i++) {
        uint32_t c = g_rgb[i];
        g_out[i * 4] = (uint8_t)(c >> 16); g_out[i * 4 + 1] = (uint8_t)(c >> 8); g_out[i * 4 + 2] = (uint8_t)c; g_out[i * 4 + 3] = g_a[i];
    }
    return g_out;
}
void rced_layer_size(int* w, int* h) { *w = LW; *h = LH; }
