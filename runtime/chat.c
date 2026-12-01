/* The chat box while playing together (chat.h): drawn into a small layer of
 * its own (gl_set_chat), at the window's bottom left. The words travel with
 * the session (session_chat_*); nothing is written to files. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "chat.h"
#include "session.h"
#include "text.h"
#include "menu_ingame.h"

static const char* const QUICK[] = {
    "Ready!", "Wait for me!", "Let's go!", "On my way!", "Over here!", "Thanks!",
    "Good game!", "Need healing!", "Heading to a grotto", "Back in a minute", "Sorry!", "Nice!",
};
#define N_QUICK ((int)(sizeof QUICK / sizeof QUICK[0]))
static const uint32_t NAME_COL[SESSION_MAX] = { 0xF8D860, 0x7FD8FF, 0xFF9EC8, 0x9CEB86 };

static struct {
    int shown;                     /* a session: the box is there */
    int collapsed;
    int typing;                    /* the keyboard types into the box */
    char text[SESSION_CHAT_LEN];
    int muted[SESSION_MAX];
    unsigned seen_seq;             /* the newest line seen (unread: newer ones from others) */
    int unread;
    int osk, quick;                /* the in-game keyboard / quick list was opened for the chat */
    int dirty;
    int w, h;                      /* the window's size */
    int rect[4];                   /* the layer: x, y, w, h in window pixels */
    int r_arrow[4], r_input[4], r_quick[4], r_tab[4];
    int r_names[SESSION_MAX][4];
    char names[SESSION_MAX][32]; int n, me, state;
    unsigned drawn_seq; int pulse;
    char note[80]; int note_frames;   /* "Too fast" etc., inside the box */
} C = { .collapsed = 1, .dirty = 1 };   /* (folded at first: players open it themselves) */

/* Open rooms (strangers): words starting with these shown as ***. Kept backwards here, so
 * the source doesn't read like a list of them; the mute is there for anything worse. */
static const char* const FILTER_REV[] = { "kcuf", "tihs", "hctib", "tnuc", "elohssa", "dratsab", "erohw", "tuls", "ssup",
                                          "reggin", "aggin", "toggaf", "draterr", "drater", "epar" };
static void filter_words(char* t) {
    char w[24];
    for (char* p = t; *p; ) {
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z'))) { p++; continue; }
        char* st = p; int prev_letter = st > t && ((st[-1] >= 'a' && st[-1] <= 'z') || (st[-1] >= 'A' && st[-1] <= 'Z'));
        while ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z')) p++;
        if (prev_letter) continue;
        for (size_t k = 0; k < sizeof FILTER_REV / sizeof FILTER_REV[0]; k++) {
            size_t n = strlen(FILTER_REV[k]); if (n >= sizeof w || (size_t)(p - st) < n) continue;
            for (size_t i = 0; i < n; i++) w[i] = FILTER_REV[k][n - 1 - i]; w[n] = 0;
            size_t i = 0; while (i < n && (st[i] | 0x20) == w[i]) i++;
            if (i == n) { for (char* q = st; q < p; q++) *q = '*'; break; }
        }
    }
}

static uint32_t* g_rgb; static uint8_t* g_a; static uint8_t* g_out; static int g_cap;
static int LW, LH;

static void fill(int x, int y, int w, int h, uint32_t c, int a) {
    for (int j = y < 0 ? 0 : y; j < y + h && j < LH; j++)
        for (int i = x < 0 ? 0 : x; i < x + w && i < LW; i++) { g_rgb[j * LW + i] = c; g_a[j * LW + i] = (uint8_t)a; }
}
static void frame(int x, int y, int w, int h, int t, uint32_t c, int a) {
    fill(x, y, w, t, c, a); fill(x, y + h - t, w, t, c, a); fill(x, y, t, h, c, a); fill(x + w - t, y, t, h, c, a);
}
static void tri(int x, int y, int s, int right, uint32_t c) {
    for (int j = 0; j < s; j++) { int half = j < s / 2 ? j : s - 1 - j; fill(right ? x : x + s / 2 - half, y + j, half + 1, 1, c, 255); }
}
static void set_rect(int* r, int x, int y, int w, int h) { r[0] = x; r[1] = y; r[2] = w; r[3] = h; }
static int in(const int* r, int x, int y) { return r[2] > 0 && x >= r[0] && x < r[0] + r[2] && y >= r[1] && y < r[1] + r[3]; }

