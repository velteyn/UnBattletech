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
