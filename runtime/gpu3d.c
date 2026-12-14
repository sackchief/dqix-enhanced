/* 3D engine: geometry (command FIFO and ports, matrix stacks, lighting,
 * polygon assembly, clipping, viewport) and the software rasterizer.
 *
 * Everything works in the DS's own fixed-point formats and follows the
 * hardware's rounding, edge, interpolation and pixel rules, so frames come out
 * pixel-identical to the DS ("Classic"). These rules were worked out by the
 * melonDS project (GPU3D.cpp, GPU3D_Soft.cpp, GPL); this is a C
 * reimplementation of the same behaviour, checked frame by frame against a
 * melonDS build (tools: the reference runner, DQIX_CRC).
 *
 * Timing: polygons are collected into one of two polygon/vertex RAM banks.
 * SWAP_BUFFERS (FLUSH) takes effect at VBlank (scanline 192): the bank becomes
 * the render list and the registers that affect rendering are latched. The
 * frame is rendered at scanline 215 and shown during the next frame, read
 * line by line by the 2D engine as BG0. Without a new FLUSH the last list is
 * rendered again with the newly latched registers, like the hardware. */
#include <stdlib.h>
#include "free_camera.h"
#include <string.h>
#include "nds.h"
#include "gpu3d.h"
#include <time.h>
#ifdef DQIX_TIMING   /* render timing for performance work (Linux test builds) */
static double ms_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
#else
static double ms_now(void) { return 0; }
#endif

typedef int32_t s32; typedef uint32_t u32; typedef int64_t s64; typedef uint64_t u64;
typedef int16_t s16; typedef uint16_t u16; typedef uint8_t u8;

#define IO8_(o)  (g_io[o])
#define IO16_(o) (*(uint16_t*)&g_io[o])
#define IO32_(o) (*(uint32_t*)&g_io[o])

/* ---------------------------------------------------------------- types */
typedef struct {
    s32 pos[4];            /* clip space */
    s32 col[3];            /* 5-bit colour << 12 (kept like this through clipping) */
    s16 tex[2];            /* 12.4 texel coordinates */
    int clipped;
    s32 fpos[2];           /* screen position */
    s32 fcol[3];           /* 9-bit colour for the rasterizer */
    s32 hpos[2];           /* screen position with 4 fractional bits (GPU renderer) */
} Vtx;

typedef struct {
    Vtx* v[10];
    u32 n;
    s32 z[10], w[10];
    int wbuf;
    u32 attr, texparam, texpal;
    int degenerate, facing, translucent, shadowmask, shadow;
    u32 vtop, vbot;
    s32 ytop, ybot, xtop, xbot;
    u32 sortkey;
    int hidden;            /* drawn under a hidden tag (g_gx_hide): left out of the picture only */
    int ui_moved;          /* dynamic widescreen: how far a window moves right, DS pixels (ui_shift_classify) */
    int ui_dy;             /* ...and up (a battle message too wide to clear the panels: above them) */
} HPoly;

/* Tags (tags.txt): the recompiled code calls gx_tag_begin/end around calls
 * whose drawing can be hidden. Polygons drawn under a tag in g_gx_hide are
 * kept (the polygon count, everything the game can read) but not drawn.
 *
 * The game doesn't always send its 3D commands at once: DQIX collects them in
 * a small queue (SubmitCommandToGeometryFifo: the pointer at 0x0210CF78 ->
 * { u32 count; u32 words[192]; }) that goes to the 3D chip later. So at the
 * end of a tagged call, the textures it queued (TEXIMAGE_PARAM) are noted,
 * and until the next frame, polygons with exactly those textures carry the
 * tag too. */
int g_gx_tag;
int g_gx_hide;

/* Texture memory beyond the DS's (for mods: characters the DS has no room for). A second texture image
 * memory (512 KB) and palette memory (96 KB), laid out like the DS's own. A polygon uses them when bit 15
 * of its palette base (TEXPLTT_BASE: the DS reads only bits 0-12) is set; anything drawn under the tag
 * GX_TAG_EXTRA_TEX gets that bit. Nothing changes until a mod asks for the memory (gpu3d_extra_tex). */
static uint8_t g_tex_extra[0x80000], g_pltt_extra[0x18000];
static int g_tex_extra_on;
static u32 g_extra_pltt_from;                   /* under the tag, only palette bases from this one up (the mod's own) */
uint8_t* gpu3d_extra_tex(int pltt) { g_tex_extra_on = 1; return pltt ? g_pltt_extra : g_tex_extra; }
void gpu3d_extra_pltt_from(uint32_t base) { g_extra_pltt_from = base; }
static inline int extra_pltt(u32 v) { return (v & GX_PLTT_EXTRA) || ((g_gx_tag & GX_TAG_EXTRA_TEX) && (v & 0x1FFF) >= g_extra_pltt_from); }
#define GXQ_PTR 0x0210CF78u
#define TAGTEX_MAX 16
static u32 tagtex[TAGTEX_MAX]; static int tagtex_tag[TAGTEX_MAX], n_tagtex;
static u32 tag_q, tag_count;
static const uint8_t param_count[256];

int gx_tag_begin(int tag) {
    int prev = g_gx_tag;
    g_gx_tag = tag;
    tag_q = mem_read32(GXQ_PTR);
    tag_count = tag_q ? mem_read32(tag_q) : 0;
    return prev;
}

void gx_tag_end(int previous) {
    u32 q = mem_read32(GXQ_PTR);
    if (q && q == tag_q && g_gx_tag) {
        u32 end = mem_read32(q), i = end >= tag_count ? tag_count : 0;     /* emptied during the call: from the start */
        if (end > 192) end = 192;
        int tag = g_gx_tag & ~GX_TAG_EXTRA_TEX;
        while (i < end) {
            u32 w = mem_read32(q + 4 + i * 4); i++;
            for (int k = 0; k < 4 && (w >> (8 * k)); k++) {
                uint8_t cmd = (uint8_t)(w >> (8 * k));
                if (cmd == 0x2A && i < end && tag && n_tagtex < TAGTEX_MAX) { tagtex[n_tagtex] = mem_read32(q + 4 + i * 4); tagtex_tag[n_tagtex++] = tag; }
                /* drawn with the extra texture memory: its palette bases (still in the queue) say so */
                if (cmd == 0x2B && i < end && (g_gx_tag & GX_TAG_EXTRA_TEX) && g_tex_extra_on) { u32 a = q + 4 + i * 4, v = mem_read32(a); if (extra_pltt(v)) mem_write32(a, v | GX_PLTT_EXTRA); }
                i += param_count[cmd];
            }
        }
    }
    g_gx_tag = previous;
}

static int poly_tag(u32 tp) {
    int t = g_gx_tag;
    for (int i = 0; i < n_tagtex; i++) if (tagtex[i] == tp) t |= tagtex_tag[i];
    return t;
}

/* ---------------------------------------------------------------- geometry state */
static s32 m_proj[16], m_pos[16], m_vec[16], m_tex[16], m_clip[16];
static s32 st_proj[16], st_pos[32][16], st_vec[32][16], st_tex[16];
static s32 sp_proj, sp_pos, sp_tex;
static int g_newobj_hide;   /* (see box_test) */
static int clip_dirty = 1;
static u32 mtx_mode;
static u32 gxstat;                      /* bit 1 box test result, bit 15 stack error, bits 30-31 IRQ mode */

static u32 poly_mode, poly_attr, cur_poly_attr, tex_param, tex_pal;
static s16 cur_vtx[3];
static u8 vtx_color[3];
static s16 tex_coords[2], raw_tex[2], normal[3];
static s16 light_dir[4][3];
static s32 spec_recip[4];
static u8 light_col[4][3];
static u8 mat_dif[3], mat_amb[3], mat_spe[3], mat_emi[3];
static int use_shine;
static u8 shine_table[128];
static u32 viewport[6];
static s32 postest[4];
static s16 vectest[3];

static Vtx tmp_vtx[4];
static u32 vtx_num, vtx_in_poly, consecutive;
static HPoly* last_strip;
static u32 n_opaque;

#define VTX_MAX 6144                  /* the DS's vertex and polygon RAM */
#define POLY_MAX 2048
#define VTX_CAP (VTX_MAX * 2)          /* room for more while the free camera draws both sides */
#define POLY_CAP (POLY_MAX * 2)
static Vtx vram_bank_v[VTX_CAP * 2];
static HPoly pram[POLY_CAP * 2];
static Vtx* cur_vram; static HPoly* cur_pram;
static u32 n_vtx, n_poly, cur_bank;
static HPoly* render_list[POLY_CAP];
static u32 render_n;
static u32 flush_request, flush_attr;

/* registers latched at VBlank for rendering */
static u32 r_disp, r_clear1, r_clear2, r_fogcolor, r_fogoffset, r_fogshift;
static u8 r_alpharef;
static u16 r_toon[32], r_edge[8];
static u8 r_fogtab[34];
static int g_3d_have_frame;

/* ---------------------------------------------------------------- matrices (m = s * m) */
static void mtx_identity(s32* m) { memset(m, 0, 64); m[0] = m[5] = m[10] = m[15] = 0x1000; }
static void mtx_load4x4(s32* m, const u32* s) { for (int i = 0; i < 16; i++) m[i] = (s32)s[i]; }
static void mtx_load4x3(s32* m, const u32* s) {
    for (int r = 0; r < 4; r++) { for (int c = 0; c < 3; c++) m[r * 4 + c] = (s32)s[r * 3 + c]; m[r * 4 + 3] = r == 3 ? 0x1000 : 0; }
}
static void mtx_mult4x4(s32* m, const u32* p) {
    s32 t[16], s[16]; memcpy(t, m, 64); for (int i = 0; i < 16; i++) s[i] = (s32)p[i];
    for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++)
        m[r * 4 + c] = (s32)(((s64)s[r * 4] * t[c] + (s64)s[r * 4 + 1] * t[4 + c] + (s64)s[r * 4 + 2] * t[8 + c] + (s64)s[r * 4 + 3] * t[12 + c]) >> 12);
}
static void mtx_mult4x3(s32* m, const u32* p) {
    s32 t[16], s[12]; memcpy(t, m, 64); for (int i = 0; i < 12; i++) s[i] = (s32)p[i];
    for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++)
        m[r * 4 + c] = (s32)(((s64)s[r * 3] * t[c] + (s64)s[r * 3 + 1] * t[4 + c] + (s64)s[r * 3 + 2] * t[8 + c]) >> 12);
    for (int c = 0; c < 4; c++)
        m[12 + c] = (s32)(((s64)s[9] * t[c] + (s64)s[10] * t[4 + c] + (s64)s[11] * t[8 + c] + (s64)0x1000 * t[12 + c]) >> 12);
}
static void mtx_mult3x3(s32* m, const u32* p) {
    s32 t[12], s[9]; memcpy(t, m, 48); for (int i = 0; i < 9; i++) s[i] = (s32)p[i];
    for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++)
        m[r * 4 + c] = (s32)(((s64)s[r * 3] * t[c] + (s64)s[r * 3 + 1] * t[4 + c] + (s64)s[r * 3 + 2] * t[8 + c]) >> 12);
}
static void mtx_scale(s32* m, const u32* p) {
    for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++) m[r * 4 + c] = (s32)(((s64)(s32)p[r] * m[r * 4 + c]) >> 12);
}
static void mtx_translate(s32* m, const u32* p) {
    s32 s0 = (s32)p[0], s1 = (s32)p[1], s2 = (s32)p[2];
    for (int c = 0; c < 4; c++) m[12 + c] += (s32)(((s64)s0 * m[c] + (s64)s1 * m[4 + c] + (s64)s2 * m[8 + c]) >> 12);
}
static void update_clip(void) {
    if (!clip_dirty) return;
    clip_dirty = 0;
    memcpy(m_clip, m_proj, 64);
    u32 p[16]; for (int i = 0; i < 16; i++) p[i] = (u32)m_pos[i];
    mtx_mult4x4(m_clip, p);
}

/* ---------------------------------------------------------------- clipping */
static void clip_segment(Vtx* out, const Vtx* vin, const Vtx* vout, int comp, s32 plane, int attribs) {
    s64 fnum = (s64)vin->pos[3] - (s64)plane * vin->pos[comp];
    s32 fden = (s32)(fnum - ((s64)vout->pos[3] - (s64)plane * vout->pos[comp]));
#define INTERP(var) out->var = (s32)(vin->var + ((s64)(vout->var - vin->var) * fnum) / fden)
    if (comp != 0) INTERP(pos[0]);
    if (comp != 1) INTERP(pos[1]);
    if (comp != 2) INTERP(pos[2]);
    INTERP(pos[3]);
    out->pos[comp] = plane * out->pos[3];
    if (attribs) {
        INTERP(col[0]); INTERP(col[1]); INTERP(col[2]);
        out->tex[0] = (s16)(vin->tex[0] + ((s64)(vout->tex[0] - vin->tex[0]) * fnum) / fden);
        out->tex[1] = (s16)(vin->tex[1] + ((s64)(vout->tex[1] - vin->tex[1]) * fnum) / fden);
    }
#undef INTERP
    out->clipped = 1;
}

static int clip_plane(Vtx* v, int n, int clipstart, int comp, int attribs) {
    Vtx temp[10];
    int c = clipstart;
    if (clipstart == 2) { temp[0] = v[0]; temp[1] = v[1]; }
    for (int i = clipstart; i < n; i++) {
        int prev = i - 1; if (prev < 0) prev = n - 1;
        int next = i + 1; if (next >= n) next = 0;
        Vtx vtx = v[i];
        if (vtx.pos[comp] > vtx.pos[3]) {
            if (comp == 2 && !(cur_poly_attr & (1 << 12))) return 0;   /* far plane: reject unless "render far" */
            if (v[prev].pos[comp] <= v[prev].pos[3]) clip_segment(&temp[c++], &vtx, &v[prev], comp, 1, attribs);
            if (v[next].pos[comp] <= v[next].pos[3]) clip_segment(&temp[c++], &vtx, &v[next], comp, 1, attribs);
        } else temp[c++] = vtx;
    }
    n = c; c = clipstart;
    for (int i = clipstart; i < n; i++) {
        int prev = i - 1; if (prev < 0) prev = n - 1;
        int next = i + 1; if (next >= n) next = 0;
        Vtx vtx = temp[i];
        if (vtx.pos[comp] < -vtx.pos[3]) {
            if (temp[prev].pos[comp] >= -temp[prev].pos[3]) clip_segment(&v[c++], &vtx, &temp[prev], comp, -1, attribs);
            if (temp[next].pos[comp] >= -temp[next].pos[3]) clip_segment(&v[c++], &vtx, &temp[next], comp, -1, attribs);
        } else v[c++] = vtx;
    }
    for (int i = 0; i < c; i++)
        for (int k = 0; k < 3; k++) { v[i].col[k] &= ~0xFFF; v[i].col[k] += 0xFFF; }
    return c;
}

static int clip_polygon(Vtx* v, int n, int clipstart, int attribs) {
    n = clip_plane(v, n, clipstart, 2, attribs);           /* Z, then Y, then X, like the hardware */
    n = clip_plane(v, n, clipstart, 1, attribs);
    n = clip_plane(v, n, clipstart, 0, attribs);
    return n;
}

static int clip_coords_equal(const Vtx* a, const Vtx* b) {
    return a->pos[0] == b->pos[0] && a->pos[1] == b->pos[1] && a->pos[2] == b->pos[2] && a->pos[3] == b->pos[3];
}

/* ---------------------------------------------------------------- widescreen (render only)
 * With g_wide_side > 0 (the GPU renderer's widescreen), every polygon is also
 * clipped against a wider view: x scaled by 256 / (256 + 2 * side) before
 * clipping, so the DS's picture fills the middle 256 pixels and the sides
 * show what lies beyond its edges. These polygons only go to the renderer;
 * the normal list (the polygon count, everything the game can read, the
 * software renderer) is unchanged. A polygon drawn with a smaller viewport
 * (a 3D picture inside a menu) is copied unwidened, in the middle. */
int g_wide_side;
#define WPOLY_MAX 6144
#define WVTX_MAX (WPOLY_MAX * 6)
static HPoly wpram[WPOLY_MAX * 2];
static Vtx wvram[WVTX_MAX * 2];
static HPoly* wcur_pram = wpram; static Vtx* wcur_vram = wvram;
static u32 n_wpoly, n_wvtx;
static HPoly* wrender_list[WPOLY_MAX];
static u32 wrender_n, n_wopaque;
static int wbank, w_frame_side = -1, w_render_side;       /* the side every polygon of this frame was made with (-1: none yet, -2: mixed) */
static int poly_tag(u32 tp);

static void wide_screen_pos(Vtx* v, int side, int widen) {
    s64 w = v->pos[3];
    if (w == 0) { v->hpos[0] = v->hpos[1] = 0; return; }
    s64 W = 256 + 2 * side;
    if (widen) v->hpos[0] = (s32)((((s64)v->pos[0] + w) * W * 16) / (2 * w));
    else v->hpos[0] = (s32)((((((s64)v->pos[0] + w) * viewport[4]) << 4) / (w << 1)) + ((viewport[0] + side) << 4));
    v->hpos[1] = (s32)((((((s64)-v->pos[1] + w) * viewport[5]) << 4) / (w << 1)) + (viewport[3] << 4));
}

/* The game's own flat squares at depth 4.0 (w 16384 at every corner: the X
 * Menu, item icons, windows) belong to no object: they were hidden with an
 * object that came into the wide view just before them (box_test: the hiding
 * lasts until the next box test), so the X Menu flickered while the camera
 * turned in the fields. They are never hidden for that. */
static void newobj_keep_ui(HPoly* p, int n) {
    if (!g_newobj_hide || n < 3) return;
    for (int i = 0; i < n; i++) if (p->w[i] != 16384) return;
    p->hidden = g_gx_hide && (poly_tag(p->texparam) & g_gx_hide) != 0;
}

