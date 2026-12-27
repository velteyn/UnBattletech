/* BattleTech CHI C recreation - M2.3b world sprite overlay.
 * See world_overlay.h for the routine map and data-layout provenance. */
#include "world_overlay.h"

#include <string.h>

#include "assets.h"
#include "battle.h"
#include "map_window.h"

/* ------------------------------------------------------------------ */
/* MECHSHAP descriptor table (1F3D:070A)                               */
/* ------------------------------------------------------------------ */

/* [56FC]:39FA is a far-pointer table; this model keeps the payload in one
 * static arena and the header bytes per id. */
#define MECHSHAP_DATA_MAX 0x8000u

typedef struct {
    u16 data_off;
    u16 data_len;
    u16 rows;      /* header byte+1 + 1 (0x100 is representable) */
    u16 cols;      /* header byte+2 */
} MechshapEntry;

static u8 s_sheet[MECHSHAP_SHEET_BYTES];
static u8 s_data[MECHSHAP_DATA_MAX];
static MechshapEntry s_entries[MECHSHAP_IDS];
static size_t s_data_used;
static int s_loaded;

void mechshap_reset(void)
{
    memset(s_entries, 0, sizeof s_entries);
    memset(s_sheet, 0, sizeof s_sheet);
    s_data_used = 0;
    s_loaded = 0;
}

int mechshap_loaded(void)
{
    return s_loaded;
}

const MechshapDesc *mechshap_desc(unsigned id)
{
    static MechshapDesc d;
    if (!s_loaded || id >= MECHSHAP_IDS)
        return NULL;
    d.rows = s_entries[id].rows;
    d.cols = s_entries[id].cols;
    d.data = s_data + s_entries[id].data_off;
    return &d;
}

/* One 1F3D:070A(id,x,y,cols,rows) call: copy the rows*cols 4-plane byte
 * columns out of the staged sheet into the descriptor arena (207F:0931
 * with source row pitch 0xA0 and contiguous descriptor rows).  Later calls
 * for the same id overwrite the entry (the original leaks the old block;
 * the far pointer at 39FA+id*4 simply points at the newest one). */
static int mechshap_extract(unsigned id, int x, int y, int cols, int rows)
{
    size_t need = (size_t)cols * (size_t)rows * 4u;
    MechshapEntry *e;
    int r, c;
    if (id >= MECHSHAP_IDS || cols <= 0 || rows <= 0 || cols > 0xFF ||
        rows > 0x100)
        return 0;
    if (x < 0 || y < 0 || x + cols > 40 || y + rows > 200)
        return 0;
    if (s_data_used + need > sizeof s_data)
        return 0;
    e = &s_entries[id];
    e->data_off = (u16)s_data_used;
    e->data_len = (u16)need;
    e->rows = (u16)rows;
    e->cols = (u16)cols;
    for (r = 0; r < rows; r++) {
        const u8 *src = s_sheet + (size_t)(y + r) * 0xA0u + (size_t)x * 4u;
        u8 *dst = s_data + s_data_used + (size_t)r * (size_t)cols * 4u;
        for (c = 0; c < cols * 4; c++)
            dst[c] = src[c];
    }
    s_data_used += need;
    return 1;
}

/* The 0D27:0410..080F 1F3D:070A call sequence, in order.  The 17 ranges
 * are contiguous (0x00..0x177, no id written twice), matching the
 * startup.h metadata table. */
