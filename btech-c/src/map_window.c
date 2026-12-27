/* BattleTech CHI C recreation - 1DE9 map-window core (207F:13D9/1314/1DF8).
 * Ported from the verified battle.c slice; the arithmetic keeps the
 * original's 8/16-bit truncations (types.h note: the original is MS C 5.0
 * with 16-bit int).  All segment offsets wrap at 0x10000. */
#include "map_window.h"

/* MAP_WINDOW_EMBEDDED is defined by battle.c for the private copy it embeds
 * (the combat differential helper gates link battle.c + combat.c only).
 * The embedded copy has internal linkage; the normal build links the
 * external definitions from this TU. */
#ifdef MAP_WINDOW_EMBEDDED
#define MW_LINK static inline
#else
#define MW_LINK
#endif

typedef struct {
    u8 *data;
    size_t len;   /* clamped to MAP_WINDOW_SEG_BYTES */
} MapSeg;

static MapSeg map_seg(u8 *seg, size_t seg_len)
{
    MapSeg s;
    s.data = seg;
    s.len = seg_len;
    if (s.len > MAP_WINDOW_SEG_BYTES)
        s.len = MAP_WINDOW_SEG_BYTES;
    return s;
}

/* 16-bit space read: out-of-range reads return 0 (C guard; the original
 * has no bounds check). */
static u8 map_rd(const MapSeg *s, u16 addr)
{
    if (s->data != NULL && (size_t)addr < s->len)
        return s->data[addr];
    return 0;
}

static void map_wr(MapSeg *s, u16 addr, u8 v)
{
    if (s->data != NULL && (size_t)addr < s->len)
        s->data[addr] = v;
}

/* Word store in the original's little-endian order, byte-guarded. */
static void map_wr16(MapSeg *s, u16 addr, u16 v)
{
    map_wr(s, addr, (u8)(v & 0xFF));
    map_wr(s, (u16)(addr + 1), (u8)((v >> 8) & 0xFF));
}

/* 207F:13D9. */
MW_LINK u8 map_window_13d9(u8 *seg, size_t seg_len, u16 *di_io, u8 al, u8 bl)
{
    MapSeg s = map_seg(seg, seg_len);
    u16 si = 0x424;
    u8 cl = (u8)(bl + al);
    u8 ch = cl;
    u8 dl, g1, g2, blv;
    u16 dx, di;
    int r, c;

    if (di_io == NULL)
        return 0;
    di = *di_io;

    map_wr(&s, 0x273, (u8)(cl & 3));
    map_wr(&s, 0x272, (u8)(((u16)ch << 2) & 0x10));
    si = (u16)(si + (((u16)bl << 3) & 0xFF)); /* dl = bl<<3, 8-bit */
    if (bl == 0xFF)
        si = 0x39C;
    if (bl == 8)
        si = 0x4E4;
    dl = al;
    if (al == 0xFF) {
        dl = 7;
        si = (u16)(si - 0x40);
    }
    if (al == 8) {
        dl = 0;
        si = (u16)(si + 0x40);
    }
    si = (u16)(si + dl);
    g1 = map_rd(&s, si);
    map_wr(&s, 0x2C9, g1);
    dx = (u16)(((u16)g1 << 8) >> 2);   /* grid1 * 64 */
    g2 = map_rd(&s, (u16)(si + 0x240));
    map_wr(&s, 0x2CA, g2);

    si = 0x0C1D;
    blv = g2;
    if (!(g2 & 0x80)) {
        if (blv != 0) {
            if (blv == 0x10) {
                blv = 0x70;
            } else {
                blv = (u8)(blv - 0x10);
                if (blv >= 0x31)
                    blv = 0x30;
            }
        }
        if (map_rd(&s, 0x273) != 0) {
            if (map_rd(&s, 0x273) == 2) {
                u16 d = 0x20DD + 7;
                u16 sp = (u16)(si + (((u16)map_rd(&s, (u16)(0x211D + g1)) << 8) >> 2));
                for (r = 0; r < 8; r++) {
                    for (c = 0; c < 8; c++) {
                        u8 b = map_rd(&s, sp++);
                        if (b < 0x40)
                            b = map_rd(&s, (u16)(0x211D + b));
                        map_wr(&s, d, b);
                        d--;
                    }
                    d = (u16)(d + 0x10);
                }
            } else if (map_rd(&s, 0x273) == 1) {
                u16 d = 0x20DD + 0x38;
                u16 sp = (u16)(si + (((u16)map_rd(&s, (u16)(0x213D + g1)) << 8) >> 2));
                for (r = 0; r < 8; r++) {
                    for (c = 0; c < 8; c++) {
                        u8 b = map_rd(&s, sp++);
                        if (b < 0x40)
                            b = map_rd(&s, (u16)(0x213D + b));
                        map_wr(&s, d, b);
                        d++;
                    }
                    d = (u16)(d - 0x10);
                }
            } else if (map_rd(&s, 0x273) == 3) {
                u16 d = 0x20DD + 0x3F;
                u8 b1 = map_rd(&s, (u16)(0x213D + g1));
                u16 sp = (u16)(si + (((u16)map_rd(&s, (u16)(0x211D + b1)) << 8) >> 2));
                for (r = 0; r < 8; r++) {
                    for (c = 0; c < 8; c++) {
                        u8 b = map_rd(&s, sp++);
                        if (b < 0x40) {
                            b = map_rd(&s, (u16)(0x213D + b));
                            b = map_rd(&s, (u16)(0x211D + b));
                        }
                        map_wr(&s, d, b);
                        d--;
                    }
                }
            }
            si = 0x20DD;
            dx = 0;
        }
    }
    si = (u16)(si + dx);

    if (blv & 0x80) {
        u16 sp = si;
        for (r = 0; r < 8; r++) {
            for (c = 0; c < 8; c++)
                map_wr(&s, (u16)(di + c), map_rd(&s, (u16)(sp + c)));
            sp = (u16)(sp + 8);
            di = (u16)(di + 0x18);
        }
    } else if (blv == 0x70) {
        u16 sp = 0x209D;
        for (r = 0; r < 8; r++) {
            for (c = 0; c < 8; c++)
                map_wr(&s, (u16)(di + c), map_rd(&s, (u16)(sp + c)));
            sp = (u16)(sp + 8);
            di = (u16)(di + 0x18);
        }
    } else {
        for (r = 0; r < 8; r++) {
            for (c = 0; c < 8; c++) {
                u8 a = map_rd(&s, si++);
                if (a < 0x40)
                    a = (u8)((a & 0x0F) + blv);
                map_wr(&s, di, a);
                di = (u16)(di + 1);
            }
            di = (u16)(di + 0x10);
        }
    }
    di = (u16)(di - 0xB8);
    *di_io = di;
    return (u8)(map_rd(&s, 0x2C9) | map_rd(&s, 0x2CA));
}