/* text that fits in max_w: the end shown (typing) or cut with "..." */
static void text_fit(int x, int y, int max_w, float px, uint32_t c, const char* s, int keep_end) {
    if (text_width(px, s) <= max_w) { text_draw(g_rgb, LW, LH, x, y, px, c, s); return; }
    if (keep_end) {
        while (*s && text_width(px, s) > max_w) { s++; while (((unsigned char)*s & 0xC0) == 0x80) s++; }
        text_draw(g_rgb, LW, LH, x, y, px, c, s); return;
    }
    char t[200]; size_t n = strlen(s); if (n > 190) n = 190;
    while (n > 0) {
        memcpy(t, s, n); strcpy(t + n, "...");
        if (text_width(px, t) <= max_w) break;
        n--; while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
    }
    text_draw(g_rgb, LW, LH, x, y, px, c, t);
}
/* one chat line, wrapped: "Name: words"; returns its lines' tops (draw 0: measures) */
static int line_wrap(int x, int y, int max_w, float px, const ChatLine* l, int draw) {
    char name[40]; snprintf(name, sizeof name, "%s: ", l->name);
    int nw = text_width(px, name), lh = (int)(px * 1.3f), h = 0, cx = nw;
    if (draw) text_draw(g_rgb, LW, LH, x, y, px, l->from >= 0 && l->from < SESSION_MAX ? NAME_COL[l->from] : 0xFFFFFF, name);
    const char* s = l->text; char buf[SESSION_CHAT_LEN];
    while (*s) {                                                      /* the longest run of whole words that fits */
        size_t best = 0, i = 0;
        for (;;) {
            size_t j = i; while (s[j] && s[j] != ' ') j++;
            memcpy(buf, s, j); buf[j] = 0;
            if (text_width(px, buf) > max_w - cx) { if (!best && cx == 0) { best = j; } break; }
            best = j;
            if (!s[j]) break;
            i = j + 1;
        }
        if (!best) { if (cx) { h += lh; cx = 0; continue; } best = strlen(s); }
        memcpy(buf, s, best); buf[best] = 0;
        if (draw) text_draw(g_rgb, LW, LH, x + cx, y + h, px, 0xF2F2F2, buf);
        s += best; while (*s == ' ') s++;
        h += lh; cx = 0;
    }
    if (!l->text[0]) h += lh;
    return h;
}

int chat_shown(void) { return C.shown; }
int chat_typing(void) { return C.shown && C.typing; }
int chat_contains(int x, int y) { return C.shown && in(C.rect, x, y); }

static void stop_typing(void) { if (C.typing) { C.typing = 0; SDL_StopTextInput(); C.dirty = 1; } }
static void start_typing(void) { if (!C.typing) { C.typing = 1; C.collapsed = 0; SDL_StartTextInput(); C.dirty = 1; } }
static void say(const char* t) {
    int r = session_chat_send(t);
    if (r < 0) { snprintf(C.note, sizeof C.note, "One message at a time..."); C.note_frames = 90; }
    C.dirty = 1;
}

void chat_toggle(void) { C.collapsed = !C.collapsed; if (C.collapsed) stop_typing(); C.dirty = 1; }
void chat_type(int with_osk) {
    if (!C.shown) return;
    C.collapsed = 0; C.dirty = 1;
    if (with_osk) { C.osk = 1; ingame_text_begin("Chat", "Your message to everyone in the session:", "", SESSION_CHAT_LEN - 1); }
    else start_typing();
}
void chat_quick(void) {
    if (!C.shown) return;
    C.quick = 1;
    ingame_list_begin("Quick messages", QUICK, NULL, N_QUICK, 0, "A / Enter: send     B / Esc: back");
}