static int mechshap_run_0d27(void)
{
    int i, j;
    /* 0D27:0410  ids 0x00..0x0B: 24x24 at (3i, 0). */
    for (i = 0; i < 0x0C; i++)
        if (!mechshap_extract((unsigned)i, 3 * i, 0, 3, 0x18))
            return 0;
    /* 0D27:043B  ids 0x0C..0x0F: 24x24 at (3i-0x24, 0x18). */
    for (i = 0x0C; i < 0x10; i++)
        if (!mechshap_extract((unsigned)i, 3 * i - 0x24, 0x18, 3, 0x18))
            return 0;
    /* 0D27:046A  ids 0x10..0x23: 8x8 at (i-4, 0x18). */
    for (i = 0x10; i < 0x24; i++)
        if (!mechshap_extract((unsigned)i, i - 4, 0x18, 1, 8))
            return 0;
    /* 0D27:0491  outer 9..0xF, inner 0xC..0x17: ids 0x18..0x77,
     * 8x8 at (j, 8i). */
    for (i = 9; i < 0x10; i++)
        for (j = 0x0C; j < 0x18; j++)
            if (!mechshap_extract((unsigned)(12 * i + j - 0x54), j, 8 * i,
                                  1, 8))
                return 0;
    /* 0D27:04DB..063C individual calls 0x78..0x81. */
    if (!mechshap_extract(0x78, 0, 0x60, 3, 0x18)) return 0;
    if (!mechshap_extract(0x79, 3, 0x60, 3, 0x18)) return 0;
    if (!mechshap_extract(0x7A, 9, 0x78, 3, 0x18)) return 0;
    if (!mechshap_extract(0x7B, 6, 0x78, 3, 0x18)) return 0;
    if (!mechshap_extract(0x7C, 8, 0xA0, 2, 0x0E)) return 0;
    if (!mechshap_extract(0x7D, 0xA, 0xA0, 2, 0x0E)) return 0;
    if (!mechshap_extract(0x7E, 0, 0xA0, 1, 8)) return 0;
    if (!mechshap_extract(0x7F, 1, 0xA0, 1, 8)) return 0;
    if (!mechshap_extract(0x80, 8, 0x90, 2, 0x10)) return 0;
    if (!mechshap_extract(0x81, 0xA, 0x90, 2, 0x10)) return 0;
    /* 0D27:05F8  outer 0x12..0x15, inner 4..7: ids 0x82..0x91,
     * 8x8 at (j, 8i). */
    for (i = 0x12; i < 0x16; i++)
        for (j = 4; j < 8; j++)
            if (!mechshap_extract((unsigned)(4 * i + j + 0x36), j, 8 * i,
                                  1, 8))
                return 0;
    /* 0D27:0641  ids 0x92..0x9D: 24x24 at (3i, 0x30). */
    for (i = 0; i < 0x0C; i++)
        if (!mechshap_extract((unsigned)(0x92 + i), 3 * i, 0x30, 3, 0x18))
            return 0;
    /* 0D27:0671  ids 0x9E..0xA1: 24x24 at (3i, 0x48). */
    for (i = 0; i < 4; i++)
        if (!mechshap_extract((unsigned)(0x9E + i), 3 * i, 0x48, 3, 0x18))
            return 0;
    /* 0D27:069C  0xA2..0xA5. */
    if (!mechshap_extract(0xA2, 6, 0x60, 3, 0x18)) return 0;
    if (!mechshap_extract(0xA3, 9, 0x60, 3, 0x18)) return 0;
    if (!mechshap_extract(0xA4, 0, 0x78, 3, 0x18)) return 0;
    if (!mechshap_extract(0xA5, 3, 0x78, 3, 0x18)) return 0;
    /* 0D27:0710  ids 0xA6..0xB9: 8x8 at (i-0x9A, 0x20). */
    for (i = 0xA6; i < 0xBA; i++)
        if (!mechshap_extract((unsigned)i, i - 0x9A, 0x20, 1, 8))
            return 0;
    /* 0D27:0738  outer 9..0xF, inner 0x18..0x23: ids 0xBA..0x10D,
     * 8x8 at (j, 8i). */
    for (i = 9; i < 0x10; i++)
        for (j = 0x18; j < 0x24; j++)
            if (!mechshap_extract((unsigned)(12 * i + j + 0x36), j, 8 * i,
                                  1, 8))
                return 0;
    /* 0D27:0787  i 0x10A..0x11D -> ids 0x10E..0x121, 8x8 at (i-0xFE, 0x28). */
    for (i = 0x10A; i < 0x11E; i++)
        if (!mechshap_extract((unsigned)(i + 4), i - 0xFE, 0x28, 1, 8))
            return 0;
    /* 0D27:07B3  outer 0x10..0x16, inner 0xC..0x17: ids 0x122..0x175,
     * 8x8 at (j, 8i). */
    for (i = 0x10; i < 0x17; i++)
        for (j = 0x0C; j < 0x18; j++)
            if (!mechshap_extract((unsigned)(12 * i + j + 0x56), j, 8 * i,
                                  1, 8))
                return 0;
    /* 0D27:07FD  0x176/0x177: 16x11 at (0/2, 0x90). */
    if (!mechshap_extract(0x176, 0, 0x90, 2, 0x0B)) return 0;
    if (!mechshap_extract(0x177, 2, 0x90, 2, 0x0B)) return 0;

    s_loaded = 1;
    return 1;
}