/* 207F:1314. */
MW_LINK void map_window_rebuild_1314(u8 *seg, size_t seg_len, u16 cursor_x, u16 cursor_y)
{
    MapSeg s = map_seg(seg, seg_len);
    u16 di = MAP_WINDOW_PROP_OFF;
    u8 al = (u8)((cursor_x & 0xFF) >> 4);
    u8 bl = (u8)((cursor_y & 0xFF) >> 4);
    int row, col, k = 0;

    map_wr(&s, 0x2CF, (u8)(cursor_x & 0xFF));
    map_wr(&s, 0x2D0, (u8)((cursor_x >> 8) & 0xFF));
    map_wr(&s, 0x2D1, (u8)(cursor_y & 0xFF));
    map_wr(&s, 0x2D2, (u8)((cursor_y >> 8) & 0xFF));
    map_wr(&s, 0x2CD, al);
    map_wr(&s, 0x2CE, bl);
    for (row = 0; row < 3; row++) {
        for (col = 0; col < 3; col++) {
            u8 ret = map_window_13d9(s.data, s.len, &di,
                                     (u8)(al + col - 1), (u8)(bl + row - 1));
            map_wr(&s, (u16)(0x7A4 + k), ret);
            k++;
            if (col == 2 && row < 2)
                di = (u16)(di + 0xA8);
        }
    }
}

MW_LINK MapWindowBase map_window_base_calc(u16 cursor_x, u16 cursor_y)
{
    MapWindowBase w;
    w.xt = (u16)((((cursor_x & 0xFF) >> 1) & 7) + 2);
    w.yt = (u16)((((cursor_y & 0xFF) >> 1) & 7) + 2);
    w.row = (u16)(w.yt * 24);
    w.base = (u16)(w.xt + w.row);
    return w;
}

/* 207F:1DF8: [09F1] first, then [09EF], then [09ED] (original order). */
MW_LINK void map_window_base_1df8(u8 *seg, size_t seg_len, u16 cursor_x, u16 cursor_y)
{
    MapSeg s = map_seg(seg, seg_len);
    MapWindowBase w = map_window_base_calc(cursor_x, cursor_y);
    map_wr16(&s, MAP_WINDOW_ROW_OFF, w.row);
    map_wr16(&s, MAP_WINDOW_COL_OFF, w.xt);
    map_wr16(&s, MAP_WINDOW_BASE_OFF, w.base);
}

/* --- M2.1 block-grid derivation ------------------------------------------
 * 207F:104E/0BFB/0D07/0D79/0DF8 and 207F:1886/11BB, decoded from
 * UNBTECH_207F.asm (Reko) and byte-checked against the EXE at file
 * 0x1BBF0 + offset (207F pseudo-segment base; 0x1C7EB = 0BFB, 0x1C8F7 =
 * 0D07, 0x1C969 = 0D79, 0x1C9E8 = 0DF8, 0x1CEAA = 11BB).  Every access
 * keeps the original 16-bit offset wrap; the whole state lives in the
 * caller's 64K segment (no hidden globals).
 */

/* Dither read (0D07/0D79/0DF8): index = WORD at 0x9F9, table at 0x9FB,
 * then `inc byte [09F9]` (only the low byte increments).  A nonzero high
 * index byte would read past the 256-byte table - that state is not
 * derivable from shipped data and stays OPEN (viewport.md). */