void chat_text(const char* utf8) {
    if (!C.typing) return;
    size_t n = strlen(C.text), m = strlen(utf8);
    if (n + m < sizeof C.text) { memcpy(C.text + n, utf8, m + 1); C.dirty = 1; }
}
int chat_key(int scancode, int ctrl) {
    if (!C.typing) return 0;
    if (scancode == SDL_SCANCODE_RETURN || scancode == SDL_SCANCODE_KP_ENTER) {
        if (C.text[0]) say(C.text);
        C.text[0] = 0; stop_typing();
    } else if (scancode == SDL_SCANCODE_ESCAPE) { stop_typing(); }
    else if (scancode == SDL_SCANCODE_BACKSPACE) {
        size_t n = strlen(C.text);
        while (n > 0) { n--; if (((unsigned char)C.text[n] & 0xC0) != 0x80) break; }
        C.text[n] = 0; C.dirty = 1;
    } else if (ctrl && scancode == SDL_SCANCODE_V) {
        char* c = SDL_GetClipboardText();
        if (c) { for (char* p = c; *p; p++) if (*p == '\n' || *p == '\r') *p = ' '; chat_text(c); SDL_free(c); }
    }
    return 1;                                                         /* every key: the box's while typing */
}
int chat_mouse_down(int x, int y) {
    if (!C.shown) return 0;
    if (!in(C.rect, x, y)) { if (C.typing && !C.text[0]) stop_typing(); return 0; }
    if (C.collapsed) { if (in(C.r_tab, x, y)) chat_toggle(); return 1; }
    if (in(C.r_arrow, x, y)) { chat_toggle(); return 1; }
    if (in(C.r_quick, x, y)) { chat_quick(); return 1; }
    if (in(C.r_input, x, y)) { start_typing(); return 1; }
    for (int k = 0; k < C.n && k < SESSION_MAX; k++)
        if (k != C.me && in(C.r_names[k], x, y)) {
            C.muted[k] = !C.muted[k];
            snprintf(C.note, sizeof C.note, "%s %s", C.names[k], C.muted[k] ? "is muted (click again to hear them)" : "can be heard again");
            C.note_frames = 150; C.dirty = 1; return 1;
        }
    return 1;
}

/* each frame: the session's state, new lines, the in-game keyboard's / list's answer */
void chat_frame(void) {
    SessionInfo si; session_info(&si);
    int shown = !session_hidden() && (si.state == 2 || si.state == 3);
    if (shown != C.shown) { C.shown = shown; C.dirty = 1; if (!shown) stop_typing(); }
    if (!shown) return;
    if (si.n != C.n || si.me != C.me || si.state != C.state) C.dirty = 1;
    for (int k = 0; k < si.n && k < SESSION_MAX; k++) if (strcmp(C.names[k], si.names[k])) { snprintf(C.names[k], 32, "%s", si.names[k]); C.dirty = 1; }
    C.n = si.n; C.me = si.me; C.state = si.state;
    unsigned seq = session_chat_seq();
    if (seq != C.seen_seq) {
        ChatLine l[SESSION_CHAT_KEEP]; int n = session_chat_lines(l, SESSION_CHAT_KEEP);
        int news = (int)(seq - C.seen_seq); if (news > n) news = n;
        for (int i = n - news; i < n; i++) if (l[i].from != C.me && !(l[i].from >= 0 && l[i].from < SESSION_MAX && C.muted[l[i].from])) C.unread++;
        C.seen_seq = seq; C.dirty = 1;
    }
    if (!C.collapsed) C.unread = 0;
    if (C.osk) { char t[SESSION_CHAT_LEN]; int r = ingame_text_result(t, sizeof t); if (r != -2) { C.osk = 0; if (r == 1 && t[0]) say(t); } }
    if (C.quick) { int r = ingame_list_result(); if (r != -2) { C.quick = 0; if (r >= 0 && r < N_QUICK) say(QUICK[r]); } }
    {   /* tests: DQIX_TEST_CHAT="ms:words|ms:!fold|ms:!type words" (from the start): sent, folded, typed and sent */
        static char spec[600]; static int init; static const char* p;
        if (!init) { init = 1; const char* e = getenv("DQIX_TEST_CHAT"); if (e) { snprintf(spec, sizeof spec, "%s", e); p = spec; } }
        while (p && *p) {
            unsigned at = (unsigned)atoi(p); if (SDL_GetTicks() < at) break;
            const char* c = strchr(p, ':'); const char* end = strchr(p, '|');
            char w[SESSION_CHAT_LEN] = ""; if (c && (!end || c < end)) { size_t n = (size_t)((end ? end : c + strlen(c)) - (c + 1)); if (n >= sizeof w) n = sizeof w - 1; memcpy(w, c + 1, n); w[n] = 0; }
            if (!strcmp(w, "!fold")) chat_toggle();
            else if (!strncmp(w, "!type ", 6)) { start_typing(); snprintf(C.text, sizeof C.text, "%s", w + 6); C.dirty = 1; }
            else if (!strcmp(w, "!enter")) chat_key(SDL_SCANCODE_RETURN, 0);
            else if (!strncmp(w, "!kick", 5)) session_kick(atoi(w + 5));
            else if (!strncmp(w, "!mute", 5)) { int k = atoi(w + 5); if (k >= 0 && k < SESSION_MAX) C.muted[k] = !C.muted[k]; C.dirty = 1; }
            else if (w[0]) say(w);
            p = end ? end + 1 : NULL;
        }
    }
    if (C.note_frames > 0 && --C.note_frames == 0) C.dirty = 1;
    if (C.collapsed && C.unread) { int p = (int)(SDL_GetTicks() / 120) % 16; if (p != C.pulse) { C.pulse = p; C.dirty = 1; } }
    if (C.typing) { int p = (int)(SDL_GetTicks() / 500) & 1; if (p != C.pulse) { C.pulse = p; C.dirty = 1; } }   /* (the cursor) */
}