int mechshap_load_sheet(const u8 *sheet, size_t len)
{
    mechshap_reset();
    if (!sheet || len < MECHSHAP_SHEET_BYTES)
        return 0;
    memcpy(s_sheet, sheet, MECHSHAP_SHEET_BYTES);
    return mechshap_run_0d27();
}

/* 207F:0572: nibble-pair image -> 4-plane byte-column image.  Each 05BF
 * call consumes one full pixel nibble: shl al,1; rcl dh,1 (bit 3 = plane 3),
 * ... dl (2), ... bh (1), ... bl (0).  After 8 pixels each register holds one
 * plane byte; output order bl,bh,dl,dh = plane 0..3. */
static void mechshap_expand_0572(const u8 *nib, u8 *out, size_t groups)
{
    size_t gi;
    for (gi = 0; gi < groups; gi++) {
        unsigned bl = 0, bh = 0, dl = 0, dh = 0;
        int k, n;
        for (k = 0; k < 4; k++) {
            u8 b = nib[gi * 4u + (size_t)k];
            for (n = 0; n < 2; n++) {
                unsigned pix = n == 0 ? (unsigned)(b >> 4)
                                      : (unsigned)(b & 0x0F);
                dh = ((dh << 1) | ((pix >> 3) & 1u)) & 0xFF;
                dl = ((dl << 1) | ((pix >> 2) & 1u)) & 0xFF;
                bh = ((bh << 1) | ((pix >> 1) & 1u)) & 0xFF;
                bl = ((bl << 1) | (pix & 1u)) & 0xFF;
            }
        }
        out[gi * 4u] = (u8)bl;
        out[gi * 4u + 1u] = (u8)bh;
        out[gi * 4u + 2u] = (u8)dl;
        out[gi * 4u + 3u] = (u8)dh;
    }
}

/* 1F3D:049D format dispatch is `format==1 ? 22F8 : 2368`; MECHSHAP is
 * format 0x02 (2368 column-major).  Same call shape as startup_decode_cmp. */
int mechshap_load(const u8 *cmp_raw, size_t len)
{
    static u8 nib[ASSET_FULL];
    u16 plen;
    mechshap_reset();
    if (!cmp_raw || len < 3)
        return 0;
    plen = (u16)(cmp_raw[0] | ((u16)cmp_raw[1] << 8));
    if ((size_t)plen > len - 2u)
        return 0;
    if (cmp_raw[2] == 0x01u) {
        (void)decode_row_major_22f8(cmp_raw + 3, plen, nib);
    } else {
        (void)decode_col_major_2368(cmp_raw + 3, plen, nib);
    }
    mechshap_expand_0572(nib, s_sheet, MECHSHAP_SHEET_BYTES / 4u);
    return mechshap_run_0d27();
}

/* ------------------------------------------------------------------ */
/* 207F:0377 sprite blit into AC00                                     */
/* ------------------------------------------------------------------ */

/* Descriptor header (verified from 0377's `inc si; lodsw; inc si`):
 * byte+1 = rows-1, byte+2 = cols, data at +4 (4 bytes per 8-px column:
 * plane 0..3).  The original reads header word [src+1] and data [src+4]. */
