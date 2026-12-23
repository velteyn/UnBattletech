/* BattleTech CHI C recreation - framebuffer + EGA world-map render slices.
 * 18EF/245C/24D7 decoded from UNBTECH_207F.asm and UNBTECH_1F3D.asm; see
 * render.h and docs/engine/viewport.md for the verified model. */
#include "render.h"

#include <stdio.h>
#include <string.h>

u8 g_fb[SCREEN_N];

void render_clear(u8 color)
{
    memset(g_fb, color & 0x0F, sizeof g_fb);
}

int render_save_ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_N; i++) {
        u8 c = g_fb[i] & 0x0F;
        u8 px[3] = { EGA_PALETTE[c][0], EGA_PALETTE[c][1], EGA_PALETTE[c][2] };
        if (fwrite(px, 1, 3, f) != 3) { fclose(f); return -1; }
    }
    fclose(f);
    return 0;
}

/* --- 207F:18EF world-map composer (EGA path, tB764 == 2) --------------- */

typedef struct {
    u8 (*dst)[RENDER_PLANE_BYTES];       /* AC00 */
    const u8 (*src)[RENDER_PLANE_BYTES]; /* A400 */
    RenderWorldStats *stats;
} WorldCtx;

/* One CPU byte write inside 18EF.  18EF sets GC[5]=2 (write mode 2) and
 * GC[8]=0 (bit mask 0): the write stores the four latches, and the latches
 * were loaded by the immediately preceding read from A400.  Net effect per
 * movsb: a 4-plane byte copy A400[src] -> AC00[dst]. */
static void world_copy4(WorldCtx *c, unsigned dst, unsigned src)
{
    int p;
    for (p = 0; p < 4; p++)
        c->dst[p][dst] = c->src[p][src];
    if (c->stats != NULL)
        c->stats->bytes++;
}

/* 207F:1C83 (called from 1AA8): 1 B/row, source stride 2, dest stride 0x28. */
static void world_paint_1c83(WorldCtx *c, unsigned di, unsigned src, int rows)
{
    while (rows-- > 0) {
        world_copy4(c, di, src);
        src = (src + 2) & 0xFFFF;
        di = (di + RENDER_ROW_BYTES) & 0xFFFF;
    }
}

/* 207F:1BDF (called from 1ACE): 8 rows, 2 B/row. */
static void world_paint_1bdf(WorldCtx *c, unsigned di, unsigned src)
{
    int r;
    for (r = 0; r < 8; r++) {
        world_copy4(c, di, src);
        world_copy4(c, (di + 1) & 0xFFFF, (src + 1) & 0xFFFF);
        src = (src + 2) & 0xFFFF;
        di = (di + RENDER_ROW_BYTES) & 0xFFFF;
    }
}

/* 207F:1B71 (called from 1AF4): 16 rows (8 when A44F), 2 B/row. */
static void world_paint_1b71(WorldCtx *c, unsigned di, unsigned src, int rows)
{
    while (rows-- > 0) {
        world_copy4(c, di, src);
        world_copy4(c, (di + 1) & 0xFFFF, (src + 1) & 0xFFFF);
        src = (src + 2) & 0xFFFF;
        di = (di + RENDER_ROW_BYTES) & 0xFFFF;
    }
}

/* 207F:1AA8 -> 1C83 wrapper.  DI is saved/restored by the wrapper (push di /
 * pop di), so the caller's DI only advances by A452/A452>>1. */
static void world_side(WorldCtx *c, unsigned di, u8 prop,
                       int a44f, int a450, int a451)
{
    unsigned src = (unsigned)prop * 32u;
    int rows = a44f ? 8 : 16;
    if (a451)
        src += 0x10;
    if (!a450)
        src += 1;
    if (c->stats != NULL)
        c->stats->side++;
    world_paint_1c83(c, di, src, rows);
}

/* 207F:1ACE -> 1BDF wrapper. */
static void world_top(WorldCtx *c, unsigned di, u8 prop)
{
    if (c->stats != NULL)
        c->stats->top++;
    world_paint_1bdf(c, di, (unsigned)prop * 32u + 0x10u);
}

/* 207F:1AF4 -> 1B71 wrapper. */
static void world_body(WorldCtx *c, unsigned di, u8 prop, int a44f)
{
    if (c->stats != NULL)
        c->stats->body++;
    world_paint_1b71(c, di, (unsigned)prop * 32u, a44f ? 8 : 16);
}