static void wide_submit(int nverts, int facing) {
    int side = g_wide_side;
    if (w_frame_side == -1) w_frame_side = side; else if (w_frame_side != side) w_frame_side = -2;
    if (n_wpoly >= WPOLY_MAX || n_wvtx + 10 > WVTX_MAX) return;
    int widen = viewport[0] == 0 && viewport[4] == 256;
    /* A backdrop that fills the DS's screen from edge to edge (every corner on
     * its left or right edge: a sky gradient, a fade) fills the wide picture
     * too, instead of leaving the sides bare - if it is plain colour or far
     * away (a far picture stretched a little; nearer pictures keep their shape). */
    int stretch = widen && side > 0 && nverts >= 3;
    if (stretch) {
        int left = 0, right = 0, far = 1;
        for (int i = 0; i < nverts && stretch; i++) {
            s64 x = tmp_vtx[i].pos[0], w = tmp_vtx[i].pos[3], tol = (w < 0 ? -w : w) / 256 + 1;
            if (w <= 0) stretch = 0;
            else if (x >= w - tol && x <= w + tol) right++;
            else if (x <= -w + tol && x >= -w - tol) left++;
            else stretch = 0;
            if (w > 0 && (s64)tmp_vtx[i].pos[2] * 100 < w * 98) far = 0;   /* z/w under 0.98 */
        }
        if (!left || !right || !(((tex_param >> 26) & 7) == 0 || far)) stretch = 0;
        if (!stretch) {
            /* ...or a flat picture over the whole screen (the poison bog's purple flash,
             * the black card of "Some days later...", the white of a flash): every corner
             * at or beyond the screen's corners (its left or right edge or further out,
             * and its top or bottom edge or further), all at the same depth */
            int l2 = 0, r2 = 0, ok = 1;
            s64 z0 = 0, w0 = 1;
            for (int i = 0; i < nverts && ok; i++) {
                s64 x = tmp_vtx[i].pos[0], y = tmp_vtx[i].pos[1], z = tmp_vtx[i].pos[2], w = tmp_vtx[i].pos[3], tol = w / 256 + 1;
                if (w <= 0) { ok = 0; break; }
                if (x >= w - tol) r2++; else if (x <= -w + tol) l2++; else ok = 0;
                if (y < w - tol && y > -w + tol) ok = 0;
                if (i == 0) { z0 = z; w0 = w; }
                else if (llabs(z * w0 - z0 * w) > (w * w0) / 64) ok = 0;   /* z/w the same within 1/64 */
            }
            stretch = ok && l2 && r2;
        }
    }
    /* ...or a flat panel of a veil made of several (the sepia of the memory scenes,
     * GitHub #18: four quarters, the right ones a pixel short of the edge): flat
     * (all corners at one depth, facing the camera), at least 64 pixels each way,
     * touching the screen's left or right edge, and close to the camera (w up to 2.0:
     * a veil, not a sprite standing at the edge). Its corners on an edge go out to
     * the wide picture's edge; the others stay where they are. */
    int edge_panel = 0;
    if (widen && side > 0 && !stretch && nverts >= 3) {
        int ok = 1, onedge = 0; s64 w0 = tmp_vtx[0].pos[3], z0 = tmp_vtx[0].pos[2], x0 = 1 << 30, x1 = -(1 << 30), y0 = 1 << 30, y1 = -(1 << 30);
        for (int i = 0; i < nverts && ok; i++) {
            s64 x = tmp_vtx[i].pos[0], y = tmp_vtx[i].pos[1], w = tmp_vtx[i].pos[3], tol = w / 64 + 1;
            if (w <= 0 || w0 > 8192 || llabs(w - w0) > w0 / 512 + 1 || llabs(tmp_vtx[i].pos[2] - z0) > (w0 >> 9) + 1) ok = 0;
            if (x >= w - tol || x <= -w + tol) onedge = 1;
            s64 sx = x * 128 / (w ? w : 1), sy = y * 96 / (w ? w : 1);           /* DS pixels from the middle */
            if (sx < x0) x0 = sx; if (sx > x1) x1 = sx; if (sy < y0) y0 = sy; if (sy > y1) y1 = sy;
        }
        /* ...and on the screen (a veil's piece reaches its edge, not past it): the clouds flown
         * through on the way to the Observatory are flat and close too, but run far past
         * the edges, and stretching them made streaks (v34.2) */
        edge_panel = ok && onedge && x1 - x0 >= 64 && y1 - y0 >= 64 && x0 >= -130 && x1 <= 130 && y0 >= -98 && y1 <= 98;
    }
    Vtx cv[10];
    for (int i = 0; i < nverts; i++) {
        cv[i] = tmp_vtx[i];
        if (edge_panel) {
            s64 x = cv[i].pos[0], w = cv[i].pos[3], tol = w / 64 + 1;
            if (x >= w - tol) cv[i].pos[0] = (s32)w;
            else if (x <= -w + tol) cv[i].pos[0] = (s32)-w;
            else cv[i].pos[0] = (s32)((x * 256) / (256 + 2 * side));
        }
        else if (widen && !stretch) cv[i].pos[0] = (s32)(((s64)cv[i].pos[0] * 256) / (256 + 2 * side));
    }
    int n = clip_polygon(cv, nverts, 0, 1);
    if (n == 0) return;
    HPoly* p = &wcur_pram[n_wpoly++];
    memset(p, 0, sizeof *p);
    p->attr = cur_poly_attr; p->texparam = tex_param; p->texpal = tex_pal;
    p->facing = facing;
    p->hidden = (g_gx_hide && (poly_tag(tex_param) & g_gx_hide) != 0) || g_newobj_hide;
    u32 texfmt = (tex_param >> 26) & 7, polyalpha = (cur_poly_attr >> 16) & 0x1F;
    p->translucent = (texfmt == 1 || texfmt == 6) || (polyalpha > 0 && polyalpha < 31);
    if (!p->translucent) n_wopaque++;
    s32 ytop = 1 << 20, ybot = -(1 << 20);
    u32 wsize = 0;
    for (int i = 0; i < n; i++) {
        Vtx* v = &wcur_vram[n_wvtx++];
        *v = cv[i];
        v->pos[3] &= 0x00FFFFFF;
        wide_screen_pos(v, side, widen);
        for (int k = 0; k < 3; k++) { s32 c = v->col[k] >> 12; v->fcol[k] = c ? ((c << 4) + 0xF) : 0; }
        p->v[i] = v; p->n++;
        s32 y = v->hpos[1] >> 4;
        if (y < ytop) ytop = y;
        if (y > ybot) ybot = y;
        u32 w = (u32)v->pos[3];
        if (w == 0) p->degenerate = 1;
        while (wsize < 32 && (w >> wsize)) wsize += 4;
    }
    if (ybot > 192) p->degenerate = 1;
    if (ytop < 0) ytop = 0;
    p->sortkey = ((u32)(ybot & 0xFF) << 8) | (u32)(ytop & 0xFF);
    if (p->translucent) p->sortkey |= 0x10000;
    p->wbuf = (flush_attr & 2) != 0;
    for (int i = 0; i < n; i++) {
        Vtx* v = p->v[i];
        s32 w, wsh;
        if (wsize < 16) { w = v->pos[3] << (16 - wsize); wsh = w >> (16 - wsize); }
        else { w = v->pos[3] >> (wsize - 16); wsh = w << (wsize - 16); }
        s32 z;
        if (flush_attr & 2) z = wsh;
        else if (v->pos[3]) z = (s32)(((((s64)v->pos[2] * 0x4000) / v->pos[3]) + 0x3FFF) * 0x200);
        else z = 0x7FFE00;
        if (z < 0) z = 0; else if (z > 0xFFFFFF) z = 0xFFFFFF;
        p->z[i] = z; p->w[i] = w;
    }
    newobj_keep_ui(p, n);
}

/* ---------------------------------------------------------------- polygon setup */
static void submit_polygon(void) {
    Vtx cv[10];
    Vtx* reused[2] = { 0, 0 };
    int clipstart = 0, lastpolyverts = 0;
    int nverts = (poly_mode & 1) ? 4 : 3;

    /* culling: sign of the normal against the view, normalised to 32 bits */
    Vtx *v0 = &tmp_vtx[0], *v1 = &tmp_vtx[1], *v2 = &tmp_vtx[2];
    s64 nx = (s64)(v0->pos[1] - v1->pos[1]) * (v2->pos[3] - v1->pos[3]) - (s64)(v0->pos[3] - v1->pos[3]) * (v2->pos[1] - v1->pos[1]);
    s64 ny = (s64)(v0->pos[3] - v1->pos[3]) * (v2->pos[0] - v1->pos[0]) - (s64)(v0->pos[0] - v1->pos[0]) * (v2->pos[3] - v1->pos[3]);
    s64 nz = (s64)(v0->pos[0] - v1->pos[0]) * (v2->pos[1] - v1->pos[1]) - (s64)(v0->pos[1] - v1->pos[1]) * (v2->pos[0] - v1->pos[0]);
    while ((((nx >> 31) ^ (nx >> 63)) != 0) || (((ny >> 31) ^ (ny >> 63)) != 0) || (((nz >> 31) ^ (nz >> 63)) != 0)) { nx >>= 4; ny >>= 4; nz >>= 4; }
    s64 dot = (s64)v1->pos[0] * nx + (s64)v1->pos[1] * ny + (s64)v1->pos[3] * nz;
    int facing = dot <= 0;
    /* Free camera (free_camera.c): the field was made to be seen from the
     * game's own angles, and many walls, bushes and trees are one-sided
     * polygons whose back the DS leaves out. Turned all the way round, the
     * camera looks at those backs: they are drawn too while it is on. */
    int both_sides = free_camera_both_sides_now();
    if (dot < 0) { if (!both_sides && !(cur_poly_attr & (1 << 7))) { last_strip = NULL; return; } }
    else if (dot > 0) { if (!both_sides && !(cur_poly_attr & (1 << 6))) { last_strip = NULL; return; } }
    if (g_wide_side > 0 && g_renderer3d) wide_submit(nverts, facing);
    else if (w_frame_side != -1) w_frame_side = -2;              /* widescreen switched off during the frame */

    /* strips: share two unclipped vertices with the previous polygon */
    if (poly_mode >= 2 && last_strip) {
        int id0, id1;
        if (poly_mode == 2) { if (consecutive & 1) { id0 = 2; id1 = 1; } else { id0 = 0; id1 = 2; } lastpolyverts = 3; }
        else { id0 = 3; id1 = 2; lastpolyverts = 4; }
        if (last_strip->n == (u32)lastpolyverts && !last_strip->v[id0]->clipped && !last_strip->v[id1]->clipped) {
            reused[0] = last_strip->v[id0]; reused[1] = last_strip->v[id1];
            cv[0] = *reused[0]; cv[1] = *reused[1];
            clipstart = 2;
        }
    }
    for (int i = clipstart; i < nverts; i++) cv[i] = tmp_vtx[i];
    (void)clip_coords_equal;

    nverts = clip_polygon(cv, nverts, clipstart, 1);
    if (nverts == 0) { last_strip = NULL; return; }
    /* the back sides the free camera adds don't count against the DS's limit
     * (else a busy town would run out and lose polygons it had on the DS) */
    u32 poly_max = both_sides ? POLY_CAP : POLY_MAX, vtx_max = both_sides ? VTX_CAP : VTX_MAX;
    if (n_poly >= poly_max || n_vtx + (u32)nverts > vtx_max) {
        last_strip = NULL;
        g_io[0x61] |= 0x20;                                         /* DISP3DCNT: polygon/vertex RAM overflow */
        return;
    }

    /* viewport transform (the hardware's 32-bit divider: halve when W > 0xFFFF) */
    for (int i = clipstart; i < nverts; i++) {
        Vtx* v = &cv[i];
        v->pos[3] &= 0x00FFFFFF;
        u32 px, py, w = (u32)v->pos[3];
        if (w == 0) { px = 0; py = 0; }
        else {
            px = (u32)(v->pos[0] + (s32)w);
            py = (u32)(-v->pos[1] + (s32)w);
            u32 den = w;
            if (w > 0xFFFF) { px >>= 1; py >>= 1; den >>= 1; }
            den <<= 1;
            px = ((px * viewport[4]) / den) + viewport[0];
            py = ((py * viewport[5]) / den) + viewport[3];
        }
        v->fpos[0] = (s32)(px & 0x1FF);
        v->fpos[1] = (s32)(py & 0xFF);
        if (w != 0) {
            u32 hx = (u32)(((((s64)(v->pos[0] + (s32)w) * viewport[4]) << 4) / (((s64)w) << 1)) + (viewport[0] << 4));
            u32 hy = (u32)(((((s64)(-v->pos[1] + (s32)w) * viewport[5]) << 4) / (((s64)w) << 1)) + (viewport[3] << 4));
            v->hpos[0] = (s32)(hx & 0x1FFF); v->hpos[1] = (s32)(hy & 0xFFF);
        } else { v->hpos[0] = 0; v->hpos[1] = 0; }
    }

    /* zero-dot polygons behind the DISP_1DOT_DEPTH limit are dropped */
    if (!(cur_poly_attr & (1 << 13))) {
        u32 limit = ((u32)(IO16_(0x610) & 0x7FFF) * 0x200) + 0x1FF;
        int zerodot = 1, allbehind = 1;
        for (int i = 0; i < nverts; i++) {
            if (cv[i].fpos[0] != cv[0].fpos[0] || cv[i].fpos[1] != cv[0].fpos[1]) { zerodot = 0; break; }
            if ((u32)cv[i].pos[3] <= limit) { allbehind = 0; break; }
        }
        if (zerodot && allbehind) { last_strip = NULL; return; }
    }

    HPoly* p = &cur_pram[n_poly++];
    memset(p, 0, sizeof *p);
    p->attr = cur_poly_attr; p->texparam = tex_param; p->texpal = tex_pal;
    p->facing = facing;
    p->hidden = (g_gx_hide && (poly_tag(tex_param) & g_gx_hide) != 0) || g_newobj_hide;
    u32 texfmt = (tex_param >> 26) & 7, polyalpha = (cur_poly_attr >> 16) & 0x1F;
    p->translucent = (texfmt == 1 || texfmt == 6) || (polyalpha > 0 && polyalpha < 31);
    p->shadowmask = (cur_poly_attr & 0x3F000030) == 0x00000030;
    p->shadow = (cur_poly_attr & 0x30) == 0x30 && !p->shadowmask;
    if (!p->translucent) n_opaque++;

    if (last_strip && clipstart > 0) {
        if (nverts == lastpolyverts) { p->v[0] = reused[0]; p->v[1] = reused[1]; }
        else {
            cur_vram[n_vtx] = *reused[0]; p->v[0] = &cur_vram[n_vtx];
            cur_vram[n_vtx + 1] = *reused[1]; p->v[1] = &cur_vram[n_vtx + 1];
            n_vtx += 2;
        }
        p->n += 2;
    }
    for (int i = clipstart; i < nverts; i++) {
        Vtx* v = &cur_vram[n_vtx++];
        *v = cv[i];
        p->v[i] = v;
        p->n++;
        for (int k = 0; k < 3; k++) { s32 c = v->col[k] >> 12; v->fcol[k] = c ? ((c << 4) + 0xF) : 0; }
    }

    u32 vtop = 0, vbot = 0;
    s32 ytop = 192, ybot = 0, xtop = 256, xbot = 0;
    u32 wsize = 0;
    for (int i = 0; i < nverts; i++) {
        Vtx* v = p->v[i];
        if (v->fpos[1] < ytop) { xtop = v->fpos[0]; ytop = v->fpos[1]; vtop = (u32)i; }
        if (v->fpos[1] > ybot || (v->fpos[1] == ybot && v->fpos[0] > xbot)) { xbot = v->fpos[0]; ybot = v->fpos[1]; vbot = (u32)i; }
        u32 w = (u32)v->pos[3];
        if (w == 0) p->degenerate = 1;
        while (wsize < 32 && (w >> wsize)) wsize += 4;
    }
    p->vtop = vtop; p->vbot = vbot; p->ytop = ytop; p->ybot = ybot; p->xtop = xtop; p->xbot = xbot;
    if (ybot > 192) p->degenerate = 1;
    p->sortkey = ((u32)ybot << 8) | (u32)ytop;
    if (p->translucent) p->sortkey |= 0x10000;
    p->wbuf = (flush_attr & 2) != 0;
    for (int i = 0; i < nverts; i++) {
        Vtx* v = p->v[i];
        s32 w, wsh;
        if (wsize < 16) { w = v->pos[3] << (16 - wsize); wsh = w >> (16 - wsize); }
        else { w = v->pos[3] >> (wsize - 16); wsh = w << (wsize - 16); }
        s32 z;
        if (flush_attr & 2) z = wsh;
        else if (v->pos[3]) z = (s32)(((((s64)v->pos[2] * 0x4000) / v->pos[3]) + 0x3FFF) * 0x200);
        else z = 0x7FFE00;
        if (z < 0) z = 0; else if (z > 0xFFFFFF) z = 0xFFFFFF;
        p->z[i] = z; p->w[i] = w;
    }
    newobj_keep_ui(p, nverts);
    last_strip = poly_mode >= 2 ? p : NULL;
}

static void submit_vertex(void) {
    s64 vx = cur_vtx[0], vy = cur_vtx[1], vz = cur_vtx[2], vw = 0x1000;
    Vtx* t = &tmp_vtx[vtx_in_poly];
    update_clip();
    for (int c = 0; c < 4; c++) t->pos[c] = (s32)((vx * m_clip[c] + vy * m_clip[4 + c] + vz * m_clip[8 + c] + vw * m_clip[12 + c]) >> 12);
    for (int k = 0; k < 3; k++) t->col[k] = ((s32)vtx_color[k] << 12) + 0xFFF;
    if ((tex_param >> 30) == 3) {
        t->tex[0] = (s16)(((vx * m_tex[0] + vy * m_tex[4] + vz * m_tex[8]) >> 24) + raw_tex[0]);
        t->tex[1] = (s16)(((vx * m_tex[1] + vy * m_tex[5] + vz * m_tex[9]) >> 24) + raw_tex[1]);
    } else { t->tex[0] = tex_coords[0]; t->tex[1] = tex_coords[1]; }
    t->clipped = 0;
    vtx_num++; vtx_in_poly++;
    switch (poly_mode) {
    case 0: if (vtx_in_poly == 3) { vtx_in_poly = 0; submit_polygon(); consecutive++; } break;
    case 1: if (vtx_in_poly == 4) { vtx_in_poly = 0; submit_polygon(); consecutive++; } break;
    case 2:
        if (consecutive & 1) {
            Vtx tmp = tmp_vtx[1]; tmp_vtx[1] = tmp_vtx[0]; tmp_vtx[0] = tmp;
            vtx_in_poly = 2; submit_polygon(); consecutive++;
            tmp_vtx[1] = tmp_vtx[2];
        } else if (vtx_in_poly == 3) {
            vtx_in_poly = 2; submit_polygon(); consecutive++;
            tmp_vtx[0] = tmp_vtx[1]; tmp_vtx[1] = tmp_vtx[2];
        }
        break;
    case 3:
        if (vtx_in_poly == 4) {
            Vtx tmp = tmp_vtx[3]; tmp_vtx[3] = tmp_vtx[2]; tmp_vtx[2] = tmp;
            vtx_in_poly = 2; submit_polygon(); consecutive++;
            tmp_vtx[0] = tmp_vtx[3]; tmp_vtx[1] = tmp_vtx[2];
        }
        break;
    }
}