MW_LINK u8 mw_dither_next(MapSeg *s)
{
    u16 idx = (u16)(map_rd(s, MAP_WINDOW_DITHER_IDX) |
                   ((u16)map_rd(s, (u16)(MAP_WINDOW_DITHER_IDX + 1)) << 8));
    u8 v = map_rd(s, (u16)(MAP_WINDOW_DITHER_OFF + idx));
    map_wr(s, MAP_WINDOW_DITHER_IDX,
           (u8)(map_rd(s, MAP_WINDOW_DITHER_IDX) + 1));
    return v;
}

/* Shared 0D07 (style 0, limit distance 1) / 0D79 (style 1, limit 9) edge
 * subdivision.  si is the LIFO pair-list pointer (starts at 0x27B). */
MW_LINK void mw_edge_subdiv(MapSeg *s, u16 di, u16 si, int style)
{
    u8 limit = style == 0 ? 1 : 9;
    for (;;) {
        u8 dh, dl, al, ch, cl, bl, ah;
        u16 dx;
        if (si == 0x279)
            return;
        si = (u16)(si - 2);
        dh = map_rd(s, si);
        dl = map_rd(s, (u16)(si + 1));
        al = (u8)(dl - dh);
        if (al == limit)
            continue;
        ch = map_rd(s, (u16)(dh + di));
        cl = map_rd(s, (u16)(dl + di));
        al >>= 1;
        bl = (u8)(al + dh);
        map_wr(s, si, dh);
        map_wr(s, (u16)(si + 1), bl);
        map_wr(s, (u16)(si + 2), bl);
        map_wr(s, (u16)(si + 3), dl);
        si = (u16)(si + 4);
        ah = map_rd(s, (u16)(bl + di));
        if (ah != 0xFF)
            continue;
        dx = (u16)(ch + cl);          /* dx = left + right (ch/cl saved) */
        dl = (u8)(dx >> 1);           /* average */
        ah = mw_dither_next(s);
        if (style == 0) {
            cl = (u8)(al << 1);
            ch = cl;
            cl = (u8)(cl << 1);
            cl--;
            cl &= ah;
            cl = (u8)(cl - ch);
            dl = (u8)(dl + cl);
        } else {
            u8 dhh = al >> 3;
            if (dhh == 9)
                dhh--;
            dhh <<= 1;
            ch = dhh;
            dhh <<= 1;
            dhh--;
            dhh &= ah;
            dhh = (u8)(dhh - ch);
            dl = (u8)(dl + dhh);
        }
        if (dl >= 0x80)
            dl = 0;
        map_wr(s, (u16)(bl + di), dl);
    }
}

/* 207F:0DF8 - diamond/quad refinement.  The chunk at [si-4..si-1] is a
 * quad [a,b,c,d]; a distance-1 quad is simply popped (no pointer advance),
 * otherwise the quad is subdivided: the 16-byte 4x4 diamond is written back
 * and the pointer advances by 0x10.  The walk ends when the list is empty
 * (si == 0x279 again), exactly like the original. */