void world_overlay_blit(u8 ac00[4][RENDER_PLANE_BYTES],
                        const MechshapDesc *d, int x, int y, int row_trim)
{
    int rows, cols;
    const u8 *data;
    int xbyte, bit;
    unsigned di, row;

    if (!ac00 || !d || !d->data || d->rows <= 0 || d->cols <= 0)
        return;
    /* 051B does `sub es:[bx+1], frame` on the live header byte (8-bit
     * wrap) before the call and restores it after. */
    rows = (int)(u8)((u8)(d->rows - 1) - (u8)row_trim) + 1;
    cols = d->cols;
    data = d->data;

    /* y clip (207F:03D8/03FD): negative rows are skipped from the top;
     * 0xC8-y bounds the height and 0/negative aborts. */
    if (y < 0) {
        int ny = -y;
        if (ny >= rows)
            return;
        data += (size_t)ny * (size_t)cols * 4u;
        rows -= ny;
        y = 0;
    }
    {
        int ax = 0xC8 - y;
        if (ax < 0)
            return;
        if (ax == 0)
            return;
        if (ax < rows)
            rows = ax;
    }
    /* x byte column = arithmetic x>>3; clip 0..0x28 (207F:0411/0430). */
    xbyte = x >= 0 ? (x >> 3) : -(((-x) + 7) >> 3);
    if (xbyte < 0) {
        int nx = -xbyte;
        if (nx >= cols)
            return;
        cols -= nx;
        data += (size_t)nx * 4u;
        xbyte = 0;
    }
    {
        int ax = 0x28 - xbyte;
        if (ax < 0)
            return;
        if (ax == 0)
            return;
        if (ax < cols)
            cols = ax;
    }
    bit = x & 7;
    di = (unsigned)y * RENDER_ROW_BYTES + (unsigned)xbyte;
    for (row = 0; row < (unsigned)rows; row++) {
        int col;
        unsigned bp = (unsigned)xbyte;   /* [0266] reloaded per row */
        for (col = 0; col < cols; col++) {
            u8 b0 = data[0], b1 = data[1], b2 = data[2], b3 = data[3];
            u8 mask = (u8)(b0 | b1 | b2 | b3);
            u8 mask_inv;
            int p;
            if (bit != 0)
                mask = (u8)(mask >> bit);
            mask_inv = (u8)~mask;
            for (p = 0; p < 4; p++) {
                u8 pb = data[p];
                u8 hi = bit != 0 ? (u8)(pb >> bit) : pb;
                u8 lo = bit != 0 ? (u8)(pb << (8 - bit)) : 0u;
                ac00[p][di] = (u8)((ac00[p][di] & mask_inv) | hi);
                if (bp < 0x27u)
                    ac00[p][di + 1u] |= lo;
            }
            data += 4;
            di++;
            bp++;
        }
        di += RENDER_ROW_BYTES - (unsigned)cols;
    }
}

/* ------------------------------------------------------------------ */
/* 0800:2A93 marker layer                                             */
/* ------------------------------------------------------------------ */

void world_overlay_marker_add(BldState *bs, u8 id, u16 word_a, u16 word_b)
{
    u8 idx, hi;
    if (!bs)
        return;
    idx = bs->d557;
    if (idx >= BLD_MARK_N)
        idx = 0;   /* D557 is a byte kept <= 0x3F by the wrap below */
    bs->d457[idx] = id;
    hi = (u8)((word_a | word_b) >> 8);
    bs->d497[idx] = hi;
    bs->d4d7[idx] = (u8)(word_a & 0x7F);
    bs->d517[idx] = (u8)(word_b & 0x7F);
    idx = (u8)(idx + 1u);
    bs->d557 = idx;
    if (idx > 0x3Fu)
        bs->d557 = 0;
}

/* Shared 13x13 cull window (2A93 and 051B story/fade/special passes):
 * relX -0x73..0xA7, relY 0xF080..0x0F98 as SIGNED words, plus the caller's
 * borrow flags.  The packed cursor words carry borrow bits, so the full
 * meaning is only partially provable (OPEN, viewport.md); these are the
 * literal ASM comparisons.
 *
 * 0800:0848 / 2A93: `cmp word [bp-0x18], 8Dh` is `83 7E E8 8D`, i.e. a
 * sign-extended imm8 -> 0xFF8D = -0x73 (NOT +0x8D).  The upper x bound is
 * 0x00A7 (+167), lower y = 0xF080 (-3968), upper y = 0x0F98 (+3992).  The
 * old C comparison against +0x8D culled every NPC/marker near the cursor. */