static void calc_lighting(void) {
    if ((tex_param >> 30) == 2) {
        tex_coords[0] = (s16)(raw_tex[0] + (((s64)normal[0] * m_tex[0] + (s64)normal[1] * m_tex[4] + (s64)normal[2] * m_tex[8]) >> 21));
        tex_coords[1] = (s16)(raw_tex[1] + (((s64)normal[0] * m_tex[1] + (s64)normal[1] * m_tex[5] + (s64)normal[2] * m_tex[9]) >> 21));
    }
    s32 nt[3];
    for (int c = 0; c < 3; c++) nt[c] = (s32)((u32)(normal[0] * m_vec[c] + normal[1] * m_vec[4 + c] + normal[2] * m_vec[8 + c]) << 9) >> 21;
    u32 buf[3] = { (u32)mat_emi[0] << 14, (u32)mat_emi[1] << 14, (u32)mat_emi[2] << 14 };
    for (int i = 0; i < 4; i++) {
        if (!(cur_poly_attr & (1u << i))) continue;
        s32 dot = ((light_dir[i][0] * nt[0]) >> 9) + ((light_dir[i][1] * nt[1]) >> 9) + ((light_dir[i][2] * nt[2]) >> 9);
        s32 shine;
        if (dot > 0) {
            s32 diffdot = (s32)((u32)dot << 21) >> 21;
            for (int k = 0; k < 3; k++) buf[k] += (u32)(mat_dif[k] * light_col[i][k] * diffdot) & 0xFFFFF;
            dot += nt[2];
            dot = (s32)((u32)dot << 21) >> 21;
            dot = ((dot * dot) >> 10) & 0x3FF;
            shine = ((dot * spec_recip[i]) >> 8) - (1 << 9);
            if (shine < 0) shine = 0;
            else {
                shine = (s32)((u32)shine << 18) >> 18;
                if (shine < 0) shine = 0; else if (shine > 0x1FF) shine = 0x1FF;
            }
        } else shine = 0;
        if (use_shine) { shine >>= 2; shine = shine_table[shine]; shine <<= 1; }
        for (int k = 0; k < 3; k++) buf[k] += (u32)(((mat_spe[k] * shine) + (mat_amb[k] << 9)) * light_col[i][k]);
    }
    for (int k = 0; k < 3; k++) vtx_color[k] = (u8)((buf[k] >> 14) > 31 ? 31 : (buf[k] >> 14));
}

/* Widescreen: the game asks the DS whether a box (an object's bounds) is in
 * view before drawing it, and leaves out what isn't. Against the DS's view,
 * people, doors and monsters near the wide picture's edges vanished. With
 * g_wide_cull set (widescreen on, not in a session: there every PC must
 * decide exactly alike) the box is tested against the wide view instead. */
int g_wide_cull;
/* An object the widening brings into view for the first time: the game draws
 * it, but on that first frame some of its parts can still be where they were
 * long ago (its joints are only worked out while it is in view: a piece of
 * Coffinwell's railing flashed across the well). Its polygons (those sent
 * until the next box test) are left out of the picture for that frame; the
 * game still draws it, so the next frame has it right. "Seen" = a box of the
 * same size passed a test in the last few frames near the same place. The
 * hiding lasts until the game's next box test (the next object) or the end of the frame. */
typedef struct { s16 b[6]; s32 x, y, w; uint64_t frame; } SeenBox;
#define SEEN_MAX 1024
static SeenBox g_seen[SEEN_MAX]; static int g_seen_next;      /* a ring of recent passes */
static int seen_before(const s16* b, s32 x, s32 y, s32 w) {
    s32 tol = (w < 0 ? -w : w) / 8 + 64;
    for (int i = 0; i < SEEN_MAX; i++) {
        const SeenBox* e = &g_seen[i];
        if (!e->frame || e->frame >= g_frame || g_frame - e->frame > 8 || memcmp(e->b, b, sizeof e->b)) continue;
        if (abs(e->x - x) <= tol && abs(e->y - y) <= tol && abs(e->w - w) <= tol) return 1;
    }
    return 0;
}
static void seen_add(const s16* b, s32 x, s32 y, s32 w) {
    SeenBox* e = &g_seen[g_seen_next]; g_seen_next = (g_seen_next + 1) % SEEN_MAX;
    memcpy(e->b, b, sizeof e->b); e->x = x; e->y = y; e->w = w; e->frame = g_frame;
}
void gpu3d_debug_proj(void) {
    fprintf(stderr, "proj:"); for (int i = 0; i < 16; i++) fprintf(stderr, " %08x", (u32)m_proj[i]); fprintf(stderr, "\n");
}
unsigned g_box_tests, g_box_in, g_box_widened;   /* tests (DQIX_BOXLOG) */
static void box_test(const u32* p) {
    Vtx cube[8], face[10];
    gxstat &= ~2u;
    s16 x0 = (s16)(p[0] & 0xFFFF), y0 = (s16)(p[0] >> 16), z0 = (s16)(p[1] & 0xFFFF);
    s16 x1 = (s16)(p[1] >> 16), y1 = (s16)(p[2] & 0xFFFF), z1 = (s16)(p[2] >> 16);
    x1 = (s16)(x1 + x0); y1 = (s16)(y1 + y0); z1 = (s16)(z1 + z0);
    const s16 cx[8] = { x0, x1, x1, x0, x0, x0, x1, x1 }, cy[8] = { y0, y0, y1, y1, y1, y0, y0, y1 }, cz[8] = { z0, z0, z0, z0, z1, z1, z1, z1 };
    update_clip();
    for (int i = 0; i < 8; i++) {
        memset(&cube[i], 0, sizeof cube[i]);
        for (int c = 0; c < 4; c++)
            cube[i].pos[c] = (s32)(((s64)cx[i] * m_clip[c] + (s64)cy[i] * m_clip[4 + c] + (s64)cz[i] * m_clip[8 + c] + (s64)0x1000 * m_clip[12 + c]) >> 12);
    }
    static const int faces[6][4] = { { 0, 1, 2, 3 }, { 4, 5, 6, 7 }, { 0, 3, 4, 5 }, { 1, 2, 7, 6 }, { 0, 1, 6, 5 }, { 2, 3, 4, 7 } };
    g_box_tests++;
    g_newobj_hide = 0;                                               /* (the previous object's polygons end here) */
    const s16 bkey[6] = { x0, y0, z0, (s16)(x1 - x0), (s16)(y1 - y0), (s16)(z1 - z0) };
    s32 bx = m_clip[12], by = m_clip[13], bw = m_clip[15];
    static long long bd0 = -2, bd1; if (bd0 == -2) { const char* e = getenv("DQIX_BOXDUMP"); bd0 = -1; if (e) sscanf(e, "%lld,%lld", &bd0, &bd1); }
    int dump = bd0 >= 0 && (long long)g_frame >= bd0 && (long long)g_frame <= bd1;
    if (dump) {   /* DQIX_BOXDUMP=first,last: every box test then, with where its box is (x/w, y/w) and the result (tests) */
        double mnx = 1e9, mxx = -1e9, mny = 1e9, mxy = -1e9; int behind = 0;
        for (int i = 0; i < 8; i++) { double w = cube[i].pos[3]; if (w <= 0) { behind++; continue; }
            double x = cube[i].pos[0] / w, y = cube[i].pos[1] / w; if (x < mnx) mnx = x; if (x > mxx) mxx = x; if (y < mny) mny = y; if (y > mxy) mxy = y; }
        fprintf(stderr, "boxdump f%llu poly %u box %d,%d,%d +%d,%d,%d x %.2f..%.2f y %.2f..%.2f behind %d trans %d,%d,%d",
                (unsigned long long)g_frame, g_wide_side > 0 ? n_wpoly : n_poly, x0, y0, z0, x1 - x0, y1 - y0, z1 - z0, mnx, mxx, mny, mxy, behind,
                m_clip[12], m_clip[13], m_clip[15]);
    }
    for (int f = 0; f < 6; f++) {
        for (int k = 0; k < 4; k++) face[k] = cube[faces[f][k]];
        if (clip_polygon(face, 4, 0, 0) > 0) { gxstat |= 2; g_box_in++; seen_add(bkey, bx, by, bw); if (dump) fprintf(stderr, " -> in\n"); return; }
    }
    if (g_wide_cull > 0 && viewport[0] == 0 && viewport[4] == 256) {   /* out of the DS's view: in the wide one? */
        for (int i = 0; i < 8; i++) cube[i].pos[0] = (s32)(((s64)cube[i].pos[0] * 256) / (256 + 2 * g_wide_cull));
        for (int f = 0; f < 6; f++) {
            for (int k = 0; k < 4; k++) face[k] = cube[faces[f][k]];
            if (clip_polygon(face, 4, 0, 0) > 0) {
                gxstat |= 2; g_box_in++; g_box_widened++;
                g_newobj_hide = !seen_before(bkey, bx, by, bw);
                seen_add(bkey, bx, by, bw);
                if (dump) fprintf(stderr, " -> widened%s\n", g_newobj_hide ? " (new: hidden this frame)" : "");
                return;
            }
        }
    }
    {   /* Very large objects (the turnstile in Gortress prison): their beams reach far
         * outside the box the game tests, so in the wide picture they popped into view
         * in the middle of it. Such a box counts as in view a good way further out
         * (twice the wide view's width, twice the height): the object is then
         * already there before any of it can show. (Three widths was too far: a
         * part of the turnstile far off to the side was drawn where the game had
         * left it, so the turnstile jumped and a long thin beam crossed the floor.) */
        int big = (x1 - x0) >= 16384 || (y1 - y0) >= 16384 || (z1 - z0) >= 16384;
        static long long big_from = -2;                          /* DQIX_BIG_FROM=frame: only from then (tests: replays of older reports) */
        if (big_from == -2) { const char* e = getenv("DQIX_BIG_FROM"); big_from = e ? atoll(e) : 0; }
        if ((long long)g_frame < big_from) big = 0;
        if (big && g_wide_cull > 0 && viewport[0] == 0 && viewport[4] == 256) {
            static int div = 0; if (!div) { const char* e = getenv("DQIX_BIG_DIV"); div = e ? atoi(e) : 2; if (div < 1) div = 2; }   /* (tests) */
            for (int i = 0; i < 8; i++) { cube[i].pos[0] /= div; cube[i].pos[1] /= 2; }   /* (x was already scaled for the wide view) */
            for (int f = 0; f < 6; f++) {
                for (int k = 0; k < 4; k++) face[k] = cube[faces[f][k]];
                if (clip_polygon(face, 4, 0, 0) > 0) {
                    gxstat |= 2; g_box_in++; g_box_widened++;
                    g_newobj_hide = !seen_before(bkey, bx, by, bw);
                    seen_add(bkey, bx, by, bw);
                    if (dump) fprintf(stderr, " -> big%s\n", g_newobj_hide ? " (new: hidden this frame)" : "");
                    return;
                }
            }
        }
    }
    if (dump) fprintf(stderr, " -> out\n");
}

/* ---------------------------------------------------------------- commands */
static const uint8_t param_count[256] = {
    [0x10] = 1, [0x11] = 0, [0x12] = 1, [0x13] = 1, [0x14] = 1, [0x15] = 0, [0x16] = 16, [0x17] = 12,
    [0x18] = 16, [0x19] = 12, [0x1A] = 9, [0x1B] = 3, [0x1C] = 3,
    [0x20] = 1, [0x21] = 1, [0x22] = 1, [0x23] = 2, [0x24] = 1, [0x25] = 1, [0x26] = 1, [0x27] = 1,
    [0x28] = 1, [0x29] = 1, [0x2A] = 1, [0x2B] = 1,
    [0x30] = 1, [0x31] = 1, [0x32] = 1, [0x33] = 1, [0x34] = 32,
    [0x40] = 1, [0x41] = 0, [0x50] = 1, [0x60] = 1, [0x70] = 3, [0x71] = 2, [0x72] = 1,
};
static int cmd_valid(uint8_t c) {
    return (c >= 0x10 && c <= 0x1C) || (c >= 0x20 && c <= 0x2B) || (c >= 0x30 && c <= 0x34) ||
           c == 0x40 || c == 0x41 || c == 0x50 || c == 0x60 || (c >= 0x70 && c <= 0x72);
}

/* the matrix a load/multiply goes to: projection, texture, or position (+ vector in mode 2) */
#define ON_MATRIX(op, both_vec)                                                     \
    do {                                                                            \
        if (mtx_mode == 0) { op(m_proj, p); clip_dirty = 1; }                       \
        else if (mtx_mode == 3) op(m_tex, p);                                       \
        else { op(m_pos, p); if (mtx_mode == 2 && (both_vec)) op(m_vec, p); clip_dirty = 1; } \
    } while (0)

/* tests: DQIX_PROJTRACE=frame: each projection load in that frame, with the functions before it */
extern void trace_dump(FILE* f, int n);
static void proj_trace(uint8_t cmd, const u32* p) {
    static long long at = -2; if (at == -2) { const char* e = getenv("DQIX_PROJTRACE"); at = e ? atoll(e) : -1; }
    if (at < 0 || g_frame != (uint64_t)at) return;
    int n = param_count[cmd];
    fprintf(stderr, "projload %02x:", cmd); for (int i = 0; i < n; i++) fprintf(stderr, " %08x", p[i]); fprintf(stderr, "\n");
    trace_dump(stderr, 12);
}