MW_LINK void mw_interior_subdiv(MapSeg *s, u16 di)
{
    u16 si = 0x27D;
    map_wr(s, 0x279, 0);
    map_wr(s, 0x27A, 8);
    map_wr(s, 0x27B, 0x48);
    map_wr(s, 0x27C, 0x50);
    for (;;) {
        u8 dh, dl, al, bl, ah, h, cl;
        u16 ax, dx;
        if (si == 0x279)
            return;
        si = (u16)(si - 4);
        dh = map_rd(s, si);
        dl = map_rd(s, (u16)(si + 1));
        if ((u8)(dl - dh) == 1)
            continue;
        dl = map_rd(s, (u16)(si + 3));
        ax = map_rd(s, (u16)(di + dh));
        ax = (u16)(ax + map_rd(s, (u16)(di + dl)));
        ax = (u16)(ax + map_rd(s, (u16)(di + map_rd(s, (u16)(si + 1)))));
        ax = (u16)(ax + map_rd(s, (u16)(di + map_rd(s, (u16)(si + 2)))));
        al = (u8)(ax >> 2);
        cl = (u8)(((u8)(dl - dh)) >> 1);
        bl = (u8)(cl + dh);
        ah = map_rd(s, (u16)(di + bl));
        if (ah == 0xFF)
            map_wr(s, (u16)(di + bl), al);
        map_wr(s, 0x272, dh);
        map_wr(s, 0x275, dl);
        map_wr(s, 0x276, bl);
        map_wr(s, 0x273, map_rd(s, (u16)(si + 1)));
        map_wr(s, 0x274, map_rd(s, (u16)(si + 2)));
        map_wr(s, si, dh);
        map_wr(s, (u16)(si + 3), bl);
        map_wr(s, (u16)(si + 6), bl);
        map_wr(s, (u16)(si + 9), bl);
        map_wr(s, (u16)(si + 0xC), bl);
        h = (u8)(((u8)(map_rd(s, 0x273) - dh)) >> 1);
        map_wr(s, 0x277, h);

        /* top midpoint */
        {
            u8 v = map_rd(s, (u16)(di + map_rd(s, 0x272)));
            map_wr(s, (u16)(si + 5), map_rd(s, 0x273));
            dx = (u16)(v + map_rd(s, (u16)(di + map_rd(s, 0x273))));
            dx >>= 1;
            v = (u8)dx;
            bl = (u8)(h + map_rd(s, 0x272));
            map_wr(s, (u16)(si + 1), bl);
            map_wr(s, (u16)(si + 4), bl);
            if (map_rd(s, (u16)(di + bl)) == 0xFF) {
                u8 dith = mw_dither_next(s);
                u8 cl2 = (u8)(h << 1);
                u8 ch2 = cl2;
                cl2 = (u8)(cl2 << 1);
                cl2--;
                cl2 &= dith;
                cl2 = (u8)(cl2 - ch2);
                v = (u8)(v + cl2);
                if (v >= 0x80)
                    v = 0;
                map_wr(s, (u16)(di + bl), v);
            }
        }
        /* right midpoint */
        {
            u8 v, cl3;
            cl3 = (u8)(((u8)(map_rd(s, 0x274) - map_rd(s, 0x272))) >> 1);
            map_wr(s, 0x278, cl3);
            v = map_rd(s, (u16)(di + map_rd(s, 0x272)));
            dx = (u16)(v + map_rd(s, (u16)(di + map_rd(s, 0x274))));
            dx >>= 1;
            v = (u8)dx;
            bl = (u8)(cl3 + map_rd(s, 0x272));
            map_wr(s, (u16)(si + 2), bl);
            map_wr(s, (u16)(si + 8), bl);
            if (map_rd(s, (u16)(di + bl)) == 0xFF) {
                u8 dith = mw_dither_next(s);
                u8 dhh = cl3 >> 3;
                if (dhh == 9)
                    dhh--;
                dhh <<= 1;
                u8 ch2 = dhh;
                dhh <<= 1;
                dhh--;
                dhh &= dith;
                dhh = (u8)(dhh - ch2);
                v = (u8)(v + dhh);
                if (v >= 0x80)
                    v = 0;
                map_wr(s, (u16)(di + bl), v);
            }
        }
        /* bottom midpoint */
        {
            u8 v;
            map_wr(s, (u16)(si + 0xA), map_rd(s, 0x274));
            v = map_rd(s, (u16)(di + map_rd(s, 0x274)));
            map_wr(s, (u16)(si + 0xF), map_rd(s, 0x275));
            dx = (u16)(v + map_rd(s, (u16)(di + map_rd(s, 0x275))));
            dx >>= 1;
            v = (u8)dx;
            bl = (u8)(map_rd(s, 0x277) + map_rd(s, 0x274));
            map_wr(s, (u16)(si + 0xB), bl);
            map_wr(s, (u16)(si + 0xE), bl);
            if (map_rd(s, (u16)(di + bl)) == 0xFF) {
                u8 dith = mw_dither_next(s);
                u8 cl2 = (u8)(map_rd(s, 0x277) << 1);
                u8 ch2 = cl2;
                cl2 = (u8)(cl2 << 1);
                cl2--;
                cl2 &= dith;
                cl2 = (u8)(cl2 - ch2);
                v = (u8)(v + cl2);
                if (v >= 0x80)
                    v = 0;
                map_wr(s, (u16)(di + bl), v);
            }
        }
        /* left midpoint */
        {
            u8 v;
            v = map_rd(s, (u16)(di + map_rd(s, 0x273)));
            dx = (u16)(v + map_rd(s, (u16)(di + map_rd(s, 0x275))));
            dx >>= 1;
            v = (u8)dx;
            bl = (u8)(map_rd(s, 0x278) + map_rd(s, 0x273));
            map_wr(s, (u16)(si + 7), bl);
            map_wr(s, (u16)(si + 0xD), bl);
            if (map_rd(s, (u16)(di + bl)) == 0xFF) {
                u8 dith = mw_dither_next(s);
                u8 dhh = map_rd(s, 0x278) >> 3;
                if (dhh == 9)
                    dhh--;
                dhh <<= 1;
                u8 ch2 = dhh;
                dhh <<= 1;
                dhh--;
                dhh &= dith;
                dhh = (u8)(dhh - ch2);
                v = (u8)(v + dhh);
                if (v >= 0x80)
                    v = 0;
                map_wr(s, (u16)(di + bl), v);
            }
        }
        si = (u16)(si + 0x10);
    }
}