static int overlay_window_cull(s16 relx, s16 rely, int bx, int by)
{
    if (relx < (s16)-0x73)   /* 83 7E E8 8D -> sign-extended -0x73 */
        return 1;
    if (relx > 0xA7)
        return 1;
    if (rely < (s16)0xF080)
        return 1;
    if (rely > (s16)0x0F98)
        return 1;
    if (bx + by != 0)
        return 1;
    return 0;
}

static int overlay_draw_id(u8 ac00[4][RENDER_PLANE_BYTES], unsigned id,
                           int x, int y, int trim)
{
    const MechshapDesc *d = mechshap_desc(id);
    if (!d)
        return 0;
    world_overlay_blit(ac00, d, x, y, trim);
    return 1;
}

/* [56A8]:409A has 24 slots; BldState models all of them (bld.h). */
static u8 overlay_slot_409a(const BldState *bs, unsigned i)
{
    return i < BLD_SPAWN_N ? bs->pos_409a[i] : 0u;
}

void world_overlay_markers(u8 ac00[4][RENDER_PLANE_BYTES], BldState *bs,
                           u16 cursor_x, u16 cursor_y)
{
    u16 hi;
    unsigned i;
    if (!ac00 || !bs)
        return;
    hi = (u16)((cursor_x | cursor_y) >> 8);
    for (i = 0; i < BLD_MARK_N; i++) {
        u8 mark = bs->d497[i];
        s16 xx = (s16)(u16)(bs->d4d7[i] | ((u16)(mark & 0x0Fu) << 8));
        s16 yy = (s16)(u16)(bs->d517[i] | ((u16)(mark & 0xF0u) << 8));
        s16 relx = (s16)(u16)((u16)xx - cursor_x + 0x1Au);
        s16 rely = (s16)(u16)((u16)yy - cursor_y + 0x0Cu);
        int bx = 0, by = 0;
        if ((hi & 0x0F) == (mark & 0x0F)) {
            if (relx < 0x0D || relx > 0x27)
                bx = 1;
        }
        if ((hi & 0xF0) == (mark & 0xF0)) {
            if (rely < 0 || rely > 0x18)
                by = 1;
        }
        if (overlay_window_cull(relx, rely, bx, by))
            continue;
        if (overlay_draw_id(ac00, bs->d457[i], (int)((u16)relx & 0x7Fu) << 3,
                            (int)((u16)rely & 0x7Fu) << 3, 0)) {
            if ((bs->d457[i] & 0x7Eu) == 0x7Cu)
                bs->d457[i] ^= 1u;
        }
    }
}

/* ------------------------------------------------------------------ */
/* 0800:051B unit layer                                               */
/* ------------------------------------------------------------------ */

/* DS:0x2AE / 0x2BE icon screen X/Y per occupied-unit order (unit0
 * 0xD0/0x60), DS:0x2FE/0x30E/0x31E map-index bias, DS:0x332 tile-mask
 * words, DS:0x2CE..0x2F6 fade tables.  EXE file = DS + 0x3A1B0 through the
 * 0800 DS image; exact bytes pinned in main.c's selftest vectors. */