void render_world_compose_stats(u8 ac00[4][RENDER_PLANE_BYTES],
                                const u8 a400[4][RENDER_PLANE_BYTES],
                                const u8 prop_window[RENDER_PROP_WINDOW],
                                u16 cursor_x, u16 cursor_y,
                                RenderWorldStats *stats)
{
    WorldCtx c;
    unsigned di = RENDER_MAP_X;       /* 18EF: DI=0x0D */
    unsigned bx;                     /* property window index */
    unsigned xt, yt, base;
    int a44f, a450, a451;
    int rows;

    if (stats != NULL)
        memset(stats, 0, sizeof *stats);
    if (ac00 == NULL || a400 == NULL || prop_window == NULL)
        return;
    c.dst = ac00;
    c.src = a400;
    c.stats = stats;

    /* 18EF 0x1959: xt=((x>>1)&7)+2, yt=((y>>1)&7)+2, [09ED]=xt+yt*24;
     * bx = base + 0x7AD (property window). */
    yt = (unsigned)((((unsigned)cursor_y & 0xFFu) >> 1) & 7u) + 2u;
    xt = (unsigned)((((unsigned)cursor_x & 0xFFu) >> 1) & 7u) + 2u;
    base = xt + yt * 24u;
    bx = base;
    a44f = 0;

    /* Top 8-px partial row: only when cursor Y is odd. */
    if ((cursor_y & 1u) != 0) {
        if ((cursor_x & 1u) != 0) {
            a450 = 0;
            a44f = 1;
            a451 = 1;
            world_side(&c, di, prop_window[bx], a44f, a450, a451);
            bx++;
            di = (di + 1) & 0xFFFF;   /* A452>>1 */
        }
        for (rows = 13; rows > 0; rows--) {
            world_top(&c, di, prop_window[bx]);
            di = (di + 2) & 0xFFFF;   /* A452 */
            bx++;
        }
        if ((cursor_x & 1u) == 0) {
            a450 = 1;
            a44f = 1;
            a451 = 1;
            world_side(&c, di, prop_window[bx], a44f, a450, a451);
            di = (di + 1) & 0xFFFF;
            bx++;
        }
        bx += 0x0A;
        di = (di + 0x125) & 0xFFFF;   /* A456 */
    }

    /* 12 full body rows (A458 = 0x0C). */
    a44f = 0;
    a450 = 0;
    a451 = 0;
    for (rows = 0x0C; rows > 0; rows--) {
        if ((cursor_x & 1u) != 0) {
            a450 = 0;
            world_side(&c, di, prop_window[bx], a44f, a450, a451);
            bx++;
            di = (di + 1) & 0xFFFF;
        }
        {
            int k;
            for (k = 13; k > 0; k--) {
                world_body(&c, di, prop_window[bx], a44f);
                di = (di + 2) & 0xFFFF;
                bx++;
            }
        }
        if ((cursor_x & 1u) == 0) {
            a450 = 1;
            world_side(&c, di, prop_window[bx], a44f, a450, a451);
            bx++;
            di = (di + 1) & 0xFFFF;
        }
        bx += 0x0A;
        di = (di + 0x265) & 0xFFFF;   /* A454 */
    }

    /* Bottom 8-px partial row: only when cursor Y is even (A44F=1 halves
     * 1B71 to 8 rows). */
    if ((cursor_y & 1u) == 0) {
        a44f = 1;
        if ((cursor_x & 1u) != 0) {
            a450 = 0;
            world_side(&c, di, prop_window[bx], a44f, a450, a451);
            bx++;
            di = (di + 1) & 0xFFFF;
        }
        {
            int k;
            for (k = 13; k > 0; k--) {
                world_body(&c, di, prop_window[bx], a44f);
                di = (di + 2) & 0xFFFF;
                bx++;
            }
        }
        if ((cursor_x & 1u) == 0) {
            a450 = 1;
            world_side(&c, di, prop_window[bx], a44f, a450, a451);
        }
    }
    if (stats != NULL)
        stats->calls = stats->side + stats->top + stats->body;
}

void render_world_compose(u8 ac00[4][RENDER_PLANE_BYTES],
                          const u8 a400[4][RENDER_PLANE_BYTES],
                          const u8 prop_window[RENDER_PROP_WINDOW],
                          u16 cursor_x, u16 cursor_y)
{
    render_world_compose_stats(ac00, a400, prop_window, cursor_x, cursor_y, NULL);
}

/* --- 1F3D:06C3 adapter-2 commit (245C -> 24D7) ------------------------- */

void render_world_commit(u8 a000[4][RENDER_PLANE_BYTES],
                         const u8 ac00[4][RENDER_PLANE_BYTES])
{
    unsigned x = RENDER_MAP_X;   /* B792 source X */
    unsigned y = 0;              /* B794 source Y */
    unsigned w = RENDER_MAP_W;   /* B79A width */
    unsigned h = RENDER_MAP_ROWS;/* B79C height */
    unsigned r, k;
    int p;

    if (a000 == NULL || ac00 == NULL)
        return;
    /* 24D7 mode-2 clamps: w = 0x28-x when x+w >= 0x29, h = 0xC8-y when
     * y+h >= 0xC9, then skips when x >= 0x28 or y >= 0xC8.  With the 06C3
     * arguments (x=0x0D,w=0x1B -> 0x28; y=0,h=200 -> 0xC8) nothing clamps. */
    if (x + w >= 0x29)
        w = 0x28 - x;
    if (y + h >= 0xC9)
        h = 0xC8 - y;
    if (x >= 0x28 || y >= 0xC8)
        return;
    /* GC[5]=1 (write mode 1): each source read loads the four latches and
     * each write stores them - an exact 4-plane rectangle copy. */
    for (r = 0; r < h; r++) {
        unsigned row = (y + r) * RENDER_ROW_BYTES;
        for (k = 0; k < w; k++) {
            for (p = 0; p < 4; p++)
                a000[p][row + x + k] = ac00[p][row + x + k];
        }
    }
}