/* 207F:0BFB - one 8x8 cell from the 4 staged corners. */
MW_LINK void map_window_0bfb(u8 *seg, size_t seg_len, u16 cell_off)
{
    MapSeg s = map_seg(seg, seg_len);
    u16 di = MAP_WINDOW_CORNER_OFF;
    u8 dh = map_rd(&s, di);
    u8 dl = map_rd(&s, (u16)(di + 8));
    u8 bh = map_rd(&s, (u16)(di + 0x48));
    u8 bl = map_rd(&s, (u16)(di + 0x50));
    int i, r, c;
    u16 si, d;

    for (i = 0; i < 0x50; i++)
        map_wr(&s, (u16)(di + i), 0xFF);
    map_wr(&s, di, dh);
    map_wr(&s, (u16)(di + 8), dl);
    map_wr(&s, (u16)(di + 0x48), bh);
    map_wr(&s, (u16)(di + 0x50), bl);

    /* top edge: [di] -> [di+8] */
    {
        u16 v = (u16)(dl + dh);
        map_wr(&s, 0x9F9, (u8)v);
        map_wr(&s, 0x9FA, (u8)(v >> 8));
    }
    map_wr(&s, 0x279, 0);
    map_wr(&s, 0x27A, 8);
    mw_edge_subdiv(&s, di, 0x27B, 0);

    /* bottom edge: [di+0x48] -> [di+0x50] */
    {
        u16 v = (u16)(map_rd(&s, (u16)(di + 0x48)) +
                      map_rd(&s, (u16)(di + 0x50)));
        map_wr(&s, 0x9F9, (u8)v);
        map_wr(&s, 0x9FA, (u8)(v >> 8));
    }
    map_wr(&s, 0x279, 0x48);
    map_wr(&s, 0x27A, 0x50);
    mw_edge_subdiv(&s, di, 0x27B, 0);

    /* left edge: [di] -> [di+0x48] */
    {
        u16 v = (u16)(map_rd(&s, di) + map_rd(&s, (u16)(di + 0x48)));
        map_wr(&s, 0x9F9, (u8)v);
        map_wr(&s, 0x9FA, (u8)(v >> 8));
    }
    map_wr(&s, 0x279, 0);
    map_wr(&s, 0x27A, 0x48);
    mw_edge_subdiv(&s, di, 0x27B, 1);

    /* right edge: [di+8] -> [di+0x50] */
    {
        u16 v = (u16)(map_rd(&s, (u16)(di + 8)) +
                      map_rd(&s, (u16)(di + 0x50)));
        map_wr(&s, 0x9F9, (u8)v);
        map_wr(&s, 0x9FA, (u8)(v >> 8));
    }
    map_wr(&s, 0x279, 8);
    map_wr(&s, 0x27A, 0x50);
    mw_edge_subdiv(&s, di, 0x27B, 1);

    mw_interior_subdiv(&s, di);

    /* Copy 9 rows x 8 bytes (stride 9 -> stride 8), keeping high nibbles. */
    si = di;
    d = cell_off;
    for (r = 0; r < 9; r++) {
        for (c = 0; c < 4; c++) {
            u16 v = (u16)(map_rd(&s, si) |
                          ((u16)map_rd(&s, (u16)(si + 1)) << 8));
            map_wr(&s, d, (u8)(v & 0xF0));
            map_wr(&s, (u16)(d + 1), (u8)((v >> 8) & 0xF0));
            si = (u16)(si + 2);
            d = (u16)(d + 2);
        }
        si = (u16)(si + 1);
    }
}

MW_LINK void map_window_104e_corners(u8 *seg, size_t seg_len, u16 w_arg,
                                     u8 out[16])
{
    MapSeg s = map_seg(seg, seg_len);
    int r, c;
    for (r = 0; r < 4; r++) {
        for (c = 0; c < 4; c++) {
            u16 a = (u16)(MAP_WINDOW_TILE_TYPES +
                          (u16)(w_arg - 0x11) +
                          (u16)(r * 0x10) + (u16)c);
            u8 v = map_rd(&s, a);
            if (out != NULL)
                out[r * 4 + c] = v;
        }
    }
}

MW_LINK void map_window_1886(u8 *seg, size_t seg_len);

/* 207F:18D8 - stage the four corners of one cell source index (si) into the
 * 0x2D3/0x2DB/0x31B/0x323 corner block. */
MW_LINK void mw_18d8(MapSeg *s, u16 si)
{
    map_wr(s, MAP_WINDOW_CORNER_OFF, map_rd(s, si));
    map_wr(s, (u16)(MAP_WINDOW_CORNER_OFF + 8), map_rd(s, (u16)(si + 1)));
    map_wr(s, (u16)(MAP_WINDOW_CORNER_OFF + 0x48), map_rd(s, (u16)(si + 0x10)));
    map_wr(s, (u16)(MAP_WINDOW_CORNER_OFF + 0x50), map_rd(s, (u16)(si + 0x11)));
}

MW_LINK void map_window_104e(u8 *seg, size_t seg_len, u16 w_arg)
{
    MapSeg s = map_seg(seg, seg_len);
    int k;
    for (k = 0; k < 9; k++) {
        int r = k / 3, c = k % 3;
        u16 bx = (u16)((u16)(w_arg - 0x11) + (u16)(r * 0x10) + (u16)c);
        mw_18d8(&s, (u16)(MAP_WINDOW_TILE_TYPES + bx));
        map_window_0bfb(seg, seg_len, (u16)(MAP_WINDOW_CELLS_OFF + 0x40u * (u16)k));
    }
    map_window_1886(seg, seg_len);
}

MW_LINK void map_window_stage_dither(u8 *seg, size_t seg_len,
                                     const u8 dither[256])
{
    MapSeg s = map_seg(seg, seg_len);
    int i;
    if (dither == NULL)
        return;
    for (i = 0; i < 256; i++)
        map_wr(&s, (u16)(MAP_WINDOW_DITHER_OFF + i), dither[i]);
}