static int grow(int w, int h) {
    if ((size_t)w * h > (size_t)g_cap) {
        free(g_rgb); free(g_a); free(g_out);
        g_cap = w * h; g_rgb = malloc((size_t)g_cap * 4); g_a = malloc((size_t)g_cap); g_out = malloc((size_t)g_cap * 4);
        if (!g_rgb || !g_a || !g_out) { g_cap = 0; return 0; }
    }
    LW = w; LH = h;
    return 1;
}

/* The box's layer for a window of ww x wh: NULL if unchanged (or none: rect w 0) */
const uint8_t* chat_draw(int ww, int wh, int* rect) {
    if (!C.shown || !text_ready()) { rect[0] = rect[1] = rect[2] = rect[3] = 0; return NULL; }
    if (ww != C.w || wh != C.h) { C.w = ww; C.h = wh; C.dirty = 1; }
    float px = wh * 0.025f; if (px < 14) px = 14; if (px > 30) px = 30;
    int m = (int)(px * 0.8f), pad = (int)(px * 0.55f), lh = (int)(px * 1.3f), bw = px > 20 ? 2 : 1;
    const uint32_t BG = 0x0E1428, EDGE = 0x5A6CA8, GREY = 0x9AA3BE, WHITE = 0xFFFFFF, GOLD = 0xF8D860;
    if (C.collapsed) {                                                /* a tab: the arrow, "Chat", the unread count */
        char t[40]; snprintf(t, sizeof t, C.unread ? "Chat  %d new" : "Chat", C.unread);
        int tw = (int)(px * 1.6f) + text_width(px, t) + 2 * pad, th = (int)(px * 2.0f);
        set_rect(C.rect, m, wh - m - th, tw, th);
        memcpy(rect, C.rect, sizeof C.rect);
        if (!C.dirty) return NULL;
        C.dirty = 0;
        if (!grow(tw, th)) return NULL;
        set_rect(C.r_tab, C.rect[0], C.rect[1], tw, th);
        float glow = C.unread ? 0.5f + 0.5f * sinf((float)C.pulse / 16.0f * 6.2832f) : 0;
        uint32_t edge = C.unread ? (uint32_t)(0x80 + (int)(0x78 * glow)) << 16 | (uint32_t)(0x68 + (int)(0x70 * glow)) << 8 | 0x30 : EDGE;
        fill(0, 0, tw, th, BG, 215);
        frame(0, 0, tw, th, bw + (C.unread ? 1 : 0), edge, 255);
        int s = (int)(px * 0.7f);
        tri(pad, (th - s) / 2, s, 1, C.unread ? GOLD : WHITE);
        text_draw(g_rgb, LW, LH, pad + (int)(px * 1.1f), (th - (int)px) / 2 - (int)(px * 0.1f), px, C.unread ? GOLD : WHITE, t);
        goto out;
    }
    {
        int pw = (int)(px * 21); if (pw > ww * 2 / 5) pw = ww * 2 / 5; if (pw < 220) pw = 220;
        int rows = 8;
        int head = (int)(px * 1.9f), who = lh + pad / 2, inp = (int)(px * 2.0f);
        int ph = head + who + rows * lh + pad + inp + pad;
        if (ph > wh / 2) { rows = (wh / 2 - head - who - inp - 2 * pad) / lh; if (rows < 3) rows = 3; ph = head + who + rows * lh + pad + inp + pad; }
        set_rect(C.rect, m, wh - m - ph, pw, ph);
        memcpy(rect, C.rect, sizeof C.rect);
        if (!C.dirty) return NULL;
        C.dirty = 0;
        if (!grow(pw, ph)) return NULL;
        int ox = C.rect[0], oy = C.rect[1];
        fill(0, 0, pw, ph, BG, 200);
        frame(0, 0, pw, ph, bw, EDGE, 230);
        /* the head: the arrow that folds it away, "Chat", the hint */
        fill(bw, bw, pw - 2 * bw, head - bw, 0x1B2650, 225);
        int s = (int)(px * 0.7f);
        tri(pad, (head - s) / 2, s, 0, WHITE);
        set_rect(C.r_arrow, ox, oy, pad * 2 + s, head);
        text_draw(g_rgb, LW, LH, pad * 2 + s, (head - (int)px) / 2 - (int)(px * 0.1f), px, WHITE, "Chat");
        text_fit(pad * 3 + s + text_width(px, "Chat"), (head - (int)(px * 0.8f)) / 2, pw - (pad * 4 + s + text_width(px, "Chat")), px * 0.78f, GREY,
                 session_public() ? (C.state == 2 ? "open room, in the lobby" : "open room") : C.state == 2 ? "in the lobby" : "playing together", 0);
        /* who's here (click a name: mute) */
        int y = head + pad / 3, x = pad;
        for (int k = 0; k < SESSION_MAX; k++) C.r_names[k][2] = 0;
        for (int k = 0; k < C.n && k < SESSION_MAX; k++) {
            char t[48]; snprintf(t, sizeof t, "%s%s", C.names[k], k == C.me ? " (you)" : C.muted[k] ? " (muted)" : "");
            float np = px * 0.8f; int tw = text_width(np, t);
            if (x + tw > pw - pad) break;
            fill(x, y + (int)(np * 0.35f), (int)(np * 0.45f), (int)(np * 0.45f), NAME_COL[k], 255);   /* their colour */
            text_draw(g_rgb, LW, LH, x + (int)(np * 0.7f), y, np, C.muted[k] ? GREY : 0xE6E6E6, t);
            set_rect(C.r_names[k], ox + x, oy + y, tw + (int)(np * 0.7f), lh);
            x += tw + (int)(np * 0.7f) + pad;
        }
        fill(pad, head + who, pw - 2 * pad, 1, 0x34406A, 255);
        /* the lines, the newest at the bottom */
        int top = head + who + pad / 3, bottom = top + rows * lh;
        ChatLine l[SESSION_CHAT_KEEP]; int n = session_chat_lines(l, SESSION_CHAT_KEEP);
        if (session_public()) for (int i = 0; i < n; i++) filter_words(l[i].text);   /* an open room: the word filter */
        int yb = bottom;
        float tp = px * 0.9f;
        if (C.note_frames > 0) { yb -= lh; text_fit(pad, yb, pw - 2 * pad, tp, GREY, C.note, 0); }
        for (int i = n - 1; i >= 0 && yb > top; i--) {
            if (l[i].from >= 0 && l[i].from < SESSION_MAX && C.muted[l[i].from]) continue;
            int h = line_wrap(0, 0, pw - 2 * pad, tp, &l[i], 0);
            if (yb - h < top) break;
            yb -= h;
            line_wrap(pad, yb, pw - 2 * pad, tp, &l[i], 1);
        }
        if (!n && C.note_frames <= 0)
            text_fit(pad, bottom - lh, pw - 2 * pad, tp, GREY, "Say hello! Click below to type.", 0);
        /* the line to type in, and Quick */
        int iy = ph - pad - inp, qw = text_width(px * 0.85f, "Quick") + 2 * pad;
        int iw = pw - 3 * pad - qw;
        fill(pad, iy, iw, inp, C.typing ? 0x23305E : 0x161E3C, 240);
        frame(pad, iy, iw, inp, bw, C.typing ? GOLD : 0x3A4670, 255);
        set_rect(C.r_input, ox + pad, oy + iy, iw, inp);
        int ty = iy + (inp - (int)(px * 0.9f)) / 2 - (int)(px * 0.1f);
        if (C.typing) {
            char t[SESSION_CHAT_LEN + 2]; snprintf(t, sizeof t, "%s%s", C.text, C.pulse ? "|" : " ");
            text_fit(pad * 2, ty, iw - 2 * pad, px * 0.9f, WHITE, t, 1);
        } else text_fit(pad * 2, ty, iw - 2 * pad, px * 0.9f, GREY, C.text[0] ? C.text : "Click here to type...", 0);
        int qx = pw - pad - qw;
        fill(qx, iy, qw, inp, 0x2F4C8C, 245);
        frame(qx, iy, qw, inp, bw, 0x6A80C0, 255);
        text_draw(g_rgb, LW, LH, qx + pad, iy + (inp - (int)(px * 0.85f)) / 2 - (int)(px * 0.1f), px * 0.85f, WHITE, "Quick");
        set_rect(C.r_quick, ox + qx, oy + iy, qw, inp);
    }
out:
    for (int i = 0; i < LW * LH; i++) {
        uint32_t c = g_rgb[i];
        g_out[i * 4] = (uint8_t)(c >> 16); g_out[i * 4 + 1] = (uint8_t)(c >> 8); g_out[i * 4 + 2] = (uint8_t)c; g_out[i * 4 + 3] = g_a[i];
    }
    return g_out;
}
void chat_layer_size(int* w, int* h) { *w = LW; *h = LH; }