/* --- planar -> chunky -------------------------------------------------- */

void render_planar_to_chunky(u8 fb[SCREEN_N],
                             const u8 a000[4][RENDER_PLANE_BYTES])
{
    int y, x, p;
    if (fb == NULL || a000 == NULL)
        return;
    for (y = 0; y < SCREEN_H; y++) {
        for (x = 0; x < SCREEN_W; x++) {
            unsigned o = (unsigned)y * RENDER_ROW_BYTES + (unsigned)(x >> 3);
            u8 bit = (u8)(7 - (x & 7));
            u8 v = 0;
            for (p = 0; p < 4; p++)
                v |= (u8)(((a000[p][o] >> bit) & 1u) << p);
            fb[y * SCREEN_W + x] = v;
        }
    }
}

/* --- World render W1a: ICN load chain + 0260 nibble -> 4-plane expander --- */

/* 207F:0260.  Per loop: 4 source bytes; masks 0x80/0x40 (byte 0 high/low),
 * 0x20/0x10 (byte 1), 0x08/0x04 (byte 2), 0x02/0x01 (byte 3); plane data =
 * the low nibble of the written value (write mode 2 takes data bits 0..3). */
void render_expand_0260(const u8 nibble[ASSET_FULL],
                        u8 planes[4][RENDER_PLANE_BYTES])
{
    unsigned di;
    if (nibble == NULL || planes == NULL)
        return;
    for (di = 0; di < 0x1F40u; di++) {
        const u8 *s = nibble + (size_t)di * 4u;
        u8 px[8];
        int k, p, q;
        for (k = 0; k < 4; k++) {
            px[2 * k] = (u8)(s[k] >> 4);
            px[2 * k + 1] = (u8)(s[k] & 0x0Fu);
        }
        for (p = 0; p < 4; p++) {
            u8 v = 0;
            for (q = 0; q < 8; q++)
                if (((px[q] >> p) & 1u) != 0)
                    v |= (u8)(0x80u >> q);
            planes[p][di] = v;
        }
    }
}

int render_icn_load(const u8 *raw, size_t raw_len, u8 nibble_out[ASSET_FULL])
{
    size_t prefix;
    if (raw == NULL || nibble_out == NULL)
        return 0;
    memset(nibble_out, 0, ASSET_FULL);
    if (raw_len < 3)
        return 0;   /* length prefix + format byte */
    prefix = (size_t)raw[0] | ((size_t)raw[1] << 8);
    if (prefix < 1 || prefix > raw_len - 2)
        return 0;   /* 063B reads exactly `prefix` bytes at raw[2:] */
    if (raw[2] == 1) {
        (void)decode_row_major_22f8(raw + 3, prefix - 1, nibble_out);
        return 1;
    }
    if (raw[2] == 2) {
        (void)decode_col_major_2368(raw + 3, prefix - 1, nibble_out);
        return 1;
    }
    return 0;
}

int render_a400_from_icn(const u8 *raw, size_t raw_len,
                         u8 planes[4][RENDER_PLANE_BYTES])
{
    u8 nibble[ASSET_FULL];
    if (planes == NULL)
        return 0;
    if (!render_icn_load(raw, raw_len, nibble))
        return 0;
    render_expand_0260(nibble, planes);
    return 1;
}

/* --- M2.2 whole world-map frame ---------------------------------------- */

void render_world_paint(u8 fb[SCREEN_N],
                        u8 seg[MAP_WINDOW_SEG_BYTES], size_t seg_len,
                        const u8 a400[4][RENDER_PLANE_BYTES],
                        u16 cursor_x, u16 cursor_y)
{
    render_world_paint_overlay(fb, seg, seg_len, a400, cursor_x, cursor_y,
                               NULL, NULL);
}

void render_world_paint_overlay(u8 fb[SCREEN_N],
                                u8 seg[MAP_WINDOW_SEG_BYTES], size_t seg_len,
                                const u8 a400[4][RENDER_PLANE_BYTES],
                                u16 cursor_x, u16 cursor_y,
                                RenderOverlayFn overlay, void *user)
{
    static u8 ac00[4][RENDER_PLANE_BYTES];
    static u8 a000[4][RENDER_PLANE_BYTES];

    if (fb == NULL || seg == NULL || a400 == NULL)
        return;
    map_window_rebuild_1314(seg, seg_len, cursor_x, cursor_y);
    render_world_compose(ac00, a400, seg + MAP_WINDOW_PROP_OFF,
                         cursor_x, cursor_y);
    /* 0800:051B (which itself calls 2A93 first) paints into the same AC00
     * composition before the 06C3 commit (docs/engine/viewport.md order). */
    if (overlay != NULL)
        overlay(ac00, user);
    memset(a000, 0, sizeof a000);
    render_world_commit(a000, ac00);
    render_planar_to_chunky(fb, a000);
}