/* 207F:12BA - first column of a row. */
MW_LINK u8 mw_11bb_col0(MapSeg *s, u16 si, u8 *bl)
{
    u8 al = map_rd(s, si);
    *bl = 0;
    if ((al & 0x80) != 0) {
        *bl = (u8)(al - 0x80);
        return al;
    }
    if (al == map_rd(s, (u16)(si - 0x39)))
        *bl |= 8;
    if (al == map_rd(s, (u16)(si + 1)))
        *bl |= 2;
    return al;
}

/* 207F:12D9 - last column of a row. */
MW_LINK u8 mw_11bb_col7(MapSeg *s, u16 si, u8 *bl)
{
    u8 al = map_rd(s, si);
    *bl = 0;
    if ((al & 0x80) != 0) {
        *bl = (u8)(al - 0x80);
        return al;
    }
    if (al == map_rd(s, (u16)(si - 1)))
        *bl |= 8;
    if (al == map_rd(s, (u16)(si + 0x39)))
        *bl |= 2;
    return al;
}

/* 207F:12F2 - vertical neighbours of a top/bottom edge cell. */
MW_LINK u8 mw_11bb_edge_v(MapSeg *s, u16 si, u8 *bl)
{
    u8 al = map_rd(s, si);
    if (al == map_rd(s, (u16)(si - 0x88)))
        *bl = (u8)(*bl + 1);
    if (al == map_rd(s, (u16)(si + 8)))
        *bl |= 4;
    return al;
}

/* 207F:1303 - vertical neighbours of a bottom-edge cell. */
MW_LINK u8 mw_11bb_edge_v2(MapSeg *s, u16 si, u8 *bl)
{
    u8 al = map_rd(s, si);
    if (al == map_rd(s, (u16)(si - 8)))
        *bl = (u8)(*bl + 1);
    if (al == map_rd(s, (u16)(si + 0x88)))
        *bl |= 4;
    return al;
}

/* 207F:11BB - 8x8 connection-byte transform. */
MW_LINK void map_window_11bb(u8 *seg, size_t seg_len, u16 src_off, u16 dst_off)
{
    MapSeg s = map_seg(seg, seg_len);
    u16 si = src_off, di = dst_off;
    u8 al, bl;
    int i, x;

    al = mw_11bb_col0(&s, si, &bl);
    if ((al & 0x80) == 0)
        (void)mw_11bb_edge_v(&s, si, &bl);
    map_wr(&s, di, bl); si++; di++;

    for (i = 0; i < 6; i++) {
        bl = 0;
        al = map_rd(&s, si);
        if ((al & 0x80) != 0) {
            bl = (u8)(al - 0x80);
            if (bl == 0) {
                (void)mw_11bb_edge_v(&s, si, &bl);
                if (al == map_rd(&s, (u16)(si - 1))) bl |= 8;
                if (al == map_rd(&s, (u16)(si + 1))) bl |= 2;
            }
        } else {
            (void)mw_11bb_edge_v(&s, si, &bl);
            if (al == map_rd(&s, (u16)(si - 1))) bl |= 8;
            if (al == map_rd(&s, (u16)(si + 1))) bl |= 2;
        }
        map_wr(&s, di, bl); si++; di++;
    }

    al = mw_11bb_col7(&s, si, &bl);
    if ((al & 0x80) == 0)
        (void)mw_11bb_edge_v(&s, si, &bl);
    map_wr(&s, di, bl); si++; di++;

    for (x = 0; x < 6; x++) {
        al = mw_11bb_col0(&s, si, &bl);
        if ((al & 0x80) == 0) {
            if (al == map_rd(&s, (u16)(si + 8))) bl |= 4;
            if (al == map_rd(&s, (u16)(si - 8))) bl++;
        }
        map_wr(&s, di, bl); si++; di++;
        for (i = 0; i < 6; i++) {
            bl = 0;
            al = map_rd(&s, si);
            if ((al & 0x80) != 0) {
                bl = (u8)(al - 0x80);
            } else {
                if (al == map_rd(&s, (u16)(si - 1))) bl |= 8;
                if (al == map_rd(&s, (u16)(si + 8))) bl |= 4;
                if (al == map_rd(&s, (u16)(si + 1))) bl |= 2;
                if (al == map_rd(&s, (u16)(si - 8))) bl++;
            }
            map_wr(&s, di, bl); si++; di++;
        }
        al = mw_11bb_col7(&s, si, &bl);
        if ((al & 0x80) == 0) {
            if (al == map_rd(&s, (u16)(si + 8))) bl |= 4;
            if (al == map_rd(&s, (u16)(si - 8))) bl++;
        }
        map_wr(&s, di, bl); si++; di++;
    }

    al = mw_11bb_col0(&s, si, &bl);
    if ((al & 0x80) == 0)
        (void)mw_11bb_edge_v2(&s, si, &bl);
    map_wr(&s, di, bl); si++; di++;

    for (i = 0; i < 6; i++) {
        bl = 0;
        al = map_rd(&s, si);
        if ((al & 0x80) != 0) {
            bl = (u8)(al - 0x80);
            if (bl == 0) {
                if (al == map_rd(&s, (u16)(si - 1))) bl |= 8;
                if (al == map_rd(&s, (u16)(si + 1))) bl |= 2;
                (void)mw_11bb_edge_v2(&s, si, &bl);
            }
        } else {
            if (al == map_rd(&s, (u16)(si - 1))) bl |= 8;
            if (al == map_rd(&s, (u16)(si + 1))) bl |= 2;
            (void)mw_11bb_edge_v2(&s, si, &bl);
        }
        map_wr(&s, di, bl); si++; di++;
    }

    al = mw_11bb_col7(&s, si, &bl);
    if ((al & 0x80) == 0)
        (void)mw_11bb_edge_v2(&s, si, &bl);
    map_wr(&s, di, bl);
}