/* The 3D scene's camera, for the battle overlay (mod_hud.c): the position and projection matrices most of the polygons of a frame are drawn with. */
typedef struct { s32 pos[16], proj[16]; int n; } ModCam;
static ModCam mc_cand[4], mc_pub; static int mc_ncand, mc_pub_ok; static uint64_t mc_frame, mc_pub_frame;
static void mod_cam_note(void) {                      /* a batch of vertices begins: which position / projection matrices it is drawn with (the most used pair is the scene's camera) */
    if (g_frame != mc_frame) {
        int best = -1; for (int i = 0; i < mc_ncand; i++) if (best < 0 || mc_cand[i].n > mc_cand[best].n) best = i;
        if (best >= 0) { mc_pub = mc_cand[best]; mc_pub_ok = 1; mc_pub_frame = mc_frame; }
        mc_ncand = 0; mc_frame = g_frame;
    }
    for (int i = 0; i < mc_ncand; i++) if (!memcmp(mc_cand[i].pos, m_pos, 64) && !memcmp(mc_cand[i].proj, m_proj, 64)) { mc_cand[i].n++; return; }
    if (mc_ncand < 4) { memcpy(mc_cand[mc_ncand].pos, m_pos, 64); memcpy(mc_cand[mc_ncand].proj, m_proj, 64); mc_cand[mc_ncand].n = 1; mc_ncand++; }
}
int gpu3d_camera(int32_t* pos, int32_t* proj) {       /* the last scene's matrices (0: none seen in the last frames) */
    if (!mc_pub_ok || g_frame > mc_pub_frame + 3) return 0;
    memcpy(pos, mc_pub.pos, 64); memcpy(proj, mc_pub.proj, 64); return 1;
}
static void exec(uint8_t cmd, const u32* p) {
    if (mtx_mode == 0 && cmd >= 0x16 && cmd <= 0x19) proj_trace(cmd, p);
    switch (cmd) {
    case 0x10: mtx_mode = p[0] & 3; break;
    case 0x11:                                                       /* PUSH */
        if (mtx_mode == 0) { if (sp_proj > 0) gxstat |= 1u << 15; memcpy(st_proj, m_proj, 64); sp_proj = (sp_proj + 1) & 1; }
        else if (mtx_mode == 3) { if (sp_tex > 0) gxstat |= 1u << 15; memcpy(st_tex, m_tex, 64); sp_tex = (sp_tex + 1) & 1; }
        else {
            if (sp_pos > 30) gxstat |= 1u << 15;
            memcpy(st_pos[sp_pos & 31], m_pos, 64); memcpy(st_vec[sp_pos & 31], m_vec, 64);
            sp_pos = (sp_pos + 1) & 0x3F;
        }
        break;
    case 0x12:                                                       /* POP */
        if (mtx_mode == 0) { if (sp_proj == 0) gxstat |= 1u << 15; sp_proj = (sp_proj - 1) & 1; memcpy(m_proj, st_proj, 64); clip_dirty = 1; }
        else if (mtx_mode == 3) { if (sp_tex == 0) gxstat |= 1u << 15; sp_tex = (sp_tex - 1) & 1; memcpy(m_tex, st_tex, 64); }
        else {
            s32 off = (s32)(p[0] << 26) >> 26;
            sp_pos = (sp_pos - off) & 0x3F;
            if (sp_pos > 30) gxstat |= 1u << 15;
            memcpy(m_pos, st_pos[sp_pos & 31], 64); memcpy(m_vec, st_vec[sp_pos & 31], 64);
            clip_dirty = 1;
        }
        break;
    case 0x13:                                                       /* STORE */
        if (mtx_mode == 0) memcpy(st_proj, m_proj, 64);
        else if (mtx_mode == 3) memcpy(st_tex, m_tex, 64);
        else { u32 a = p[0] & 31; if (a > 30) gxstat |= 1u << 15; memcpy(st_pos[a], m_pos, 64); memcpy(st_vec[a], m_vec, 64); }
        break;
    case 0x14:                                                       /* RESTORE */
        if (mtx_mode == 0) { memcpy(m_proj, st_proj, 64); clip_dirty = 1; }
        else if (mtx_mode == 3) memcpy(m_tex, st_tex, 64);
        else { u32 a = p[0] & 31; if (a > 30) gxstat |= 1u << 15; memcpy(m_pos, st_pos[a], 64); memcpy(m_vec, st_vec[a], 64); clip_dirty = 1; }
        break;
    case 0x15:                                                       /* IDENTITY */
        if (mtx_mode == 0) { mtx_identity(m_proj); clip_dirty = 1; }
        else if (mtx_mode == 3) mtx_identity(m_tex);
        else { mtx_identity(m_pos); if (mtx_mode == 2) mtx_identity(m_vec); clip_dirty = 1; }
        break;
    case 0x16: ON_MATRIX(mtx_load4x4, 1); break;
    case 0x17: ON_MATRIX(mtx_load4x3, 1); break;
    case 0x18: ON_MATRIX(mtx_mult4x4, 1); break;
    case 0x19: ON_MATRIX(mtx_mult4x3, 1); break;
    case 0x1A: ON_MATRIX(mtx_mult3x3, 1); break;
    case 0x1B: ON_MATRIX(mtx_scale, 0); break;                       /* scale never touches the vector matrix */
    case 0x1C: ON_MATRIX(mtx_translate, 1); break;
    case 0x20: vtx_color[0] = p[0] & 0x1F; vtx_color[1] = (p[0] >> 5) & 0x1F; vtx_color[2] = (p[0] >> 10) & 0x1F; break;
    case 0x21:
        normal[0] = (s16)((p[0] & 0x000003FF) << 6) >> 6;
        normal[1] = (s16)((p[0] & 0x000FFC00) >> 4) >> 6;
        normal[2] = (s16)((p[0] & 0x3FF00000) >> 14) >> 6;
        calc_lighting();
        break;
    case 0x22:
        raw_tex[0] = (s16)(p[0] & 0xFFFF); raw_tex[1] = (s16)(p[0] >> 16);
        if ((tex_param >> 30) == 1) {
            tex_coords[0] = (s16)((raw_tex[0] * m_tex[0] + raw_tex[1] * m_tex[4] + m_tex[8] + m_tex[12]) >> 12);
            tex_coords[1] = (s16)((raw_tex[0] * m_tex[1] + raw_tex[1] * m_tex[5] + m_tex[9] + m_tex[13]) >> 12);
        } else { tex_coords[0] = raw_tex[0]; tex_coords[1] = raw_tex[1]; }
        break;
    case 0x23: cur_vtx[0] = (s16)(p[0] & 0xFFFF); cur_vtx[1] = (s16)(p[0] >> 16); cur_vtx[2] = (s16)(p[1] & 0xFFFF); submit_vertex(); break;
    case 0x24:
        cur_vtx[0] = (s16)((p[0] & 0x000003FF) << 6); cur_vtx[1] = (s16)((p[0] & 0x000FFC00) >> 4); cur_vtx[2] = (s16)((p[0] & 0x3FF00000) >> 14);
        submit_vertex(); break;
    case 0x25: cur_vtx[0] = (s16)(p[0] & 0xFFFF); cur_vtx[1] = (s16)(p[0] >> 16); submit_vertex(); break;
    case 0x26: cur_vtx[0] = (s16)(p[0] & 0xFFFF); cur_vtx[2] = (s16)(p[0] >> 16); submit_vertex(); break;
    case 0x27: cur_vtx[1] = (s16)(p[0] & 0xFFFF); cur_vtx[2] = (s16)(p[0] >> 16); submit_vertex(); break;
    case 0x28:
        cur_vtx[0] = (s16)(cur_vtx[0] + ((s16)((p[0] & 0x000003FF) << 6) >> 6));
        cur_vtx[1] = (s16)(cur_vtx[1] + ((s16)((p[0] & 0x000FFC00) >> 4) >> 6));
        cur_vtx[2] = (s16)(cur_vtx[2] + ((s16)((p[0] & 0x3FF00000) >> 14) >> 6));
        submit_vertex(); break;
    case 0x29: poly_attr = p[0]; break;
    case 0x2A: tex_param = p[0]; if ((g_gx_tag & ~GX_TAG_EXTRA_TEX) && n_tagtex < TAGTEX_MAX) { tagtex[n_tagtex] = p[0]; tagtex_tag[n_tagtex++] = g_gx_tag & ~GX_TAG_EXTRA_TEX; } break;
    case 0x2B:
        tex_pal = p[0] & 0x1FFF;
        if (g_tex_extra_on && extra_pltt(p[0])) tex_pal |= GX_PLTT_EXTRA;
        break;
    case 0x30:
        for (int k = 0; k < 3; k++) { mat_dif[k] = (p[0] >> (5 * k)) & 0x1F; mat_amb[k] = (p[0] >> (16 + 5 * k)) & 0x1F; }
        if (p[0] & 0x8000) memcpy(vtx_color, mat_dif, 3);
        break;
    case 0x31:
        for (int k = 0; k < 3; k++) { mat_spe[k] = (p[0] >> (5 * k)) & 0x1F; mat_emi[k] = (p[0] >> (16 + 5 * k)) & 0x1F; }
        use_shine = (p[0] & 0x8000) != 0;
        break;
    case 0x32: {
        u32 l = p[0] >> 30;
        s16 d[3] = { (s16)((p[0] & 0x000003FF) << 6) >> 6, (s16)((p[0] & 0x000FFC00) >> 4) >> 6, (s16)((p[0] & 0x3FF00000) >> 14) >> 6 };
        for (int c = 0; c < 3; c++)
            light_dir[l][c] = (s16)((s32)((u32)(-((d[0] * m_vec[c] + d[1] * m_vec[4 + c] + d[2] * m_vec[8 + c]) >> 12)) << 21) >> 21);
        s32 den = -((s32)((u32)(d[0] * m_vec[2] + d[1] * m_vec[6] + d[2] * m_vec[10]) << 9) >> 21) + (1 << 9);
        spec_recip[l] = den == 0 ? 0 : (1 << 18) / den;
        break;
    }
    case 0x33: { u32 l = p[0] >> 30; for (int k = 0; k < 3; k++) light_col[l][k] = (p[0] >> (5 * k)) & 0x1F; break; }
    case 0x34: for (int i = 0; i < 128; i++) shine_table[i] = (u8)(p[i >> 2] >> (8 * (i & 3))); break;
    case 0x40:
        poly_mode = p[0] & 3; vtx_num = 0; vtx_in_poly = 0; consecutive = 0; last_strip = NULL;
        mod_cam_note();
        cur_poly_attr = poly_attr;
        break;
    case 0x41: break;
    case 0x50: flush_request = 1; flush_attr = p[0] & 3; break;
    case 0x60:
        viewport[0] = p[0] & 0xFF;
        viewport[1] = (191 - ((p[0] >> 8) & 0xFF)) & 0xFF;
        viewport[2] = (p[0] >> 16) & 0xFF;
        viewport[3] = (191 - (p[0] >> 24)) & 0xFF;
        viewport[4] = (viewport[2] - viewport[0] + 1) & 0x1FF;
        viewport[5] = (viewport[1] - viewport[3] + 1) & 0xFF;
        break;
    case 0x70: box_test(p); break;
    case 0x71: {
        cur_vtx[0] = (s16)(p[0] & 0xFFFF); cur_vtx[1] = (s16)(p[0] >> 16); cur_vtx[2] = (s16)(p[1] & 0xFFFF);
        s64 vx = cur_vtx[0], vy = cur_vtx[1], vz = cur_vtx[2];
        update_clip();
        for (int c = 0; c < 4; c++) postest[c] = (s32)((vx * m_clip[c] + vy * m_clip[4 + c] + vz * m_clip[8 + c] + (s64)0x1000 * m_clip[12 + c]) >> 12);
        break;
    }
    case 0x72: {
        s16 n[3] = { (s16)((p[0] & 0x000003FF) << 6) >> 6, (s16)((p[0] & 0x000FFC00) >> 4) >> 6, (s16)((p[0] & 0x3FF00000) >> 14) >> 6 };
        for (int c = 0; c < 3; c++) {
            vectest[c] = (s16)((n[0] * m_vec[c] + n[1] * m_vec[4 + c] + n[2] * m_vec[8 + c]) >> 9);
            if (vectest[c] & 0x1000) vectest[c] = (s16)(vectest[c] | 0xF000);
        }
        break;
    }
    default: break;
    }
}

/* Packed FIFO (GXFIFO): a command word holds up to 4 commands, then their
 * parameters follow. Commands run as soon as their parameters are complete. */
static uint8_t fifo_cmds[4];
static int fifo_ncmd, fifo_idx;
static u32 fifo_params[32];
static int fifo_np;

static void fifo_run_zero_param(void) {
    while (fifo_idx < fifo_ncmd) {
        uint8_t c = fifo_cmds[fifo_idx];
        if (!cmd_valid(c)) { fifo_idx++; continue; }
        if (param_count[c] != 0) return;
        exec(c, fifo_params);
        fifo_idx++;
    }
}

static void fifo_write(u32 v) {
    if (fifo_idx >= fifo_ncmd) {
        fifo_ncmd = 0; fifo_idx = 0; fifo_np = 0;
        for (int i = 0; i < 4; i++) fifo_cmds[fifo_ncmd++] = (uint8_t)(v >> (8 * i));
        while (fifo_ncmd > 0 && fifo_cmds[fifo_ncmd - 1] == 0) fifo_ncmd--;
        fifo_run_zero_param();
        return;
    }
    uint8_t c = fifo_cmds[fifo_idx];
    fifo_params[fifo_np++] = v;
    if (fifo_np >= param_count[c]) {
        exec(c, fifo_params);
        fifo_np = 0;
        fifo_idx++;
        fifo_run_zero_param();
    }
}

/* Direct command ports (0x04000440-0x040005FF) */
static uint8_t port_cmd;
static u32 port_params[32];
static int port_np;

static void port_write(uint8_t cmd, u32 v) {
    if (!cmd_valid(cmd)) return;
    if (param_count[cmd] == 0) { exec(cmd, port_params); return; }
    if (port_cmd != cmd) { port_cmd = cmd; port_np = 0; }
    port_params[port_np++] = v;
    if (port_np >= param_count[cmd]) { exec(cmd, port_params); port_np = 0; port_cmd = 0; }
}

void gpu3d_init(void);
/* The GXFIFO interrupt is level-triggered: with our always-empty FIFO it is
 * asserted whenever an interrupt condition (less than half full / empty) is selected. */
int gx_irq_line(void) { u32 m = gxstat >> 30; return m == 1 || m == 2; }

void gx_write(u32 off, u32 v) {
    static int inited;
    if (!inited) { inited = 1; gpu3d_init(); }
    if (off >= 0x400 && off < 0x440) { fifo_write(v); return; }
    if (off >= 0x440 && off < 0x600) { port_write((uint8_t)(0x10 + (off - 0x440) / 4), v); return; }
    if (off == 0x600) {
        if (v & 0x8000) { gxstat &= ~0x8000u; sp_proj = 0; sp_tex = 0; }
        gxstat = (gxstat & 0x3FFFFFFFu) | (v & 0xC0000000u);
        if (gx_irq_line()) irq_raise(&g_c9, IRQ_GXFIFO);
    }
}

u32 gx_read(u32 off) {
    off &= ~3u;
    if (off == 0x600) {
        u32 v = gxstat & 0xC0008002u;
        v |= (u32)(sp_pos & 31) << 8;
        v |= (u32)(sp_proj & 1) << 13;
        v |= 1u << 25 | 1u << 26;                                    /* FIFO less than half full, empty */
        return v;
    }
    if (off == 0x604) return (n_poly > POLY_MAX ? POLY_MAX : n_poly) | ((n_vtx > VTX_MAX ? VTX_MAX : n_vtx) << 16);   /* (the free camera's extra sides beyond the DS's RAM) */
    if (off >= 0x620 && off < 0x630) return (u32)postest[(off - 0x620) / 4];
    if (off == 0x630) return (u32)(u16)vectest[0] | ((u32)(u16)vectest[1] << 16);
    if (off == 0x634) return (u32)(u16)vectest[2];
    if (off >= 0x640 && off < 0x680) { update_clip(); return (u32)m_clip[(off - 0x640) / 4]; }
    if (off >= 0x680 && off < 0x6A4) { int i = (off - 0x680) / 4; return (u32)m_vec[(i / 3) * 4 + i % 3]; }
    u32 v; memcpy(&v, &g_io[off], 4); return v;
}

/* ================================================================ rasterizer */
/* Interpolation along an edge (dir 1, 9-bit factor) or a span (dir 0, 8-bit):
 * a perspective-correct factor between 0 and 1, then a linear blend of the
 * attribute with it. Equal, round W values interpolate exactly linearly. */
typedef struct {
    s32 x0, x1, xdiff, x;
    int shift, linear, wbuffer, dir;
    s32 xrecip_z, w0n, w0d, w1d;
    u32 yfactor;
} Interp;

static void interp_setup(Interp* it, int dir, s32 x0, s32 x1, s32 w0, s32 w1, int wbuffer) {
    it->dir = dir;
    it->x0 = x0; it->x1 = x1; it->xdiff = x1 - x0; it->wbuffer = wbuffer; it->x = 0; it->yfactor = 0;
    it->xrecip_z = it->xdiff != 0 ? (1 << 22) / it->xdiff : 0;
    u32 mask = dir ? 0x7E : 0x7F;
    it->linear = (w0 == w1) && !((u32)w0 & mask) && !((u32)w1 & mask);
    if (dir) { it->w0n = w0 >> 1; it->w0d = (w0 + ((w0 & ~w1) & 1)) >> 1; it->w1d = w1 >> 1; it->shift = 9; }
    else { it->w0n = w0; it->w0d = w0; it->w1d = w1; it->shift = 8; }
}
static inline void interp_setx(Interp* it, s32 x) {
    x -= it->x0;
    it->x = x;
    if (it->xdiff != 0 && (!it->linear || it->wbuffer)) {
        u32 num = ((u32)x * (u32)it->w0n) << it->shift;
        u32 den = (u32)x * (u32)it->w0d + (u32)(it->xdiff - x) * (u32)it->w1d;
        it->yfactor = den == 0 ? 0 : num / den;
    }
}
static inline s32 interp_value(const Interp* it, s32 y0, s32 y1) {
    if (it->xdiff == 0 || y0 == y1) return y0;
    if (!it->linear) {
        if (y0 < y1) return y0 + (s32)(((u32)(y1 - y0) * it->yfactor) >> it->shift);
        return y1 + (s32)(((u32)(y0 - y1) * ((1u << it->shift) - it->yfactor)) >> it->shift);
    }
    if (y0 < y1) return y0 + (s32)((s64)(y1 - y0) * it->x / it->xdiff);
    return y1 + (s32)((s64)(y0 - y1) * (it->xdiff - it->x) / it->xdiff);
}
static inline s32 interp_z(const Interp* it, s32 z0, s32 z1) {
    if (it->xdiff == 0 || z0 == z1) return z0;
    if (it->wbuffer) {
        if (z0 < z1) return z0 + (s32)(((s64)(z1 - z0) * it->yfactor) >> it->shift);
        return z1 + (s32)(((s64)(z0 - z1) * ((1 << it->shift) - (s64)it->yfactor)) >> it->shift);
    }
    s32 base, disp, factor;
    if (z0 < z1) { base = z0; disp = z1 - z0; factor = it->x; }
    else { base = z1; disp = z0 - z1; factor = it->xdiff - it->x; }
    if (it->dir) {
        int sh = 0;
        while (disp > 0x3FF) { disp >>= 1; sh++; }
        return base + (s32)((((s64)disp * factor * it->xrecip_z) >> 22) << sh);
    }
    disp >>= 9;
    return base + (s32)(((s64)disp * factor * it->xrecip_z) >> 13);
}

/* One polygon edge, stepped one scanline at a time (18-bit fractional X). */
typedef struct {
    s32 increment; int negative, xmajor;
    Interp interp;
    s32 x0, xmin, xmax, xlen, ylen, dx, y, xcov_incr;
    int side;                                       /* 0 left, 1 right */
} Slope;

static inline s32 slope_xval(const Slope* s) {
    s32 r = s->negative ? s->x0 - (s->dx >> 18) : s->x0 + (s->dx >> 18);
    if (r < s->xmin) r = s->xmin; else if (r > s->xmax) r = s->xmax;
    return r;
}
static s32 slope_setup_dummy(Slope* s, int side, s32 x0, int wbuffer) {
    memset(s, 0, sizeof *s);
    s->side = side; s->x0 = x0; s->xmin = x0; s->xmax = x0;
    interp_setup(&s->interp, 1, 0, 0, 0, 0, wbuffer);
    interp_setx(&s->interp, 0);
    return x0;
}
static s32 slope_setup(Slope* s, int side, s32 x0, s32 x1, s32 y0, s32 y1, s32 w0, s32 w1, s32 y, int wbuffer) {
    s->side = side; s->x0 = x0; s->y = y;
    if (x1 > x0) { s->xmin = x0; s->xmax = x1 - 1; s->negative = 0; }
    else if (x1 < x0) { s->xmin = x1; s->xmax = x0 - 1; s->negative = 1; }
    else { s->xmin = x0; s->xmax = x0; s->negative = 0; }
    s->xlen = s->xmax + 1 - s->xmin;
    s->ylen = y1 - y0;
    if (s->ylen == 0) s->increment = 0;
    else if (s->ylen == s->xlen && s->xlen != 1) s->increment = 0x40000;
    else {
        s32 yrecip = (1 << 18) / s->ylen;
        s->increment = (x1 - x0) * yrecip;
        if (s->increment < 0) s->increment = -s->increment;
    }
    s->xmajor = s->increment > 0x40000;
    if (side) {
        if (s->xmajor) s->dx = s->negative ? (0x20000 + 0x40000) : (s->increment - 0x20000);
        else if (s->increment != 0) s->dx = s->negative ? 0x40000 : 0;
        else s->dx = 0;
    } else {
        if (s->xmajor) s->dx = s->negative ? ((s->increment - 0x20000) + 0x40000) : 0x20000;
        else if (s->increment != 0) s->dx = s->negative ? 0x40000 : 0;
        else s->dx = 0;
    }
    s->dx += (y - y0) * s->increment;
    s32 x = slope_xval(s);
    int interpoffset = (s->increment >= 0x40000) && (side ^ s->negative);
    interp_setup(&s->interp, 1, y0 - interpoffset, y1 - interpoffset, w0, w1, wbuffer);
    interp_setx(&s->interp, y);
    if (s->xmajor) s->xcov_incr = (s->ylen << 10) / s->xlen;
    return x;
}
static inline s32 slope_step(Slope* s) {
    s->dx += s->increment;
    s->y++;
    s32 x = slope_xval(s);
    interp_setx(&s->interp, s->y);
    return x;
}
/* edge span length and anti-aliasing coverage for the current scanline */
static void slope_edge_params(const Slope* s, int swapped, s32* length, s32* coverage) {
    if (s->xmajor) {
        if (!swapped || s->side) {
            if (s->side ^ s->negative) *length = (s->dx >> 18) - ((s->dx - s->increment) >> 18);
            else *length = ((s->dx + s->increment) >> 18) - (s->dx >> 18);
        }
        s32 startx = s->dx >> 18;
        if (s->negative) startx = s->xlen - startx;
        if (s->side) startx = startx - *length + 1;
        s32 startcov = (s32)((((s64)(startx << 10) + 0x1FF) * s->ylen) / s->xlen);
        *coverage = (s32)((1u << 31) | ((u32)(startcov & 0x3FF) << 12) | (u32)(s->xcov_incr & 0x3FF));
        if (swapped) *length = 1;
    } else {
        *length = 1;
        if (s->increment == 0) *coverage = swapped ? 0 : 31;
        else {
            s32 cov = ((s->dx >> 9) + (s->increment >> 10)) >> 4;
            if ((cov >> 5) != (s->dx >> 18)) cov = 31;
            cov &= 0x1F;
            if (swapped) { if (s->side ^ s->negative) cov = 0x1F - cov; }
            else { if (!(s->side ^ s->negative)) cov = 0x1F - cov; }
            *coverage = cov;
        }
    }
}