static const u16 OV_DISP_X[8] = {
    0x0D0, 0x0D0, 0x0D0, 0x0D8, 0x0C8, 0x0D8, 0x0C8, 0x0D8
};
static const u16 OV_DISP_Y[8] = {
    0x060, 0x058, 0x068, 0x060, 0x060, 0x058, 0x068, 0x068
};
static const u16 OV_T2CE[4] = { 0x0C8, 0x0C8, 0x0E0, 0x0B0 };
static const u16 OV_T2D6[4] = { 0x040, 0x070, 0x058, 0x058 };
static const u16 OV_T2DE[4] = { 0x07E, 0x0C6, 0x098, 0x095 };
static const u16 OV_T2E6[4] = { 0x001, 0x001, 0x004, 0x004 };
static const u16 OV_T2EE[4] = { 0x001, 0x001, 0x000, 0x000 };
static const u16 OV_T2F6[4] = { 0x000, 0x000, 0x018, 0x018 };
static const u16 OV_T2FE[8] = {
    0x096, 0x07E, 0x096, 0x097, 0x096, 0x07F, 0x096, 0x097
};
static const u16 OV_T30E[8] = {
    0x001, 0x001, 0x001, 0x000, 0x000, 0x000, 0x000, 0x000
};
static const u16 OV_T31E[8] = {
    0x000, 0x018, 0x018, 0x000, 0x000, 0x018, 0x018, 0x018
};
static const u16 OV_T332[32] = {
    0x003, 0x009, 0x006, 0x00C, 0x006, 0x00C, 0x003, 0x009,
    0x006, 0x00C, 0x003, 0x009, 0x009, 0x003, 0x00C, 0x006,
    0x009, 0x003, 0x00C, 0x006, 0x00C, 0x006, 0x009, 0x003,
    0x00C, 0x006, 0x009, 0x003, 0x00C, 0x006, 0x009, 0x003
};
static const u8 OV_T32E[4] = { 0x09, 0x03, 0x0C, 0x06 };

/* 183B:000A formation deltas, file 0x3DBC6 (byte signature verified):
 * party X/Y 8 entries, story X/Y 4 entries. */
static const s8 OV_FORM_PARTY_DX[8] = { 0, 0, 0, 1, -1, 1, -1, 1 };
static const s8 OV_FORM_PARTY_DY[8] = { 0, -1, 1, 0, 0, -1, 1, 1 };
static const s8 OV_FORM_STORY_DX[4] = { 0, 0, 3, -3 };
static const s8 OV_FORM_STORY_DY[4] = { -2, 4, 1, 1 };

/* [09ED] base for the 0800 path: 18EF/1DF8 both derive xt+yt*24 from the
 * packed cursor words (map_window_base_calc is the verified port). */
static u16 overlay_map_base(const GameState *gs)
{
    return map_window_base_calc(gs->cursor_x, gs->cursor_y).base;
}

/* es:[bx+7AD] tile property with the 16-bit offset wrap; a short/absent
 * staged segment returns 0xFF (>= 0xF6: no frame trim).  The original always
 * has the full segment. */
static u8 overlay_prop(const u8 *seg, size_t seg_len, u16 idx)
{
    u16 off = (u16)(MAP_WINDOW_PROP_OFF + idx);
    if (!seg || (size_t)off >= seg_len)
        return 0xFF;
    return seg[off];
}

/* Shared frame-trim rule of the party/story loops: [bp-16] = 2 when the
 * tile mask intersects the tile property and its high nibble is < 0x30,
 * 4 when that nibble is exactly 0x20; 0 when D346 != 0, prop >= 0xF6 or no
 * intersection. */
static int overlay_frame_trim(const GameState *gs, u16 mask, u8 prop)
{
    if (gs->starmap_flag != 0)
        return 0;
    if (prop >= 0xF6)
        return 0;
    if ((mask & prop) == 0)
        return 0;
    {
        u8 hi = (u8)(prop & 0xF0);
        if (hi >= 0x30)
            return 0;
        if (hi == 0x20)
            return 4;
        return 2;
    }
}

/* The fade loop's 8/0x10 variant (third 051B layer). */
static int overlay_fade_trim(const GameState *gs, u16 mask, u8 prop)
{
    if (gs->starmap_flag != 0)
        return 0;
    if (prop >= 0xF6)
        return 0;
    if ((mask & prop) == 0)
        return 0;
    {
        u8 hi = (u8)(prop & 0xF0);
        if (hi >= 0x30)
            return 0;
        if (hi != 0x00 && hi != 0x20)
            return 8;
        if ((prop & 0x0F) == 0x0F)
            return 0x10;
        return 8;
    }
}