MW_LINK void map_window_1886(u8 *seg, size_t seg_len)
{
    int k;
    for (k = 0; k < 9; k++)
        map_window_11bb(seg, seg_len,
                        (u16)(MAP_WINDOW_CELLS_OFF + 0x40u * (u16)k),
                        (u16)(MAP_WINDOW_SHADOW_OFF + 0x40u * (u16)k));
}

/* 0800:2DA8 block ramp (world arg6=4 targets 0x664). */
MW_LINK u8 map_window_block_ramp(u8 *seg, size_t seg_len, u16 dst_off,
                                 unsigned rows, unsigned cols)
{
    MapSeg s = map_seg(seg, seg_len);
    u8 v = 0x90;
    unsigned r, c;
    for (r = 0; r < rows; r++) {
        for (c = 0; c < cols; c++) {
            map_wr(&s, (u16)(dst_off + (u16)(r * 8 + c)), v);
            v++;
        }
    }
    return v;
}

/* --- M2.4 traversal support ---------------------------------------------
 * 207F:158C (up) / 163B (down) / 16E3 (left) / 17C5 (right) decoded from
 * UNBTECH_207F.asm.  Each routine updates one packed cursor word, and when
 * the low byte wraps it shifts the 3x3 block grid by one cell, rebuilds the
 * three newly exposed cells (18D8/0BFB) and re-derives the shadow grid
 * (1886).  The shift is a flat cell copy, so it is equivalent to rebuilding
 * every cell from the static table for the new w_arg - except for cells
 * staged by 0800:2DA8's ramp (the 0x9F3 queue drives those calls in the
 * original; the C port models the queue bytes but not the 2DA8 body).
 */

MW_LINK u8 map_window_prop(const u8 *seg, size_t seg_len, u16 idx)
{
    MapSeg s = map_seg((u8 *)seg, seg_len);
    return map_rd(&s, (u16)(MAP_WINDOW_PROP_OFF + idx));
}

MW_LINK int map_window_cursor_word_step(u16 *word, int delta, int is_y)
{
    u16 v;
    u8 al, ah;
    if (word == NULL || delta == 0)
        return 0;
    v = *word;
    al = (u8)(v & 0xFF);
    ah = (u8)(v >> 8);
    if (delta < 0) {
        al--;
        if ((al & 0x80) == 0) {
            *word = (u16)(((u16)ah << 8) | al);
            return 0;
        }
        if (ah == 0)
            return -1;
        ah = (u8)(ah - (is_y ? 0x10 : 1));
        *word = (u16)(((u16)ah << 8) | 0x7F);
        return 1;
    }
    al++;
    if ((al & 0x80) == 0) {
        *word = (u16)(((u16)ah << 8) | al);
        return 0;
    }
    if (ah == (is_y ? 0xF0 : 0x0F))
        return -1;
    ah = (u8)(ah + (is_y ? 0x10 : 1));
    *word = (u16)(((u16)ah << 8) | 0x00);
    return 1;
}

/* Flat copy inside the 16-bit segment (the original rep movsw pairs). */
static void mw_copy(MapSeg *s, u16 dst, u16 src, unsigned n, int backward)
{
    unsigned i;
    if (backward)
        for (i = n; i-- > 0;)
            map_wr(s, (u16)(dst + i), map_rd(s, (u16)(src + i)));
    else
        for (i = 0; i < n; i++)
            map_wr(s, (u16)(dst + i), map_rd(s, (u16)(src + i)));
}

/* Rebuild one cell from the static table and derive the shadow grid. */
static void mw_rebuild3(MapSeg *s, u16 w_arg, int dir)
{
    int k;
    for (k = 0; k < 3; k++) {
        u16 si, cell;
        switch (dir) {
        case 0: /* up: cells 0,1,2 */
            si = (u16)(MAP_WINDOW_TILE_TYPES + w_arg - 0x11 + k);
            cell = (u16)(0x564 + 0x40 * k);
            break;
        case 1: /* down: cells 6,7,8 */
            si = (u16)(MAP_WINDOW_TILE_TYPES + w_arg + 0x0F + k);
            cell = (u16)(0x6E4 + 0x40 * k);
            break;
        case 2: /* left: cells 0,3,6 */
            si = (u16)(MAP_WINDOW_TILE_TYPES + w_arg - 0x11 + 0x10 * k);
            cell = (u16)(0x564 + 0x40 * (3 * k));
            break;
        default: /* right: cells 2,5,8 */
            si = (u16)(MAP_WINDOW_TILE_TYPES + w_arg - 0x0F + 0x10 * k);
            cell = (u16)(0x5E4 + 0x40 * (3 * k));
            break;
        }
        mw_18d8(s, si);
        map_window_0bfb(s->data, s->len, cell);
    }
    map_window_1886(s->data, s->len);
}