/* ---------------------------------------------------------------- buffers
 * 258x194 with a 1-pixel border (simplifies edge marking); each buffer is
 * doubled to keep the two topmost pixels (anti-aliasing, shadows).
 * attr: bit0-3 edge flags (left/right/top/bottom), bit4 back-facing,
 * bit8-12 AA coverage, bit15 fog, bit16-21 translucent polygon ID,
 * bit22 translucent, bit24-29 opaque polygon ID. Colours are 6-bit, alpha 5-bit. */
#define SW 258
#define SH 194
#define BUFSZ (SW * SH)
#define FIRSTPX (SW + 1)
static u32 cbuf[BUFSZ * 2], zbuf[BUFSZ * 2], abuf[BUFSZ * 2];
static u8 stencil[256 * 2];
static int prev_shadowmask;

typedef struct {
    HPoly* p;
    Slope sl, sr;
    s32 xl, xr;
    u32 curvl, curvr, nextvl, nextvr;
} RPoly;
static RPoly rpolys[POLY_CAP];

/* ---------------------------------------------------------------- textures */
static inline u8 tex8(u32 a) { uint8_t* p = g_tex_slot[(a >> 17) & 3]; return p ? p[a & 0x1FFFF] : 0; }
static inline u16 tex16(u32 a) { return (u16)(tex8(a) | (tex8(a + 1) << 8)); }
static inline u16 pal16(u32 a) {
    u32 slot = a >> 14;
    uint8_t* p = slot < 6 ? g_texpal_slot[slot] : NULL;
    if (!p) return 0;
    u16 v; memcpy(&v, p + (a & 0x3FFE), 2); return v;
}

/* the extra texture memory (GX_PLTT_EXTRA) */
static inline u8 xtex8(u32 a) { return g_tex_extra[a & 0x7FFFF]; }
static inline u16 xpal16(u32 a) { if (a >= sizeof g_pltt_extra) return 0; u16 v; memcpy(&v, g_pltt_extra + (a & ~1u), 2); return v; }
#define tex8(a)  (ex ? xtex8(a) : tex8(a))
#define tex16(a) (ex ? (u16)(xtex8(a) | (xtex8((a) + 1) << 8)) : tex16(a))
#define pal16(a) (ex ? xpal16(a) : pal16(a))
static void texture_lookup(u32 texparam, u32 texpal, s32 s, s32 t, u16* color, u8* alpha) {
    const int ex = (texpal & GX_PLTT_EXTRA) != 0;
    texpal &= 0x1FFF;
    u32 vramaddr = (texparam & 0xFFFF) << 3;
    s32 width = 8 << ((texparam >> 20) & 7), height = 8 << ((texparam >> 23) & 7);
    s >>= 4; t >>= 4;
    if (texparam & (1 << 16)) {
        if (texparam & (1 << 18)) s = (s & width) ? (width - 1) - (s & (width - 1)) : (s & (width - 1));
        else s &= width - 1;
    } else { if (s < 0) s = 0; else if (s >= width) s = width - 1; }
    if (texparam & (1 << 17)) {
        if (texparam & (1 << 19)) t = (t & height) ? (height - 1) - (t & (height - 1)) : (t & (height - 1));
        else t &= height - 1;
    } else { if (t < 0) t = 0; else if (t >= height) t = height - 1; }
    u8 alpha0 = (texparam & (1 << 29)) ? 0 : 31;
    switch ((texparam >> 26) & 7) {
    case 1: {                                                       /* A3I5 */
        u8 px = tex8(vramaddr + (u32)(t * width + s));
        *color = pal16((texpal << 4) + ((px & 0x1F) << 1));
        *alpha = (u8)(((px >> 3) & 0x1C) + (px >> 6));
        break;
    }
    case 2: {                                                       /* 4 colours */
        u8 px = tex8(vramaddr + ((u32)(t * width + s) >> 2));
        px = (px >> ((s & 3) << 1)) & 3;
        *color = pal16((texpal << 3) + (px << 1));
        *alpha = px == 0 ? alpha0 : 31;
        break;
    }
    case 3: {                                                       /* 16 colours */
        u8 px = tex8(vramaddr + ((u32)(t * width + s) >> 1));
        px = (s & 1) ? px >> 4 : px & 0xF;
        *color = pal16((texpal << 4) + (px << 1));
        *alpha = px == 0 ? alpha0 : 31;
        break;
    }
    case 4: {                                                       /* 256 colours */
        u8 px = tex8(vramaddr + (u32)(t * width + s));
        *color = pal16((texpal << 4) + (px << 1));
        *alpha = px == 0 ? alpha0 : 31;
        break;
    }
    case 5: {                                                       /* 4x4 compressed */
        vramaddr += (u32)((t & 0x3FC) * (width >> 2)) + (u32)(s & 0x3FC);
        vramaddr += (u32)(t & 3);
        vramaddr &= 0x7FFFF;
        u32 slot1 = 0x20000 + ((vramaddr & 0x1FFFC) >> 1);
        if (vramaddr >= 0x40000) slot1 += 0x10000;
        u8 val;
        if (vramaddr >= 0x20000 && vramaddr < 0x40000) val = 0;
        else val = (u8)(tex8(vramaddr) >> (2 * (s & 3)));
        u16 palinfo = tex16(slot1);
        u32 po = (u32)(palinfo & 0x3FFF) << 2, pb = texpal << 4;
        u32 mode = palinfo >> 14;
        u16 c0 = pal16(pb + po), c1 = pal16(pb + po + 2);
        *alpha = 31;
        switch (val & 3) {
        case 0: *color = c0; break;
        case 1: *color = c1; break;
        case 2:
            if (mode == 1) *color = (u16)((((c0 & 0x1F) + (c1 & 0x1F)) >> 1) | ((((c0 & 0x3E0) + (c1 & 0x3E0)) >> 1) & 0x3E0) | ((((c0 & 0x7C00) + (c1 & 0x7C00)) >> 1) & 0x7C00));
            else if (mode == 3) *color = (u16)((((c0 & 0x1F) * 5 + (c1 & 0x1F) * 3) >> 3) | ((((c0 & 0x3E0) * 5 + (c1 & 0x3E0) * 3) >> 3) & 0x3E0) | ((((c0 & 0x7C00) * 5 + (c1 & 0x7C00) * 3) >> 3) & 0x7C00));
            else *color = pal16(pb + po + 4);
            break;
        case 3:
            if (mode == 2) *color = pal16(pb + po + 6);
            else if (mode == 3) *color = (u16)((((c0 & 0x1F) * 3 + (c1 & 0x1F) * 5) >> 3) | ((((c0 & 0x3E0) * 3 + (c1 & 0x3E0) * 5) >> 3) & 0x3E0) | ((((c0 & 0x7C00) * 3 + (c1 & 0x7C00) * 5) >> 3) & 0x7C00));
            else { *color = 0; *alpha = 0; }
            break;
        }
        break;
    }
    case 6: {                                                       /* A5I3 */
        u8 px = tex8(vramaddr + (u32)(t * width + s));
        *color = pal16((texpal << 4) + ((px & 7) << 1));
        *alpha = px >> 3;
        break;
    }
    case 7: {                                                       /* direct colour */
        *color = tex16(vramaddr + ((u32)(t * width + s) << 1));
        *alpha = (*color & 0x8000) ? 31 : 0;
        break;
    }
    default: *color = 0; *alpha = 0; break;
    }
}
#undef tex8
#undef tex16
#undef pal16

/* ---------------------------------------------------------------- pixels */
static inline int depth_test(int mode, s32 dstz, s32 z, u32 dstattr) {
    switch (mode) {
    case 0: return z < dstz;                                        /* less */
    case 1: if ((dstattr & 0x00400010) == 0x00000010) return z <= dstz; return z < dstz;   /* front over opaque back-facing */
    case 2: return (u32)((dstz - z) + 0x200) <= 0x400;              /* equal (Z) */
    default: return (u32)((dstz - z) + 0xFF) <= 0x1FE;              /* equal (W) */
    }
}

static inline u32 alpha_blend(u32 src, u32 dst, u32 alpha) {
    u32 dsta = dst >> 24;
    if (dsta == 0) return src;
    u32 r = src & 0x3F, g = (src >> 8) & 0x3F, b = (src >> 16) & 0x3F;
    if (r_disp & (1 << 3)) {
        alpha++;
        r = (r * alpha + (dst & 0x3F) * (32 - alpha)) >> 5;
        g = (g * alpha + ((dst >> 8) & 0x3F) * (32 - alpha)) >> 5;
        b = (b * alpha + ((dst >> 16) & 0x3F) * (32 - alpha)) >> 5;
        alpha--;
    }
    if (alpha > dsta) dsta = alpha;
    return r | (g << 8) | (b << 16) | (dsta << 24);
}

static inline u32 expand5(u32 c, u32* r, u32* g, u32* b) {        /* 15-bit -> 6-bit channels (+1 if non-zero) */
    *r = (c << 1) & 0x3E; if (*r) (*r)++;
    *g = (c >> 4) & 0x3E; if (*g) (*g)++;
    *b = (c >> 9) & 0x3E; if (*b) (*b)++;
    return 0;
}

static u32 render_pixel(const HPoly* p, u8 vr, u8 vg, u8 vb, s16 s, s16 t) {
    u32 r, g, b, a;
    u32 blendmode = (p->attr >> 4) & 3, polyalpha = (p->attr >> 16) & 0x1F;
    int wire = polyalpha == 0;
    if (blendmode == 2) {
        if (r_disp & (1 << 1)) { vg = vr; vb = vr; }                /* highlight */
        else { u32 tr, tg, tb; expand5(r_toon[vr >> 1], &tr, &tg, &tb); vr = (u8)tr; vg = (u8)tg; vb = (u8)tb; }   /* toon */
    }
    if ((r_disp & 1) && ((p->texparam >> 26) & 7) != 0) {
        u16 tc; u8 ta;
        texture_lookup(p->texparam, p->texpal, s, t, &tc, &ta);
        u32 tr, tg, tb; expand5(tc, &tr, &tg, &tb);
        if (blendmode & 1) {                                        /* decal */
            if (ta == 0) { r = vr; g = vg; b = vb; }
            else if (ta == 31) { r = tr; g = tg; b = tb; }
            else { r = (tr * ta + vr * (31u - ta)) >> 5; g = (tg * ta + vg * (31u - ta)) >> 5; b = (tb * ta + vb * (31u - ta)) >> 5; }
            a = polyalpha;
        } else {                                                    /* modulate */
            r = ((tr + 1) * (vr + 1u) - 1) >> 6;
            g = ((tg + 1) * (vg + 1u) - 1) >> 6;
            b = ((tb + 1) * (vb + 1u) - 1) >> 6;
            a = ((ta + 1u) * (polyalpha + 1) - 1) >> 5;
        }
    } else { r = vr; g = vg; b = vb; a = polyalpha; }
    if (blendmode == 2 && (r_disp & (1 << 1))) {
        u32 hr, hg, hb; expand5(r_toon[vr >> 1], &hr, &hg, &hb);
        r += hr; g += hg; b += hb;
        if (r > 63) r = 63; if (g > 63) g = 63; if (b > 63) b = 63;
    }
    if (wire) a = 31;
    return (r & 0xFF) | ((g & 0xFF) << 8) | ((b & 0xFF) << 16) | (a << 24);
}

static void plot_translucent(u32 pa, u32 color, u32 z, u32 polyattr, int shadow) {
    u32 dstattr = abuf[pa];
    u32 attr = (polyattr & 0xE0F0) | ((polyattr >> 8) & 0xFF0000) | (1u << 22) | (dstattr & 0xFF001F0F);
    if (shadow) {
        if (dstattr & (1u << 22)) { if ((dstattr & 0x007F0000) == (attr & 0x007F0000)) return; }
        else if ((dstattr & 0x3F000000) == (polyattr & 0x3F000000)) return;
    } else if ((dstattr & 0x007F0000) == (attr & 0x007F0000)) return;
    if (!(dstattr & (1u << 15))) attr &= ~(1u << 15);
    color = alpha_blend(color, cbuf[pa], color >> 24);
    if (z != 0xFFFFFFFFu) zbuf[pa] = z;
    cbuf[pa] = color;
    abuf[pa] = attr;
}

/* ---------------------------------------------------------------- polygon edges */
static void setup_left_edge(RPoly* rp, s32 y) {
    HPoly* p = rp->p;
    while (y >= p->v[rp->nextvl]->fpos[1] && rp->curvl != p->vbot) {
        rp->curvl = rp->nextvl;
        if (p->facing) { rp->nextvl = rp->curvl + 1; if (rp->nextvl >= p->n) rp->nextvl = 0; }
        else { rp->nextvl = rp->curvl - 1; if ((s32)rp->nextvl < 0) rp->nextvl = p->n - 1; }
    }
    rp->xl = slope_setup(&rp->sl, 0, p->v[rp->curvl]->fpos[0], p->v[rp->nextvl]->fpos[0], p->v[rp->curvl]->fpos[1], p->v[rp->nextvl]->fpos[1],
                         p->w[rp->curvl], p->w[rp->nextvl], y, p->wbuf);
}
static void setup_right_edge(RPoly* rp, s32 y) {
    HPoly* p = rp->p;
    while (y >= p->v[rp->nextvr]->fpos[1] && rp->curvr != p->vbot) {
        rp->curvr = rp->nextvr;
        if (p->facing) { rp->nextvr = rp->curvr - 1; if ((s32)rp->nextvr < 0) rp->nextvr = p->n - 1; }
        else { rp->nextvr = rp->curvr + 1; if (rp->nextvr >= p->n) rp->nextvr = 0; }
    }
    rp->xr = slope_setup(&rp->sr, 1, p->v[rp->curvr]->fpos[0], p->v[rp->nextvr]->fpos[0], p->v[rp->curvr]->fpos[1], p->v[rp->nextvr]->fpos[1],
                         p->w[rp->curvr], p->w[rp->nextvr], y, p->wbuf);
}
static void setup_polygon(RPoly* rp, HPoly* p) {
    u32 n = p->n, vtop = p->vtop, vbot = p->vbot;
    rp->p = p;
    rp->curvl = vtop; rp->curvr = vtop;
    if (p->facing) {
        rp->nextvl = rp->curvl + 1; if (rp->nextvl >= n) rp->nextvl = 0;
        rp->nextvr = rp->curvr - 1; if ((s32)rp->nextvr < 0) rp->nextvr = n - 1;
    } else {
        rp->nextvl = rp->curvl - 1; if ((s32)rp->nextvl < 0) rp->nextvl = n - 1;
        rp->nextvr = rp->curvr + 1; if (rp->nextvr >= n) rp->nextvr = 0;
    }
    if (p->ybot == p->ytop) {
        vtop = 0; vbot = 0;
        u32 i = 1;
        if (p->v[i]->fpos[0] < p->v[vtop]->fpos[0]) vtop = i;
        if (p->v[i]->fpos[0] > p->v[vbot]->fpos[0]) vbot = i;
        i = n - 1;
        if (p->v[i]->fpos[0] < p->v[vtop]->fpos[0]) vtop = i;
        if (p->v[i]->fpos[0] > p->v[vbot]->fpos[0]) vbot = i;
        rp->curvl = vtop; rp->nextvl = vtop; rp->curvr = vbot; rp->nextvr = vbot;
        rp->xl = slope_setup_dummy(&rp->sl, 0, p->v[rp->curvl]->fpos[0], p->wbuf);
        rp->xr = slope_setup_dummy(&rp->sr, 1, p->v[rp->curvr]->fpos[0], p->wbuf);
    } else {
        setup_left_edge(rp, p->ytop);
        setup_right_edge(rp, p->ytop);
    }
}

/* Common per-scanline setup: span ends, swapped edges, fill rules. */
typedef struct {
    s32 xstart, xend, wl, wr, zl, zr;
    int l_fill, r_fill;
    s32 l_len, r_len, l_cov, r_cov;
    Interp *istart, *iend;
    Vtx *vlcur, *vlnext, *vrcur, *vrnext;
    int yedge;
} Span;

static void span_setup(RPoly* rp, s32 y, Span* sp, int wire, u32 polyalpha) {
    HPoly* p = rp->p;
    if (p->ytop != p->ybot) {
        if (y >= p->v[rp->nextvl]->fpos[1] && rp->curvl != p->vbot) setup_left_edge(rp, y);
        if (y >= p->v[rp->nextvr]->fpos[1] && rp->curvr != p->vbot) setup_right_edge(rp, y);
    }
    sp->xstart = rp->xl; sp->xend = rp->xr;
    sp->wl = interp_value(&rp->sl.interp, p->w[rp->curvl], p->w[rp->nextvl]);
    sp->wr = interp_value(&rp->sr.interp, p->w[rp->curvr], p->w[rp->nextvr]);
    sp->zl = interp_z(&rp->sl.interp, p->z[rp->curvl], p->z[rp->nextvl]);
    sp->zr = interp_z(&rp->sr.interp, p->z[rp->curvr], p->z[rp->nextvr]);
    /* right vertical edges are pushed 1px left (unless the span is a single pixel at x 0) */
    if (rp->sr.increment == 0 && (rp->sl.increment != 0 || sp->xstart != sp->xend) && sp->xend != 0) sp->xend--;
    int always = (r_disp & ((1 << 4) | (1 << 5))) || (polyalpha < 31 && (r_disp & (1 << 3))) || wire;
    if (sp->xstart > sp->xend) {                                    /* swapped: draw from the right edge */
        sp->vlcur = p->v[rp->curvr]; sp->vlnext = p->v[rp->nextvr];
        sp->vrcur = p->v[rp->curvl]; sp->vrnext = p->v[rp->nextvl];
        sp->istart = &rp->sr.interp; sp->iend = &rp->sl.interp;
        slope_edge_params(&rp->sr, 1, &sp->l_len, &sp->l_cov);
        slope_edge_params(&rp->sl, 1, &sp->r_len, &sp->r_cov);
        s32 t;
        t = sp->xstart; sp->xstart = sp->xend; sp->xend = t;
        t = sp->wl; sp->wl = sp->wr; sp->wr = t;
        t = sp->zl; sp->zl = sp->zr; sp->zr = t;
        if (always) { sp->l_fill = 1; sp->r_fill = 1; }
        else {
            sp->l_fill = (rp->sr.negative || !rp->sr.xmajor)
                || (y == p->ybot - 1 && rp->sr.xmajor && sp->vlnext->fpos[0] != sp->vrnext->fpos[0]);
            sp->r_fill = (!rp->sl.negative && rp->sl.xmajor)
                || (!(rp->sl.negative && rp->sl.xmajor) && rp->sr.increment == 0)
                || (y == p->ybot - 1 && rp->sl.xmajor && sp->vlnext->fpos[0] != sp->vrnext->fpos[0]);
        }
    } else {
        sp->vlcur = p->v[rp->curvl]; sp->vlnext = p->v[rp->nextvl];
        sp->vrcur = p->v[rp->curvr]; sp->vrnext = p->v[rp->nextvr];
        sp->istart = &rp->sl.interp; sp->iend = &rp->sr.interp;
        slope_edge_params(&rp->sl, 0, &sp->l_len, &sp->l_cov);
        slope_edge_params(&rp->sr, 0, &sp->r_len, &sp->r_cov);
        if (always) { sp->l_fill = 1; sp->r_fill = 1; }
        else {
            sp->l_fill = ((rp->sl.negative || !rp->sl.xmajor)
                || (y == p->ybot - 1 && rp->sl.xmajor && sp->vlnext->fpos[0] != sp->vrnext->fpos[0]))
                || (rp->sl.increment == rp->sr.increment && sp->xstart + sp->l_len == sp->xend + 1);
            sp->r_fill = (!rp->sr.negative && rp->sr.xmajor) || rp->sr.increment == 0
                || (y == p->ybot - 1 && rp->sr.xmajor && sp->vlnext->fpos[0] != sp->vrnext->fpos[0]);
        }
    }
    sp->yedge = y == p->ytop ? 0x4 : y == p->ybot - 1 ? 0x8 : 0;
}