WorldOverlayCounts world_overlay_units(u8 ac00[4][RENDER_PLANE_BYTES],
                                       BldState *bs, const GameState *gs,
                                       WorldOverlayState *st,
                                       const u8 *seg, size_t seg_len)
{
    WorldOverlayCounts cnt;
    u16 base;
    unsigned n, i;
    memset(&cnt, 0, sizeof cnt);
    if (!ac00 || !bs || !gs || !st)
        return cnt;
    base = overlay_map_base(gs);
    st->unit_count = 0;
    if (gs->starmap_flag == 0)
        world_overlay_markers(ac00, bs, gs->cursor_x, gs->cursor_y);

    /* Layer 1: party records 0..7 (0800:0563..074E). */
    n = 0;
    for (i = 0; i < 8; i++) {
        const u8 *rec = &bs->units[(size_t)i * BLD_UNIT_STRIDE];
        u16 idx, mask;
        u8 prop;
        int frame;
        if (rec[0] == 0xFF || rec[0x0C] < 8)
            continue;
        st->unit_count++;   /* [5390]:006A */
        idx = (u16)(OV_T2FE[n] + base);
        if ((gs->cursor_x & 1u) != 0)
            idx = (u16)(idx + OV_T30E[n]);
        if ((gs->cursor_y & 1u) != 0)
            idx = (u16)(idx + OV_T31E[n]);
        mask = OV_T332[(n << 3) +
                       (size_t)((((gs->cursor_y & 1u) << 1) |
                                 (gs->cursor_x & 1u)) << 1)];
        prop = overlay_prop(seg, seg_len, idx);
        frame = overlay_frame_trim(gs, mask, prop);
        st->frame_32b2[i] = (u8)frame;
        /* 0800:068F: party layer reads the 409E array = 409A+4 at
         * index i and the D562 array = D55E+4 at index i (slots 4..11),
         * NOT 409A[i]/D55E[i] (those are the story/fade slots). */
        if (overlay_draw_id(ac00,
                            (unsigned)(overlay_slot_409a(bs, i + 4u) +
                                       bs->d55e[i + 4u]),
                            OV_DISP_X[n], OV_DISP_Y[n], frame))
            cnt.party++;
        n++;
    }

    /* Layer 2: story/NPC slots 0x10..0x17 (0800:074E..09FE). */
    for (i = 0x10; i < 0x18; i++) {
        u16 xw, yw, idx, mask;
        s16 relx, rely;
        u8 prop;
        int frame, bx = 0, by = 0;
        if (bs->pos_rec[i - 0x10u].b9 != 0u)
            continue;
        xw = bs->pos_4004[i];
        yw = bs->pos_4036[i];
        relx = (s16)(u16)(xw - gs->cursor_x + 0x1Au);
        rely = (s16)(u16)(yw - gs->cursor_y + 0x0Cu);
        if ((xw & 0xFF00u) == (gs->cursor_x & 0xFF00u)) {
            if (relx < 0x0D || relx > 0x27)
                bx = 1;
        }
        if ((yw & 0xFF00u) == (gs->cursor_y & 0xFF00u)) {
            if (rely < 0 || rely > 0x18)
                by = 1;
        }
        if (overlay_window_cull(relx, rely, bx, by))
            continue;
        relx = (s16)(u16)((u16)relx & 0x7Fu);
        rely = (s16)(u16)((u16)rely & 0x7Fu);
        idx = (u16)((rely >> 1) * 24 + ((relx - 0x0D) >> 1) + base);
        if (((relx - 0x0D) & 1) != 0 && (gs->cursor_x & 1u) != 0)
            idx = (u16)(idx + 1u);
        if ((rely & 1) != 0 && (gs->cursor_y & 1u) != 0)
            idx = (u16)(idx + 0x18u);
        mask = OV_T32E[((unsigned)(rely ^ (s16)gs->cursor_y) & 1u) * 2u +
                      ((unsigned)((relx - 0x0D) ^ (s16)gs->cursor_x) & 1u)];
        prop = overlay_prop(seg, seg_len, idx);
        frame = overlay_frame_trim(gs, mask, prop);
        if (overlay_draw_id(ac00,
                            (unsigned)(overlay_slot_409a(bs, i) + bs->d55e[i]),
                            (int)relx << 3, (int)rely << 3, frame))
            cnt.story++;
    }

    /* Layer 3: 4 story-gated fade descriptors (0800:09FE..0BC9). */
    {
        unsigned k = 0;
        for (i = 0; i < 4; i++) {
            u16 idx, mask;
            u8 prop;
            int frame;
            if (bs->room.story[i][0] == 0xFF)
                continue;
            idx = (u16)(OV_T2DE[k] + base);
            if ((gs->cursor_x & 1u) != 0)
                idx = (u16)(idx + OV_T2EE[k]);
            if ((gs->cursor_y & 1u) != 0)
                idx = (u16)(idx + OV_T2F6[k]);
            mask = OV_T2E6[k];
            if ((gs->cursor_y & 1u) != 0)
                mask ^= 5u;
            prop = overlay_prop(seg, seg_len, idx);
            frame = overlay_fade_trim(gs, mask, prop);
            st->frame_32ae[i] = (u8)frame;
            if (overlay_draw_id(ac00, (unsigned)(bs->pos_409a[i] +
                                                bs->d55e[i]),
                                OV_T2CE[k], OV_T2D6[k], frame))
                cnt.fade++;
            k++;
        }
    }

    /* Layer 4: [398E] descriptor pass (0800:0D30..0E46).  [3C42]/[3C44] is
     * descriptor entry 0x92 (0x3C42-0x39FA = 0x248 = 0x92*4); the exact
     * producer of [398E] and the 0xD13/0x702C coordinate meanings are OPEN. */
    if (bs->ui_53b0_398e != 0) {
        for (i = 0; i < 4; i++) {
            s16 relx = (s16)(u16)((u16)(0xD13 + 4 * i) -
                                 gs->cursor_x + 0x1Au);
            s16 rely = (s16)(u16)((u16)0x702C - gs->cursor_y + 0x0Cu);
            if (relx < 0x0D || relx > 0x27)
                continue;
            if (rely < 0 || rely > 0x18)
                continue;
            if (relx < 0x8D || relx > 0xA7)
                continue;
            if (rely < (s16)0xF080 || rely > (s16)0xF98)
                continue;
            if (overlay_draw_id(ac00, 0x92, (int)((u16)relx & 0x7Fu) << 3,
                                (int)((u16)rely & 0x7Fu) << 3, 0))
                cnt.special++;
        }
    }

    world_overlay_formation(bs, gs);
    return cnt;
}