/* One 207F scroll body: shift the grid and rebuild the exposed cells.
 * dir: 0 up, 1 down, 2 left, 3 right. */
static void mw_scroll(MapSeg *s, int dir)
{
    /* 0800:218F / 207F scroll: ax = [A44D]; or ax, [A44B]; al = ah -> the w
     * argument is the OR of the two cursor HIGH bytes. */
    u16 axw = (u16)(map_rd(s, 0x0A44Bu) |
                    ((u16)map_rd(s, 0x0A44Cu) << 8));
    u16 ayw = (u16)(map_rd(s, 0x0A44Du) |
                    ((u16)map_rd(s, 0x0A44Eu) << 8));
    u16 w_arg = (u16)((axw | ayw) >> 8);
    switch (dir) {
    case 0: /* 158C: grid += 3 cells (backward), rebuild top row */
        mw_copy(s, 0x624, 0x564, 0x180, 1);
        break;
    case 1: /* 163B: grid -= 3 cells, rebuild bottom row */
        mw_copy(s, 0x564, 0x624, 0x180, 0);
        break;
    case 2: /* 16E3: per row shift right, rebuild left column */
        mw_copy(s, 0x5E4, 0x5A4, 0x40, 0);
        mw_copy(s, 0x5A4, 0x564, 0x40, 0);
        mw_copy(s, 0x6A4, 0x664, 0x40, 0);
        mw_copy(s, 0x664, 0x624, 0x40, 0);
        mw_copy(s, 0x764, 0x724, 0x40, 0);
        mw_copy(s, 0x724, 0x6E4, 0x40, 0);
        break;
    default: /* 17C5: per row shift left (2 cells), rebuild right column */
        mw_copy(s, 0x564, 0x5A4, 0x80, 0);
        mw_copy(s, 0x624, 0x664, 0x80, 0);
        mw_copy(s, 0x6E4, 0x724, 0x80, 0);
        break;
    }
    mw_rebuild3(s, w_arg, dir);
    /* Queue writes (0800:218F 2DA8/1DA8 drain):
     *   up    9F3.. = 00 01 02 | p-11 p-10 p-0F
     *   down  9F3.. = 06 07 08 | p+0F p+10 p+11
     *   left  9F3.. = 00 03 06 | p-11 p-01 p+0F
     *   right 9F3.. = 02 05 08 | p-0F p+01 p+11 */
    {
        static const u8 cells[4][3] = {
            { 0x00, 0x01, 0x02 }, { 0x06, 0x07, 0x08 },
            { 0x00, 0x03, 0x06 }, { 0x02, 0x05, 0x08 }
        };
        static const s8 dirs[4][3] = {
            { -0x11, -0x10, -0x0F }, { 0x0F, 0x10, 0x11 },
            { -0x11, -0x01, 0x0F }, { -0x0F, 0x01, 0x11 }
        };
        int k;
        for (k = 0; k < 3; k++) {
            map_wr(s, (u16)(MAP_WINDOW_QUEUE_OFF + k), cells[dir][k]);
            map_wr(s, (u16)(MAP_WINDOW_QUEUE_OFF + 3 + k),
                   (u8)((u8)(w_arg + (u8)dirs[dir][k])));
        }
    }
}

MW_LINK int map_window_scroll_step(u8 *seg, size_t seg_len, u16 *cx, u16 *cy,
                                  int is_y, int delta)
{
    MapSeg s = map_seg(seg, seg_len);
    u16 *word = is_y ? cy : cx;
    int r;
    if (word == NULL || delta == 0)
        return 0;
    r = map_window_cursor_word_step(word, delta, is_y);
    if (r > 0 && s.data != NULL && cx != NULL) {
        /* The original routines read/write the cursor words in the render
         * segment; the C caller owns them, so mirror them before the grid
         * shift reads w_arg. */
        map_wr(&s, 0x0A44Bu, (u8)(*cx & 0xFF));
        map_wr(&s, 0x0A44Cu, (u8)(*cx >> 8));
        map_wr(&s, 0x0A44Du, (u8)(*cy & 0xFF));
        map_wr(&s, 0x0A44Eu, (u8)(*cy >> 8));
        mw_scroll(&s, is_y ? (delta < 0 ? 0 : 1) : (delta < 0 ? 2 : 3));
    }
    return r;
}

MW_LINK int map_window_cursor_step(u8 *seg, size_t seg_len, u16 *cx, u16 *cy,
                                  int dx, int dy)
{
    int changed = 0;
    int r;
    if (cy != NULL && dy != 0) {
        r = map_window_scroll_step(seg, seg_len, cx, cy, 1, dy);
        if (r > 0)
            changed |= 2;
    }
    if (cx != NULL && dx != 0) {
        r = map_window_scroll_step(seg, seg_len, cx, cy, 0, dx);
        if (r > 0)
            changed |= 1;
    }
    return changed;
}