static int depth_mode(const HPoly* p) {
    if (p->attr & (1 << 14)) return p->wbuf ? 3 : 2;
    return p->facing ? 1 : 0;
}

static void render_shadowmask_scanline(RPoly* rp, s32 y) {
    HPoly* p = rp->p;
    u32 polyalpha = (p->attr >> 16) & 0x1F;
    int wire = polyalpha == 0, dm = depth_mode(p);
    if (!prev_shadowmask) memset(&stencil[256 * (y & 1)], 0, 256);
    prev_shadowmask = 1;
    Span sp; span_setup(rp, y, &sp, wire, polyalpha);
    if (wire) polyalpha = 31;
    if (polyalpha <= r_alpharef) return;                            /* (the edges are not stepped either) */
    Interp ix; interp_setup(&ix, 0, sp.xstart, sp.xend + 1, sp.wl, sp.wr, p->wbuf);
    s32 x = sp.xstart; if (x < 0) x = 0;
    for (int part = 0; part < 3; part++) {
        s32 xlimit;
        if (part == 0) { xlimit = sp.xstart + sp.l_len; if (xlimit > sp.xend + 1) xlimit = sp.xend + 1; if (xlimit > 256) xlimit = 256; if (!sp.l_fill) { x = xlimit; continue; } }
        else if (part == 1) { xlimit = sp.xend - sp.r_len + 1; if (xlimit > sp.xend + 1) xlimit = sp.xend + 1; if (xlimit > 256) xlimit = 256; if (wire && !sp.yedge) { if (x < xlimit) x = xlimit; continue; } }
        else { xlimit = sp.xend + 1; if (xlimit > 256) xlimit = 256; if (!sp.r_fill) continue; }
        for (; x < xlimit; x++) {
            u32 pa = FIRSTPX + (u32)y * SW + (u32)x;
            interp_setx(&ix, x);
            s32 z = interp_z(&ix, sp.zl, sp.zr);
            u32 dstattr = abuf[pa];
            if (!depth_test(dm, (s32)zbuf[pa], z, dstattr)) stencil[256 * (y & 1) + x] = 1;
            if (dstattr & 0xF) {
                if (!depth_test(dm, (s32)zbuf[pa + BUFSZ], z, abuf[pa + BUFSZ])) stencil[256 * (y & 1) + x] |= 2;
            }
        }
    }
    rp->xl = slope_step(&rp->sl);
    rp->xr = slope_step(&rp->sr);
}

static void render_polygon_scanline(RPoly* rp, s32 y) {
    HPoly* p = rp->p;
    u32 polyattr = p->attr & 0x3F008000;
    if (!p->facing) polyattr |= 1u << 4;
    u32 polyalpha = (p->attr >> 16) & 0x1F;
    int wire = polyalpha == 0, dm = depth_mode(p);
    prev_shadowmask = 0;
    Span sp; span_setup(rp, y, &sp, wire, polyalpha);
    s32 rl = interp_value(sp.istart, sp.vlcur->fcol[0], sp.vlnext->fcol[0]);
    s32 gl = interp_value(sp.istart, sp.vlcur->fcol[1], sp.vlnext->fcol[1]);
    s32 bl = interp_value(sp.istart, sp.vlcur->fcol[2], sp.vlnext->fcol[2]);
    s32 sl = interp_value(sp.istart, sp.vlcur->tex[0], sp.vlnext->tex[0]);
    s32 tl = interp_value(sp.istart, sp.vlcur->tex[1], sp.vlnext->tex[1]);
    s32 rr = interp_value(sp.iend, sp.vrcur->fcol[0], sp.vrnext->fcol[0]);
    s32 gr = interp_value(sp.iend, sp.vrcur->fcol[1], sp.vrnext->fcol[1]);
    s32 br = interp_value(sp.iend, sp.vrcur->fcol[2], sp.vrnext->fcol[2]);
    s32 sr = interp_value(sp.iend, sp.vrcur->tex[0], sp.vrnext->tex[0]);
    s32 tr = interp_value(sp.iend, sp.vrcur->tex[1], sp.vrnext->tex[1]);
    Interp ix; interp_setup(&ix, 0, sp.xstart, sp.xend + 1, sp.wl, sp.wr, p->wbuf);
    s32 x = sp.xstart; if (x < 0) x = 0;
    s32 xcov = 0;
    int aa = (r_disp & (1 << 4)) != 0;
    for (int part = 0; part < 3; part++) {
        s32 xlimit, edge, ecov = 0;
        if (part == 0) {
            edge = sp.yedge | 1;
            xlimit = sp.xstart + sp.l_len; if (xlimit > sp.xend + 1) xlimit = sp.xend + 1; if (xlimit > 256) xlimit = 256;
            ecov = sp.l_cov;
            if (ecov & (1 << 31)) { xcov = (ecov >> 12) & 0x3FF; if (xcov == 0x3FF) xcov = 0; }
            if (!sp.l_fill) { x = xlimit; continue; }
        } else if (part == 1) {
            edge = sp.yedge;
            xlimit = sp.xend - sp.r_len + 1; if (xlimit > sp.xend + 1) xlimit = sp.xend + 1; if (xlimit > 256) xlimit = 256;
            if (wire && !edge) { if (x < xlimit) x = xlimit; continue; }
        } else {
            edge = sp.yedge | 2;
            xlimit = sp.xend + 1; if (xlimit > 256) xlimit = 256;
            ecov = sp.r_cov;
            if (ecov & (1 << 31)) { xcov = (ecov >> 12) & 0x3FF; if (xcov == 0x3FF) xcov = 0; }
            if (!sp.r_fill) continue;
        }
        for (; x < xlimit; x++) {
            u32 pa = FIRSTPX + (u32)y * SW + (u32)x;
            u32 dstattr = abuf[pa];
            if (p->shadow) {
                u8 st = stencil[256 * (y & 1) + x];
                if (!st) continue;
                if (!(st & 1)) pa += BUFSZ;
                if (!(st & 2)) dstattr &= ~0xFu;
            }
            interp_setx(&ix, x);
            s32 z = interp_z(&ix, sp.zl, sp.zr);
            if (!depth_test(dm, (s32)zbuf[pa], z, dstattr)) {          /* failing the top pixel: try the one under it */
                if (!(dstattr & 0xF) || pa >= BUFSZ) continue;
                pa += BUFSZ;
                dstattr = abuf[pa];
                if (!depth_test(dm, (s32)zbuf[pa], z, dstattr)) continue;
            }
            u32 vr = (u32)interp_value(&ix, rl, rr), vg = (u32)interp_value(&ix, gl, gr), vb = (u32)interp_value(&ix, bl, br);
            s16 s = (s16)interp_value(&ix, sl, sr), t = (s16)interp_value(&ix, tl, tr);
            u32 color = render_pixel(p, (u8)(vr >> 3), (u8)(vg >> 3), (u8)(vb >> 3), s, t);
            u8 alpha = (u8)(color >> 24);
            if (alpha <= r_alpharef) continue;
            if (alpha == 31) {
                u32 attr = polyattr | (u32)edge;
                if (aa && (part != 1 || (attr & 0xF))) {
                    s32 cov;
                    if (part == 1) cov = 0x1F;
                    else {
                        cov = ecov;
                        if (cov & (1 << 31)) {
                            if (part == 0) { cov = xcov >> 5; if (cov > 31) cov = 31; }
                            else { cov = 0x1F - (xcov >> 5); if (cov < 0) cov = 0; }
                            xcov += ecov & 0x3FF;
                        }
                    }
                    attr |= (u32)cov << 8;
                    if (pa < BUFSZ) { cbuf[pa + BUFSZ] = cbuf[pa]; zbuf[pa + BUFSZ] = zbuf[pa]; abuf[pa + BUFSZ] = abuf[pa]; }
                }
                zbuf[pa] = (u32)z; cbuf[pa] = color; abuf[pa] = attr;
            } else {
                u32 zz = (p->attr & (1 << 11)) ? (u32)z : 0xFFFFFFFFu;
                plot_translucent(pa, color, zz, polyattr, p->shadow);
                if ((dstattr & 0xF) && pa < BUFSZ) plot_translucent(pa + BUFSZ, color, zz, polyattr, p->shadow);
            }
        }
    }
    rp->xl = slope_step(&rp->sl);
    rp->xr = slope_step(&rp->sr);
}

static void render_scanline(s32 y, int n) {
    for (int i = 0; i < n; i++) {
        RPoly* rp = &rpolys[i];
        HPoly* p = rp->p;
        if (y >= p->ytop && (y < p->ybot || (y == p->ytop && p->ybot == p->ytop))) {
            if (p->shadowmask) render_shadowmask_scanline(rp, y);
            else render_polygon_scanline(rp, y);
        }
    }
}

/* ---------------------------------------------------------------- final pass: edges, fog, anti-aliasing */
static u32 fog_density(u32 pa) {
    u32 z = zbuf[pa], id, frac;
    if (z < r_fogoffset) { id = 0; frac = 0; }
    else {
        z -= r_fogoffset;
        z = (z >> 2) << r_fogshift;
        id = z >> 17;
        if (id >= 32) { id = 32; frac = 0; } else frac = z & 0x1FFFF;
    }
    u32 d = (r_fogtab[id] * (0x20000 - frac) + r_fogtab[id + 1] * frac) >> 17;
    if (d >= 127) d = 128;
    return d;
}

static void apply_fog(u32 pa, u32 fr, u32 fg, u32 fb, u32 fa, int fogcolor) {
    u32 d = fog_density(pa), c = cbuf[pa];
    u32 r = c & 0x3F, g = (c >> 8) & 0x3F, b = (c >> 16) & 0x3F, a = (c >> 24) & 0x1F;
    if (fogcolor) { r = (fr * d + r * (128 - d)) >> 7; g = (fg * d + g * (128 - d)) >> 7; b = (fb * d + b * (128 - d)) >> 7; }
    a = (fa * d + a * (128 - d)) >> 7;
    cbuf[pa] = r | (g << 8) | (b << 16) | (a << 24);
}

static void final_pass(s32 y) {
    if (r_disp & (1 << 5)) {                                        /* edge marking (topmost pixels) */
        for (int x = 0; x < 256; x++) {
            u32 pa = FIRSTPX + (u32)y * SW + (u32)x;
            u32 attr = abuf[pa];
            if (!(attr & 0xF)) continue;
            u32 id = attr >> 24, z = zbuf[pa];
            if ((id != (abuf[pa - 1] >> 24) && z < zbuf[pa - 1]) || (id != (abuf[pa + 1] >> 24) && z < zbuf[pa + 1]) ||
                (id != (abuf[pa - SW] >> 24) && z < zbuf[pa - SW]) || (id != (abuf[pa + SW] >> 24) && z < zbuf[pa + SW])) {
                u32 er, eg, eb; expand5(r_edge[id >> 3], &er, &eg, &eb);
                cbuf[pa] = er | (eg << 8) | (eb << 16) | (cbuf[pa] & 0xFF000000);
                abuf[pa] = (abuf[pa] & 0xFFFFE0FF) | 0x00001000;
            }
        }
    }
    if ((r_disp & (1 << 7)) && !free_camera_no_fog()) {             /* fog (top two pixels); not zoomed out (free_camera.c) */
        int fogcolor = !(r_disp & (1 << 6));
        u32 fr, fg, fb; expand5(r_fogcolor, &fr, &fg, &fb);
        u32 fa = (r_fogcolor >> 16) & 0x1F;
        for (int x = 0; x < 256; x++) {
            u32 pa = FIRSTPX + (u32)y * SW + (u32)x;
            u32 attr = abuf[pa];
            if (attr & (1u << 15)) apply_fog(pa, fr, fg, fb, fa, fogcolor);
            if (!(attr & 0xF)) continue;
            if (abuf[pa + BUFSZ] & (1u << 15)) apply_fog(pa + BUFSZ, fr, fg, fb, fa, fogcolor);
        }
    }
    if (r_disp & (1 << 4)) {                                        /* anti-aliasing: blend edge pixels with the one under */
        for (int x = 0; x < 256; x++) {
            u32 pa = FIRSTPX + (u32)y * SW + (u32)x;
            u32 attr = abuf[pa];
            if (!(attr & 0xF)) continue;
            u32 cov = (attr >> 8) & 0x1F;
            if (cov == 0x1F) continue;
            if (cov == 0) { cbuf[pa] = cbuf[pa + BUFSZ]; continue; }
            u32 top = cbuf[pa], bot = cbuf[pa + BUFSZ];
            u32 tr = top & 0x3F, tg = (top >> 8) & 0x3F, tb = (top >> 16) & 0x3F, ta = (top >> 24) & 0x1F;
            u32 br = bot & 0x3F, bg = (bot >> 8) & 0x3F, bb = (bot >> 16) & 0x3F, ba = (bot >> 24) & 0x1F;
            cov++;
            if (ba > 0) { tr = (tr * cov + br * (32 - cov)) >> 5; tg = (tg * cov + bg * (32 - cov)) >> 5; tb = (tb * cov + bb * (32 - cov)) >> 5; }
            ta = (ta * cov + ba * (32 - cov)) >> 5;
            cbuf[pa] = tr | (tg << 8) | (tb << 16) | (ta << 24);
        }
    }
}

static void clear_buffers(void) {
    u32 clearz = ((r_clear2 & 0x7FFF) * 0x200) + 0x1FF;
    u32 polyid = r_clear1 & 0x3F000000;
    for (int x = 0; x < SW; x++) { cbuf[x] = 0; zbuf[x] = clearz; abuf[x] = polyid; }
    for (int x = SW; x < SW * 193; x += SW) {
        cbuf[x] = 0; zbuf[x] = clearz; abuf[x] = polyid;
        cbuf[x + 257] = 0; zbuf[x + 257] = clearz; abuf[x + 257] = polyid;
    }
    for (int x = SW * 193; x < SW * 194; x++) { cbuf[x] = 0; zbuf[x] = clearz; abuf[x] = polyid; }
    if (r_disp & (1 << 14)) {                                       /* clear image from texture slots 2 and 3 */
        u8 xoff = (r_clear2 >> 16) & 0xFF, yoff = (r_clear2 >> 24) & 0xFF;
        for (int y = 0; y < 192; y++, yoff++) {
            u8 xo = xoff;
            for (int x = 0; x < 256; x++, xo++) {
                u16 v2 = tex16(0x40000 + ((u32)yoff << 9) + ((u32)xo << 1));
                u16 v3 = tex16(0x60000 + ((u32)yoff << 9) + ((u32)xo << 1));
                u32 r, g, b; expand5(v2, &r, &g, &b);
                u32 pa = FIRSTPX + (u32)y * SW + (u32)x;
                cbuf[pa] = r | (g << 8) | (b << 16) | ((v2 & 0x8000) ? 0x1F000000u : 0);
                zbuf[pa] = ((u32)(v3 & 0x7FFF) * 0x200) + 0x1FF;
                abuf[pa] = polyid | (v3 & 0x8000);
            }
        }
    } else {
        u32 r, g, b; expand5(r_clear1, &r, &g, &b);
        u32 color = r | (g << 8) | (b << 16) | (((r_clear1 >> 16) & 0x1F) << 24);
        polyid |= r_clear1 & 0x8000;
        for (int y = 0; y < 192; y++)
            for (int x = 0; x < 256; x++) {
                u32 pa = FIRSTPX + (u32)y * SW + (u32)x;
                cbuf[pa] = color; zbuf[pa] = clearz; abuf[pa] = polyid;
            }
    }
}

double g_t3d_ms;
double g_t3d_part[4];
static void render_frame(void) {
    double t0 = ms_now();
    clear_buffers();
    int j = 0;
    for (u32 i = 0; i < render_n; i++) {
        if (render_list[i]->degenerate || render_list[i]->hidden) continue;
        setup_polygon(&rpolys[j++], render_list[i]);
    }
    prev_shadowmask = 0;
    render_scanline(0, j);
    for (s32 y = 1; y < 192; y++) { render_scanline(y, j); final_pass(y - 1); }
    final_pass(191);
    g_3d_have_frame = 1;
    g_t3d_part[1] += ms_now() - t0;
}

/* ================================================================ frame flow */
const Renderer3D* g_renderer3d;
int g_renderer3d_verify;
static int g_gl_pending;                 /* a new list for the GPU renderer, drawn at scanline 215 */
static int g_render_pending;                                        /* a render is due at line 215 */

static int ysort_cmp(const void* a, const void* b) {
    const HPoly* x = *(HPoly* const*)a; const HPoly* y = *(HPoly* const*)b;
    if (x->sortkey != y->sortkey) return x->sortkey < y->sortkey ? -1 : 1;
    return x < y ? -1 : x > y ? 1 : 0;                              /* stable: keep submission order */
}
/* Dynamic widescreen: the game's windows and messages (drawn by the 3D engine
 * as flat squares at depth 4.0: letters, frames, icons) move right by the
 * sides' width, g_ui_shift3d DS pixels, so the small screen in the top left
 * never covers them; the field never moves. The squares are grouped into
 * windows (overlapping or within 6 pixels); a window moves unless it is the
 * dialogue box (wide, low: it stays in the middle) or covers the screen (a
 * fade). In battles (g_ui_battle3d) only the battle messages at the bottom
 * move, clear of the party's panels. The moved windows are kept (where they
 * were) for the mouse: gpu3d_ui_unshift. */