void world_overlay_formation(BldState *bs, const GameState *gs)
{
    unsigned i, k;
    if (!bs || !gs)
        return;
    k = 0;
    for (i = 0; i < 8; i++) {
        const u8 *rec = &bs->units[(size_t)i * BLD_UNIT_STRIDE];
        u16 x, y;
        if (rec[0] == 0xFF || rec[0x0C] < 8)
            continue;
        x = gs->cursor_x;
        y = gs->cursor_y;
        battle_coord_step(&x, &y, OV_FORM_PARTY_DX[k], OV_FORM_PARTY_DY[k]);
        if (k < BLD_SPAWN_N) {
            /* 0800:0C06 record slots are the 400C/403E/4072 arrays. */
            BLD_REC_X(bs, k) = x;
            BLD_REC_Y(bs, k) = y;
            BLD_REC_ACTIVE(bs, k) = 1;
        }
        k++;
    }
    k = 0;
    for (i = 0; i < 4; i++) {
        u16 x, y;
        if (bs->room.story[i][0] == 0xFF)
            continue;
        x = gs->cursor_x;
        y = gs->cursor_y;
        battle_coord_step(&x, &y, OV_FORM_STORY_DX[k], OV_FORM_STORY_DY[k]);
        bs->pos_4004[k] = x;
        bs->pos_4036[k] = y;
        bs->pos_406a[k] = 1;
        k++;
    }
}

void world_overlay_state_reset(WorldOverlayState *st)
{
    if (!st)
        return;
    memset(st, 0, sizeof *st);
}