int g_ui_shift3d, g_ui_battle3d, g_ui_hold, g_ui_area3d, g_ui_battle_left, g_ui_battle_top, g_ui_scene = 768, g_ui_windows3d;   /* scene: 8x8 cells the 3D scene covers; windows3d: cells under windows */   /* battle_left: DS x the battle messages start at (right of the panels) */     /* hold: a submenu, nothing moved; area: 8x8 cells under moving windows */
uint8_t g_ui_field[24][32];   /* 8x8 cells the 3D scene (not its windows) is drawn in */
int g_ui_npoly;   /* polygons drawn (tests' log; the starry sky's black sides) */
static int g_ui_nrect; static int g_ui_rect[32][5];   /* moved windows: x0, y0, x1, y1 where they really are, and how far */
int gl_ui_dump_frame(void) {             /* DQIX_UICELLS=frame[,frame...]: tests, log the windows found then */
    static char list[4000]; static int init;
    if (!init) { init = 1; const char* e = getenv("DQIX_UICELLS"); if (e) snprintf(list, sizeof list, ",%s,", e); }
    if (!list[0]) return 0;
    char key[32]; snprintf(key, sizeof key, ",%llu,", (unsigned long long)g_frame);
    return strstr(list, key) != NULL;
}
static int ui_flat(const HPoly* h) {
    if (h->n < 3 || h->degenerate) return 0;
    for (u32 k = 0; k < h->n; k++) if (h->w[k] != 16384) return 0;
    for (u32 k = 0; k < h->n; k++) {                              /* square to the screen (the touch arrow is turned: it stays with the finger) */
        const Vtx* a = h->v[k], *b = h->v[(k + 1) % h->n];
        if (abs(a->hpos[0] - b->hpos[0]) > 8 && abs(a->hpos[1] - b->hpos[1]) > 8) return 0;
    }
    return 1;
}
static int ui_shift_classify(HPoly** list, u32 count, int side) {
    static int idx[WPOLY_MAX], parent[WPOLY_MAX], box[WPOLY_MAX][4];
    int m = 0, wide[16][3], nwide = 0;
    g_ui_area3d = 0;
    g_ui_npoly = (int)count;
    uint8_t (*field)[32] = g_ui_field; memset(g_ui_field, 0, sizeof g_ui_field);
    g_ui_scene = 0;
    for (u32 i = 0; i < count; i++) {
        HPoly* h = list[i]; h->ui_moved = 0; h->ui_dy = 0;
        if (!ui_flat(h)) {                                               /* the 3D scene itself: where it is drawn */
            if (h->n < 3 || h->degenerate || h->translucent) continue;   /* (see-through ones don't count: snow and other effects go on behind Battle Records, as big as the screen) */
            int x0 = 1 << 30, x1 = -(1 << 30), y0 = 1 << 30, y1 = -(1 << 30);
            for (u32 k = 0; k < h->n; k++) {
                int x = h->v[k]->hpos[0] / 16 - side, y = h->v[k]->hpos[1] / 16;
                if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y;
            }
            if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > 255) x1 = 255; if (y1 > 191) y1 = 191;
            for (int cy = y0 >> 3; cy <= y1 >> 3 && x0 <= x1 && y0 <= y1; cy++) for (int cx = x0 >> 3; cx <= x1 >> 3; cx++) field[cy][cx] = 1;
            continue;
        }
        int x0 = 1 << 30, x1 = -(1 << 30), y0 = 1 << 30, y1 = -(1 << 30);
        for (u32 k = 0; k < h->n; k++) {
            int x = h->v[k]->hpos[0] / 16 - side, y = h->v[k]->hpos[1] / 16;
            if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y;
        }
        if (x1 - x0 >= 250 && y1 - y0 >= 150) {                      /* a fade or a card over the screen; */
            if (((h->texparam >> 26) & 7) != 0) g_ui_area3d += 1000;     /* textured: a menu's own background (Stella's): a submenu */
            continue;
        }
        if (x1 - x0 > 270) {                                             /* wider than the DS's screen: scenery made for the wide view (a battle's backdrop), not a window */
            if (y1 - y0 <= 10 && y0 >= 96 && nwide < 16) { wide[nwide][0] = (int)i; wide[nwide][1] = y0; wide[nwide][2] = y1; nwide++; }   /* (or a battle message's lines, drawn that wide) */
            continue;
        }
        if (m == WPOLY_MAX) break;
        idx[m] = (int)i; parent[m] = m; box[m][0] = x0; box[m][1] = y0; box[m][2] = x1; box[m][3] = y1; m++;
    }
    for (int cy = 0; cy < 24; cy++) for (int cx = 0; cx < 32; cx++) g_ui_scene += field[cy][cx];   /* (8x8 cells with the scene) */
    for (int a = 0; a < m; a++) for (int b = a + 1; b < m; b++) {
        if (box[a][0] > box[b][2] + 2 || box[b][0] > box[a][2] + 2 || box[a][1] > box[b][3] + 2 || box[b][1] > box[a][3] + 2) continue;   /* touching: one window */
        int ra = a, rb = b; while (parent[ra] != ra) ra = parent[ra]; while (parent[rb] != rb) rb = parent[rb];
        if (ra != rb) parent[rb] = ra;
    }
    static int gb[WPOLY_MAX][4];
    for (int a = 0; a < m; a++) { gb[a][0] = gb[a][1] = 1 << 30; gb[a][2] = gb[a][3] = -(1 << 30); }
    for (int a = 0; a < m; a++) {
        int r = a; while (parent[r] != r) r = parent[r]; parent[a] = r;
        if (box[a][0] < gb[r][0]) gb[r][0] = box[a][0]; if (box[a][1] < gb[r][1]) gb[r][1] = box[a][1];
        if (box[a][2] > gb[r][2]) gb[r][2] = box[a][2]; if (box[a][3] > gb[r][3]) gb[r][3] = box[a][3];
    }
    static int lb[WPOLY_MAX][4];                                         /* each window's low part (from 90 down): a dialogue box */
    for (int a = 0; a < m; a++) { lb[a][0] = lb[a][1] = 1 << 30; lb[a][2] = lb[a][3] = -(1 << 30); }
    for (int a = 0; a < m; a++) {
        if (box[a][1] < 90) continue;
        int r = parent[a];
        if (box[a][0] < lb[r][0]) lb[r][0] = box[a][0]; if (box[a][1] < lb[r][1]) lb[r][1] = box[a][1];
        if (box[a][2] > lb[r][2]) lb[r][2] = box[a][2]; if (box[a][3] > lb[r][3]) lb[r][3] = box[a][3];
    }
    g_ui_nrect = 0; g_ui_windows3d = 0;
    int any = 0;
    for (int a = 0; a < m; a++) {
        int r = parent[a], w = gb[r][2] - gb[r][0], hh = gb[r][3] - gb[r][1], mv;
        int dialogue = (w >= 224 && gb[r][1] >= 96) ||                   /* wide (nearly edge to edge) and low: the dialogue box stays in the middle, */
                       (lb[r][2] - lb[r][0] >= 224 && lb[r][1] - gb[r][1] <= 60) ||   /* (also with its Yes/No touching it: their window starts higher) */
                       (w >= 240 && hh <= 64);                           /* a message across the whole screen, higher up (the area's name when a room is entered): it stays too */
        for (int d = 0; d < m && !dialogue && w <= 100 && hh <= 56; d++) {   /* and so does a small window just above it (its Yes/No, its name tag) */
            int q = parent[d];
            if (q != d || gb[q][2] - gb[q][0] < 224 || gb[q][1] < 96) continue;
            if (gb[r][3] <= gb[q][1] + 2 && gb[r][3] >= gb[q][1] - 12 && gb[r][0] >= gb[q][0] - 8 && gb[r][2] <= gb[q][2] + 8) dialogue = 1;
        }
        if (r == a && w >= 240 && hh >= 150) g_ui_area3d += 1000;       /* flat pictures over the whole screen (DQVC): a screen of its own */
        int sh = g_ui_shift3d, dy = 0;
        if (g_ui_battle3d) {                                             /* the battle messages (lines, or their box): clear of the panels, */
            mv = gb[r][1] >= 96 && hh <= 100 && w >= 24;                 /* as far as the right edge allows (not the target pointer, 16 wide: */
                                                                        /* it bobs across y 96 and jumped sideways each time, v34.2) */
            int need = g_ui_battle_left - gb[r][0], room = 255 + side - gb[r][2];
            if (need > sh) sh = need;
            if (sh > room) sh = room < g_ui_shift3d ? g_ui_shift3d : room;
            if (mv && gb[r][0] + sh + 4 < g_ui_battle_left && g_ui_battle_top > 0 && gb[r][3] > g_ui_battle_top - 3) {   /* too wide to clear them, even without the gap of 4 (choosing commands): */
                dy = g_ui_battle_top - 3 - gb[r][3];                     /* above the panels instead, in the middle */
                if (gb[r][1] + dy < 2) dy = 2 - gb[r][1];
                sh = g_ui_shift3d;
            }
        }
        else mv = !dialogue && w >= 40 && hh >= 12 && !(w >= 240 && hh >= 150);                      /* windows (menus, lists, the gold); not the speech bubbles, */
                                                                        /* item icons or the draggable X Menu (they belong to the field) */
        if (r == a) g_ui_windows3d += (w + 1) * (hh + 1) / 64;
        {                                                                /* tests: the windows found */
            if (r == a && gl_ui_dump_frame())
                fprintf(stderr, "win3d f%llu: %d,%d - %d,%d dialogue %d move %d\n", (unsigned long long)g_frame, gb[r][0], gb[r][1], gb[r][2], gb[r][3], dialogue, mv); }
        if (!mv) continue;
        if (g_ui_hold) continue;
        list[idx[a]]->ui_moved = sh; list[idx[a]]->ui_dy = dy; any = 1;
        if (dy && r == a) for (int k = 0; k < nwide; k++)               /* its wide lines go up with it */
            if (wide[k][1] >= gb[r][1] - 2 && wide[k][2] <= gb[r][3] + 2) { list[wide[k][0]]->ui_moved = sh; list[wide[k][0]]->ui_dy = dy; }
        if (r == a && g_ui_nrect < 32) { int* q = g_ui_rect[g_ui_nrect++]; q[0] = gb[r][0]; q[1] = gb[r][1]; q[2] = gb[r][2]; q[3] = gb[r][3]; q[4] = sh; }
    }
    /* small pieces next to a moved window (its pointer, a scroll arrow) go with it */
    for (int a = 0; a < m && any && !g_ui_hold && !g_ui_battle3d; a++) {
        if (list[idx[a]]->ui_moved) continue;
        int r = parent[a], w = gb[r][2] - gb[r][0], hh = gb[r][3] - gb[r][1];
        if (w >= 40 && hh >= 12) continue;
        for (int i = 0; i < g_ui_nrect; i++) {
            const int* q = g_ui_rect[i];
            if (gb[r][2] < q[0] - 24 || gb[r][0] > q[2] + 8 || gb[r][3] < q[1] || gb[r][1] > q[3]) continue;
            list[idx[a]]->ui_moved = q[4]; break;
        }
    }
    return any;
}
int gpu3d_poly_count(void) { return (int)render_n; }             /* the 3D shown: how many polygons */
/* Is a small 2D piece (DS pixels) right next to a moved 3D window (a pointer drawn as a sprite)? */
int gpu3d_ui_near_moved(int x0, int y0, int x1, int y1) {
    if (!g_ui_shift3d || g_ui_hold || g_ui_battle3d) return 0;
    for (int i = 0; i < g_ui_nrect; i++) {
        const int* q = g_ui_rect[i];
        if (x1 < q[0] - 24 || x0 > q[2] + 8 || y1 < q[1] || y0 > q[3]) continue;
        return 1;
    }
    return 0;
}
/* A point on the 3D screen (DS pixels) where a moved window shows: where it really is. */
int gpu3d_ui_unshift(int* x, int y) {
    if (!g_ui_shift3d || g_ui_hold) return 0;
    for (int i = 0; i < g_ui_nrect; i++) {
        const int* q = g_ui_rect[i];
        if (*x - q[4] >= q[0] && *x - q[4] <= q[2] && y >= q[1] && y <= q[3]) { *x -= q[4]; return 1; }
    }
    return 0;
}


/* GPU renderer: the render list as screen-space polygons with float attributes. */
static Poly g_gl_polys[POLY_CAP];
static const Poly* g_gl_order[POLY_CAP];
static void gl_frame(void) {
    {   static long long from = -2;                              /* DQIX_PRESENT_FROM=frame: no 3D drawn before it (tests: fast replays) */
        if (from == -2) { const char* e = getenv("DQIX_PRESENT_FROM"); from = e ? atoll(e) : -1; }
        if (from >= 0 && g_frame + 2 < (uint64_t)from) return;
    }
    int n = 0, nop = 0;
    HPoly** list = render_list; u32 count = render_n;
    if (w_render_side > 0) { list = wrender_list; count = wrender_n; }
    g_ui_npoly = (int)count;                                      /* (every frame: the starry sky's test needs it with the windows not moving, v34.2) */
    int shift_ui = w_render_side > 0 && g_ui_shift3d > 0 ? ui_shift_classify(list, count, w_render_side) : 0;
    for (u32 i = 0; i < count; i++) {
        HPoly* h = list[i];
        if (h->degenerate || h->hidden) continue;
        Poly* q = &g_gl_polys[n];
        q->n = (int)h->n; q->attr = h->attr; q->teximg = h->texparam; q->pltt = h->texpal; q->translucent = h->translucent;
        q->ymin = 1e9f; q->ymax = -1e9f;
        for (u32 k = 0; k < h->n; k++) {
            const Vtx* v = h->v[k];
            SVtx* o = &q->v[k];
            o->x = v->hpos[0] / 16.0f; o->y = v->hpos[1] / 16.0f;
            if (shift_ui && h->ui_moved) { o->x += (float)h->ui_moved; o->y += (float)h->ui_dy; }
            o->zn = h->wbuf ? (float)h->z[k] / 16777215.0f : (float)h->z[k] / 16777215.0f;
            o->iw = v->pos[3] ? 4096.0f / (float)v->pos[3] : 1e6f;
            o->r = v->fcol[0] / 16.0f; o->g = v->fcol[1] / 16.0f; o->b = v->fcol[2] / 16.0f;
            o->s = v->tex[0] / 16.0f; o->t = v->tex[1] / 16.0f;
            if (o->y < q->ymin) q->ymin = o->y;
            if (o->y > q->ymax) q->ymax = o->y;
        }
        if (!h->translucent) nop++;
        g_gl_order[n] = q;
        n++;
    }
    Frame3D f;
    f.order = g_gl_order; f.n = n; f.n_opaque = nop;
    f.wbuf = count ? list[0]->wbuf : 0;
    f.width = 256 + 2 * (w_render_side > 0 ? w_render_side : 0);
    g_renderer3d->render(&f);
    g_3d_have_frame = 1;
}

/* VBlank (scanline 192): latch the rendering registers; a pending FLUSH swaps
 * the polygon RAM banks and makes the new list the one to render. */
void gpu3d_vblank(void) {
    if (gx_irq_line()) irq_raise(&g_c9, IRQ_GXFIFO);
    if (g_renderer3d) g_renderer3d->vblank();
    int new_list = 0;
    if (flush_request) {
        u32 io = 0, it = n_opaque;
        for (u32 i = 0; i < n_poly; i++) { HPoly* p = &cur_pram[i]; if (p->translucent) render_list[it++] = p; else render_list[io++] = p; }
        u32 nsort = (flush_attr & 1) ? n_opaque : n_poly;
        qsort(render_list, nsort, sizeof render_list[0], ysort_cmp);
        render_n = n_poly;
        new_list = 1;
        { static int st = -1; if (st < 0) st = getenv("DQIX_TXSTAT") != NULL;   /* HD text debugging: textures with letters, the polygon under a pixel */
          { static int px = -2, py, pf; if (px == -2) { const char* e = getenv("DQIX_POLYAT"); px = -1; if (e) sscanf(e, "%d,%d,%d", &pf, &px, &py); }
            if (px >= 0 && (int)g_frame >= pf - 3 && (int)g_frame <= pf) for (u32 i = 0; i < n_poly; i++) { HPoly* q = render_list[i]; s32 x0 = 9999, x1 = -9999, y0 = 9999, y1 = -9999;
                for (u32 k = 0; k < q->n; k++) { s32 X = q->v[k]->fpos[0], Y = q->v[k]->fpos[1]; if (X < x0) x0 = X; if (X > x1) x1 = X; if (Y < y0) y0 = Y; if (Y > y1) y1 = Y; }
                if (px >= x0 && px <= x1 && py >= y0 && py <= y1) fprintf(stderr, "POLYAT f%d poly %u tex %08x pal %08x box %d,%d-%d,%d attr %08x\n", (int)g_frame, i, q->texparam, q->texpal, x0, y0, x1, y1, q->attr);
                  if (px >= x0 && px <= x1 && py >= y0 && py <= y1) { u32 a = (q->texparam & 0xFFFF) << 3; uint8_t* sl = g_tex_slot[(a >> 17) & 3];
                    if (sl) { fprintf(stderr, "  vram off %06x:", (unsigned)(sl + (a & 0x1FFFF) - g_vram)); for (int k = 0; k < 32; k++) fprintf(stderr, " %02x", sl[(a & 0x1FFFF) + k]); fprintf(stderr, "\n"); } } } }
          if (st) { int tx_tex_tagged(uint32_t), tx_tex_untagged(uint32_t); for (u32 i = 0; i < n_poly; i++) { int k = tx_tex_tagged(render_list[i]->texparam);
              if (k) fprintf(stderr, "[f%llu] poly %u tex %08x pal %08x: %d tagged texels, %d untagged\n", (unsigned long long)g_frame, i, render_list[i]->texparam, render_list[i]->texpal, k, tx_tex_untagged(render_list[i]->texparam)); } } }
        /* the widescreen list, if the whole frame was made with it */
        /* (a frame without polygons - the black of a scene change - keeps the
         * current width: switching to 256 and back rebuilt the renderer's
         * buffers, leaving one frame without 3D: the backdrop's magenta) */
        w_render_side = w_frame_side > 0 && g_wide_side == w_frame_side ? w_frame_side : w_frame_side == -1 ? g_wide_side : 0;
        if (w_render_side) {
            u32 wo = 0, wt = n_wopaque;
            for (u32 i = 0; i < n_wpoly; i++) { HPoly* p = &wcur_pram[i]; if (p->translucent) wrender_list[wt++] = p; else wrender_list[wo++] = p; }
            qsort(wrender_list, (flush_attr & 1) ? n_wopaque : n_wpoly, sizeof wrender_list[0], ysort_cmp);
            wrender_n = n_wpoly;
        }
        static int lg = -1; if (lg < 0) lg = getenv("DQIX_SWAPLOG") != NULL;
        if (lg) fprintf(stderr, "swap %llu\n", (unsigned long long)g_frame);
        {   /* DQIX_POLYDUMP=first,last: every polygon of the frames made then, to polys<frame>.txt (tests) */
            static long long pd0 = -2, pd1; if (pd0 == -2) { const char* e = getenv("DQIX_POLYDUMP"); pd0 = -1; if (e) sscanf(e, "%lld,%lld", &pd0, &pd1); }
            if (pd0 >= 0 && (long long)g_frame >= pd0 && (long long)g_frame <= pd1) {
                char path[64]; snprintf(path, sizeof path, "polys%llu.txt", (unsigned long long)g_frame);
                FILE* f = fopen(path, "w");
                if (f) {
                    /* in the order they were sent (the box tests' log, DQIX_BOXDUMP, counts them the same way) */
                    u32 N = w_render_side ? n_wpoly : n_poly;
                    fprintf(f, "frame %llu side %d n %u boxes %u in %u widened %u\n", (unsigned long long)g_frame, w_render_side, N, g_box_tests, g_box_in, g_box_widened);
                    for (u32 i = 0; i < N; i++) {
                        HPoly* h = w_render_side ? &wcur_pram[i] : &cur_pram[i];
                        fprintf(f, "%u t%d attr %08x tex %08x pal %04x n %u:", i, h->translucent, h->attr, h->texparam, h->texpal, h->n);
                        for (u32 k = 0; k < h->n; k++) fprintf(f, " (%d,%d w%d)", h->v[k]->hpos[0] >> 4, h->v[k]->hpos[1] >> 4, h->w[k]);
                        fprintf(f, "\n");
                    }
                    fclose(f);
                }
            }
        }
    }
    r_disp = IO16_(0x060);
    r_alpharef = (r_disp & (1 << 2)) ? (IO8_(0x340) & 0x1F) : 0;
    memcpy(r_edge, &g_io[0x330], 16);
    memcpy(r_toon, &g_io[0x380], 64);
    r_fogcolor = IO32_(0x358);
    r_fogoffset = (u32)(IO16_(0x35C) & 0x7FFF) * 0x200;
    r_fogshift = (r_disp >> 8) & 0xF;
    for (int i = 0; i < 32; i++) r_fogtab[i + 1] = g_io[0x360 + i] & 0x7F;
    r_fogtab[0] = r_fogtab[1]; r_fogtab[33] = r_fogtab[32];
    r_clear1 = IO32_(0x350); r_clear2 = IO32_(0x354);
    if (flush_request) {
        n_tagtex = 0;                                               /* tagged textures: per frame */
        wbank ^= 1;
        wcur_pram = &wpram[wbank ? WPOLY_MAX : 0]; wcur_vram = &wvram[wbank ? WVTX_MAX : 0];
        n_wpoly = n_wvtx = n_wopaque = 0; w_frame_side = -1;
        cur_bank ^= 1;
        cur_vram = &vram_bank_v[cur_bank ? VTX_CAP : 0];
        cur_pram = &pram[cur_bank ? POLY_CAP : 0];
        n_vtx = 0; n_poly = 0; n_opaque = 0;
        g_newobj_hide = 0;                                          /* (the last object's hiding ends with its frame: Battle Records draws Stella before the falling
                                                                     * snow's box tests, and she was left out with the last flakes of the frame before, #36) */
        flush_request = 0;
    }
    /* the GPU renderer draws the new list at scanline 215 (gpu3d_render_start),
     * like the DS, which starts drawing at 214: the textures the game changes
     * in this vblank (a sprite's next picture) belong to this list. Drawing here,
     * before the game's vblank work, paired new positions with old pictures for
     * a frame (sleeping people's poses flickering as the camera turned). */
    if (g_renderer3d && new_list) g_gl_pending = 1;
    g_render_pending = 1;
}

/* A display capture of the 3D screen (the inn's guests: each is drawn once by the 3D engine and
 * captured into a texture) needs the picture on the CPU: with the GPU renderer the software one
 * draws that frame too. Called when a capture of the 3D starts. */
static int g_soft_cap;                                              /* the software picture is of the list shown */
void gpu3d_capture_needs_3d(void) {
    if (!g_renderer3d || g_soft_cap) return;
    double t0 = ms_now();
    if (!g_renderer3d_verify) render_frame();                       /* (verifying: drawn already) */
    g_soft_cap = 1;
    g_t3d_ms += ms_now() - t0;
}
/* Scanline 215: draw the frame (shown during the next frame). */
void gpu3d_render_start(void) {
    if (!g_render_pending) return;
    g_render_pending = 0;
    g_soft_cap = 0;
    if (g_renderer3d && g_gl_pending) { g_gl_pending = 0; gl_frame(); }
    if (g_renderer3d && !g_renderer3d_verify) return;
    { extern int draw_skipped(void); if (draw_skipped()) return; }  /* DQIX_PRESENT_FROM (fast replays) */
    double t0 = ms_now();
    render_frame();
    g_t3d_ms += ms_now() - t0;
}

/* ---------------------------------------------------------------- output to the 2D engine */
extern u32 g_3d_line32[256];                                         /* 6-bit colour | alpha << 24 (0 = clear) */
extern int g_3d_present;

void gpu3d_render_line(int line) {
    if (!g_3d_have_frame || (g_renderer3d && !g_soft_cap)) { g_3d_present = 0; return; }
    g_3d_present = 1;
    const u32* raw = &cbuf[FIRSTPX + (u32)line * SW];
    u32 xpos = IO16_(0x010) & 0x1FF;                                 /* BG0HOFS scrolls the 3D layer */
    if (xpos == 0) { memcpy(g_3d_line32, raw, 256 * 4); return; }
    if (xpos & 0x100) {
        int i = 0, j = (int)xpos;
        for (; j < 512; i++, j++) g_3d_line32[i] = 0;
        for (j = 0; i < 256; i++, j++) g_3d_line32[i] = raw[j];
    } else {
        int i = 0, j = (int)xpos;
        for (; j < 256; i++, j++) g_3d_line32[i] = raw[j];
        for (; i < 256; i++) g_3d_line32[i] = 0;
    }
}

/* Software renderer output (tests, GPU-renderer verification). */
const u32* gpu3d_soft_line(int line) { return &cbuf[FIRSTPX + (u32)line * SW]; }

/* ---------------------------------------------------------------- texture helpers for the GPU renderer */
int gpu3d_tex_size(u32 ti, int* w, int* h) {
    *w = 8 << ((ti >> 20) & 7); *h = 8 << ((ti >> 23) & 7);
    return ((ti >> 26) & 7) != 0;
}

void gpu3d_decode_texture(u32 ti, u32 pl, uint8_t* rgba) {
    int w, h; gpu3d_tex_size(ti, &w, &h);
    u32 tp = ti & ~(0xFu << 16);                                    /* no repeat/flip: texels are inside anyway */
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            u16 c; u8 a;
            texture_lookup(tp, pl, x << 4, y << 4, &c, &a);
            uint8_t* o = rgba + (y * w + x) * 4;
            int r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
            o[0] = (uint8_t)(r << 3 | r >> 2); o[1] = (uint8_t)(g << 3 | g >> 2); o[2] = (uint8_t)(b << 3 | b >> 2);
            o[3] = (uint8_t)(a << 3 | a >> 2);
        }
}

/* Hash of everything a texture is made from: its texels, the 4x4 format's
 * index data, and its palette (with the current VRAM slot mapping). */
static u64 hash_range(u64 h, u32 addr, u32 len, int pal, int ex) {
    while (len) {
        uint8_t* base = ex ? (pal ? ((addr >> 14) < 6 ? g_pltt_extra + (addr & ~0x3FFFu) : NULL) : g_tex_extra + (addr & 0x60000))
                           : pal ? g_texpal_slot[(addr >> 14) < 6 ? addr >> 14 : 0] : g_tex_slot[(addr >> 17) & 3];
        u32 span = pal ? 0x4000 - (addr & 0x3FFF) : 0x20000 - (addr & 0x1FFFF);
        if (span > len) span = len;
        h = (h ^ (u64)(uintptr_t)base) * 0x100000001B3ull;
        if (base) {
            const uint8_t* q = base + (pal ? (addr & 0x3FFF) : (addr & 0x1FFFF));
            u32 i = 0;
            for (; i + 8 <= span; i += 8) { u64 v; memcpy(&v, q + i, 8); h = (h ^ v) * 0x9E3779B97F4A7C15ull; h ^= h >> 29; }
            for (; i < span; i++) h = (h ^ q[i]) * 0x100000001B3ull;
        }
        addr += span; len -= span;
    }
    return h;
}

u64 gpu3d_texture_hash(u32 ti, u32 pl) {
    int w, h; gpu3d_tex_size(ti, &w, &h);
    int fmt = (ti >> 26) & 7;
    u32 base = (ti & 0xFFFF) * 8, n = (u32)(w * h);
    u64 hs = 0xCBF29CE484222325ull ^ ((u64)(ti & 0x3FF0FFFFu) << 16) ^ pl;
    const int ex = (pl & GX_PLTT_EXTRA) != 0;
    pl &= 0x1FFF;
    static const u32 bits[8] = { 0, 8, 2, 4, 8, 2, 8, 16 };
    hs = hash_range(hs, base, n * bits[fmt] / 8, 0, ex);
    u32 pb = pl * 16;
    switch (fmt) {
    case 1: hs = hash_range(hs, pb, 64, 1, ex); break;
    case 2: hs = hash_range(hs, pl * 8, 8, 1, ex); break;
    case 3: hs = hash_range(hs, pb, 32, 1, ex); break;
    case 4: hs = hash_range(hs, pb, 512, 1, ex); break;
    case 6: hs = hash_range(hs, pb, 16, 1, ex); break;
    case 5: {
        u32 ia = 0x20000 + ((base & 0x1FFFF) >> 1) + (base >= 0x40000 ? 0x10000 : 0);
        hs = hash_range(hs, ia, n / 8, 0, ex);
        u32 maxoff = 0;
        for (u32 i = 0; i < n / 16; i++) { u32 o = (u32)((ex ? (u16)(g_tex_extra[(ia + i * 2) & 0x7FFFF] | g_tex_extra[(ia + i * 2 + 1) & 0x7FFFF] << 8) : tex16(ia + i * 2)) & 0x3FFF) * 4; if (o > maxoff) maxoff = o; }
        hs = hash_range(hs, pb, maxoff + 8, 1, ex);
        break;
    }
    default: break;
    }
    return hs;
}

void gpu3d_init(void) {
    mtx_identity(m_proj); mtx_identity(m_pos); mtx_identity(m_vec); mtx_identity(m_tex);
    clip_dirty = 1;
    cur_bank = 0; cur_vram = vram_bank_v; cur_pram = pram;
}

/* ---------------------------------------------------------------- snapshots (snapshot.h)
 * The engine's state and the polygons collected since the last SWAP_BUFFERS (the next picture). The picture being shown, the list
 * latched for it and the wide-screen copy of the polygons are not part of it: gx_after_load() leaves the 3D layer out for the
 * first frame, the game's next picture is made from the polygons saved here. */
#include "snapshot.h"
static void hpoly_snap(Snap* s, HPoly* h, Vtx* base, u32 nv) {
    int32_t idx[10];
    if (!s->loading) for (int k = 0; k < 10; k++) idx[k] = h->v[k] >= base && h->v[k] < base + nv ? (int32_t)(h->v[k] - base) : -1;
    snap_bytes(s, idx, sizeof idx);
    SNAP(s, h->n); snap_bytes(s, h->z, sizeof h->z); snap_bytes(s, h->w, sizeof h->w);
    SNAP(s, h->wbuf); SNAP(s, h->attr); SNAP(s, h->texparam); SNAP(s, h->texpal);
    SNAP(s, h->degenerate); SNAP(s, h->facing); SNAP(s, h->translucent); SNAP(s, h->shadowmask); SNAP(s, h->shadow);
    SNAP(s, h->vtop); SNAP(s, h->vbot); SNAP(s, h->ytop); SNAP(s, h->ybot); SNAP(s, h->xtop); SNAP(s, h->xbot);
    SNAP(s, h->sortkey); SNAP(s, h->hidden); SNAP(s, h->ui_moved); SNAP(s, h->ui_dy);
    SNAP_OK(s, h->n >= 3 && h->n <= 10 && h->vtop < h->n && h->vbot < h->n && h->ytop >= 0 && h->ytop <= 255 && h->ybot >= 0 && h->ybot <= 255 && h->xtop >= 0 && h->xtop <= 511 && h->xbot >= 0 && h->xbot <= 511);
    if (s->loading) for (int k = 0; k < 10; k++) {
        SNAP_OK(s, k >= (int)h->n || (idx[k] >= 0 && (u32)idx[k] < nv));
        h->v[k] = idx[k] >= 0 && (u32)idx[k] < nv ? base + idx[k] : NULL;
    }
}
void gx_snap(Snap* s) {
    snap_bytes(s, m_proj, sizeof m_proj); snap_bytes(s, m_pos, sizeof m_pos); snap_bytes(s, m_vec, sizeof m_vec); snap_bytes(s, m_tex, sizeof m_tex);
    snap_bytes(s, m_clip, sizeof m_clip); snap_bytes(s, st_proj, sizeof st_proj); snap_bytes(s, st_pos, sizeof st_pos); snap_bytes(s, st_vec, sizeof st_vec);
    snap_bytes(s, st_tex, sizeof st_tex); SNAP(s, sp_proj); SNAP(s, sp_pos); SNAP(s, sp_tex);
    SNAP(s, clip_dirty); SNAP(s, mtx_mode); SNAP(s, gxstat);
    SNAP(s, poly_mode); SNAP(s, poly_attr); SNAP(s, cur_poly_attr); SNAP(s, tex_param); SNAP(s, tex_pal);
    SNAP(s, cur_vtx); SNAP(s, vtx_color); SNAP(s, tex_coords); SNAP(s, raw_tex); SNAP(s, normal); SNAP(s, light_dir); SNAP(s, spec_recip); SNAP(s, light_col);
    SNAP(s, mat_dif); SNAP(s, mat_amb); SNAP(s, mat_spe); SNAP(s, mat_emi); SNAP(s, use_shine); snap_bytes(s, shine_table, sizeof shine_table);
    SNAP(s, viewport); SNAP(s, postest); SNAP(s, vectest); snap_bytes(s, tmp_vtx, sizeof tmp_vtx);
    SNAP(s, vtx_num); SNAP(s, vtx_in_poly); SNAP(s, consecutive); SNAP(s, n_opaque); SNAP(s, flush_request); SNAP(s, flush_attr);
    SNAP(s, r_disp); SNAP(s, r_clear1); SNAP(s, r_clear2); SNAP(s, r_fogcolor); SNAP(s, r_fogoffset); SNAP(s, r_fogshift); SNAP(s, r_alpharef);
    SNAP(s, r_toon); SNAP(s, r_edge); SNAP(s, r_fogtab);
    SNAP(s, fifo_cmds); SNAP(s, fifo_ncmd); SNAP(s, fifo_idx); snap_bytes(s, fifo_params, sizeof fifo_params); SNAP(s, fifo_np);
    SNAP(s, port_cmd); snap_bytes(s, port_params, sizeof port_params); SNAP(s, port_np);
    SNAP_OK(s, sp_proj >= 0 && sp_proj <= 1 && sp_pos >= 0 && sp_pos <= 63 && sp_tex >= 0 && sp_tex <= 1);
    SNAP_OK(s, fifo_ncmd >= 0 && fifo_ncmd <= 4 && fifo_idx >= 0 && fifo_idx <= 4 && fifo_np >= 0 && fifo_np < 32 && port_np >= 0 && port_np < 32);
    SNAP_OK(s, vtx_in_poly < 4 && poly_mode <= 3 && vtx_in_poly < ((poly_mode & 1) ? 4u : 3u) && (mtx_mode & ~3u) == 0 && flush_request <= 1 && flush_attr <= 3);
    /* the polygons of the picture being collected: the part of the current bank that is in use */
    u32 nv = n_vtx, np = n_poly, bank = cur_bank; int32_t strip = -1;
    if (!s->loading && last_strip && last_strip >= cur_pram && last_strip < cur_pram + np) strip = (int32_t)(last_strip - cur_pram);
    SNAP(s, nv); SNAP(s, np); SNAP(s, bank); SNAP(s, strip);
    SNAP_OK(s, nv <= VTX_MAX && np <= POLY_MAX && bank <= 1 && strip >= -1 && strip < (int32_t)np + (np == 0));
    if (s->err) return;
    Vtx* vb = &vram_bank_v[bank ? VTX_MAX : 0]; HPoly* pb = &pram[bank ? POLY_MAX : 0];
    if (s->loading) { cur_bank = bank; cur_vram = vb; cur_pram = pb; n_vtx = nv; n_poly = np; last_strip = strip >= 0 && (u32)strip < np ? pb + strip : NULL; }
    snap_bytes(s, vb, nv * sizeof(Vtx));
    for (u32 i = 0; i < nv; i++) SNAP_OK(s, vb[i].fpos[0] >= 0 && vb[i].fpos[0] <= 0x1FF && vb[i].fpos[1] >= 0 && vb[i].fpos[1] <= 0xFF &&
                                             vb[i].hpos[0] >= 0 && vb[i].hpos[0] <= 0x1FFF && vb[i].hpos[1] >= 0 && vb[i].hpos[1] <= 0xFFF);
    for (u32 i = 0; i < np && !s->err; i++) hpoly_snap(s, &pb[i], vb, nv);
    if (s->loading) { n_opaque = 0; for (u32 i = 0; i < np; i++) if (!pb[i].translucent) n_opaque++; }   /* (made again from the polygons: it indexes them) */
}
void gx_after_load(void) {
    g_3d_have_frame = 0;                       /* the picture shown was the old one's: none until the game's next SWAP_BUFFERS */
    g_3d_present = 0; g_gl_pending = 0; g_render_pending = 0; g_soft_cap = 0;
    render_n = 0; n_tagtex = 0; tag_q = 0; tag_count = 0; g_gx_tag = 0;
    n_wpoly = n_wvtx = 0; wrender_n = 0; n_wopaque = 0; w_frame_side = -1; g_ui_nrect = 0;
    wcur_pram = &wpram[wbank ? WPOLY_MAX : 0]; wcur_vram = &wvram[wbank ? WVTX_MAX : 0];
}
