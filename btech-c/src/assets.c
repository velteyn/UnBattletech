/* BattleTech CHI C recreation — RLE asset decoders + 1bpp tile blit.
 * See assets.h for the layout findings and provenance. */
#include "assets.h"

#include <string.h>

int asset_format(const u8 *in, size_t in_len)
{
    if (in_len < 3)
        return -1;
    return (int)in[2];
}

/* Shared RLE core (col_major = 0 -> row-major walk, 1 -> column-major walk).
 * Original: InceptionExtractor.decompress_format_01 /
 * decompress_format_02_robust (tools/assets/extract_assets.py). */
static size_t rle_decode(const u8 *in, size_t in_len, u8 *out, int col_major)
{
    size_t di = 0;   /* write cursor */
    size_t ci = 0;   /* stream cursor */
    size_t left = ASSET_FULL;  /* Python's max_buffer_remaining */
    u32 col_left = 200;        /* column-walk countdown (col mode only) */
    memset(out, 0, ASSET_FULL);
    while (di < ASSET_FULL && ci < in_len) {
        u8 cur = in[ci];
        u32 run;
        int is_lit;
        if (cur != 0) {
            /* Nonzero = count of DISTINCT literal bytes (abs of signed). */
            run = (cur > 127u) ? (u32)(256u - cur) : (u32)cur;
            is_lit = 1;
        } else {
            /* Zero = u16LE count + 1 repeated data byte; needs lo,hi,data.
             * (Two-step advance mirrors the Python: past lo+hi here, past
             * the data byte via the shared step below.) */
            if (ci + 3 >= in_len)
                break;
            run = (u32)in[ci + 1] | ((u32)in[ci + 2] << 8);
            is_lit = 0;
            ci += 2;
        }
        ci += 1;
        if (ci >= in_len)
            break;
        u8 ob = in[ci];
        while (run > 0) {
            /* Python guards write+advance on di < len; the advance is
             * skipped too while out of bounds (short-input tail only:
             * on a full walk di never exceeds the buffer). */
            if (di < ASSET_FULL) {
                out[di] = ob;
                if (col_major) {
                    di += 160;
                    if (--col_left == 0) {
                        col_left = 200;
                        di -= 31999;
                    }
                } else {
                    di += 1;
                }
            }
            if (--left == 0)
                return ASSET_FULL;
            run--;
            if (run == 0)
                break;
            if (is_lit) {
                ci += 1;
                if (ci >= in_len)
                    break;
                ob = in[ci];
            }
        }
        ci += 1;
    }
    return ASSET_FULL - left;
}

size_t decode_row_major(const u8 *in, size_t in_len, u8 *out)
{
    return rle_decode(in, in_len, out, 0);
}

size_t decode_col_major(const u8 *in, size_t in_len, u8 *out)
{
    return rle_decode(in, in_len, out, 1);
}

/* Original fn207F_22F8 row-major decode (fmt 0x01 path), incl. signed
 * negative counts as repeat runs (missing from the Python reference). */
size_t decode_row_major_22f8(const u8 *in, size_t in_len, u8 *out)
{
    size_t si = 0, di = 0;
    if (!out)
        return 0;
    memset(out, 0, ASSET_FULL);
    if (!in)
        return 0;
    while (di < ASSET_FULL && si < in_len) {
        u8 cur = in[si];
        size_t count;
        int repeat;
        if (cur == 0) {
            /* l207F_232F: inc si; mov ax,[si] (u16LE count); inc si. */
            if (si + 2 >= in_len)
                break;
            count = (size_t)in[si + 1] | ((size_t)in[si + 2] << 8);
            si += 3;
            repeat = 1; /* dec bx -> odd */
        } else if ((cur & 0x80u) != 0) {
            /* l207F_2343..2347: jns; neg al; dec bx -> odd repeat. */
            count = (size_t)(u8)(0u - (unsigned)cur);
            si += 1;
            repeat = 1;
        } else {
            count = (size_t)cur;
            si += 1;
            repeat = 0;
        }
        if (repeat) {
            u8 v;
            if (si >= in_len)
                break;
            v = in[si++];
            while (count > 0 && di < ASSET_FULL) {
                out[di++] = v;
                count--;
            }
        } else {
            while (count > 0 && di < ASSET_FULL) {
                if (si >= in_len)
                    break;
                out[di++] = in[si++];
                count--;
            }
        }
    }
    return di;
}

/* Original fn207F_2368 column-major decode (fmt != 0x01 path).  Same run
 * grammar as 22F8; each emitted byte steps the cursor +0xA0 and wraps by
 * -0x7CFF every 200 writes.  The `loop` counter is 16-bit: count 0 runs
 * 0x10000 times (the 0x7D00 output budget bounds it), matching the ASM. */
size_t decode_col_major_2368(const u8 *in, size_t in_len, u8 *out)
{
    size_t si = 0, di = 0;
    unsigned left = 0x7D00u;   /* dx output budget */
    unsigned rows = 0xC8u;     /* bl column countdown */
    if (!out)
        return 0;
    memset(out, 0, ASSET_FULL);
    if (!in)
        return 0;
    while (left > 0 && si < in_len) {
        u8 cur = in[si];
        unsigned cx;
        int repeat;
        if (cur == 0) {
            /* 239F: inc si; mov ax,[si]; inc si. */
            if (si + 2 >= in_len)
                break;
            cx = (unsigned)in[si + 1] | ((unsigned)in[si + 2] << 8);
            si += 2;
            repeat = 1;
        } else if ((cur & 0x80u) != 0) {
            /* 23B5..23B9: jns; neg al; dec bh -> odd repeat. */
            cx = 256u - cur;
            repeat = 1;
        } else {
            cx = cur;
            repeat = 0;
        }
        si += 1;
        if (repeat) {
            u8 v;
            if (si >= in_len)
                break;
            v = in[si];
            do {
                out[di] = v;
                di += 0xA0u;
                if (--rows == 0) { rows = 0xC8u; di -= 0x7CFFu; }
                left--;
                if (left == 0)
                    break;
                cx = (cx - 1u) & 0xFFFFu;
            } while (cx != 0);
            si += 1;
        } else {
            do {
                if (si >= in_len)
                    return 0x7D00u - left;
                out[di] = in[si++];
                di += 0xA0u;
                if (--rows == 0) { rows = 0xC8u; di -= 0x7CFFu; }
                left--;
                if (left == 0)
                    break;
                cx = (cx - 1u) & 0xFFFFu;
            } while (cx != 0);
        }
    }
    return 0x7D00u - left;
}

void border_cells_from_decoded(const u8 *decoded_4bpp,
                               u8 cells[BORDER_CELL_PAGE_BYTES])
{
    unsigned cell, row, bit, plane;
    if (!cells)
        return;
    memset(cells, 0, BORDER_CELL_PAGE_BYTES);
    if (!decoded_4bpp)
        return;
    for (cell = 0; cell < BORDER_CELL_COUNT; cell++) {
        for (row = 0; row < 8u; row++) {
            u8 row_bytes[4] = { 0, 0, 0, 0 };
            for (bit = 0; bit < 8u; bit++) {
                unsigned x = cell * 8u + bit;
                u8 packed = decoded_4bpp[row * 160u + (x / 2u)];
                u8 color = (u8)((x & 1u) ? (packed & 0x0Fu)
                                         : (packed >> 4));
                for (plane = 0; plane < 4u; plane++) {
                    if (color & (u8)(1u << plane))
                        row_bytes[plane] |= (u8)(0x80u >> bit);
                }
            }
            memcpy(cells + cell * BORDER_CELL_BYTES + row * 4u,
                   row_bytes, 4u);
        }
    }
}

void tile_pixels(const u8 *unpacked, int tile, u8 px[TILE_PX * TILE_PX])
{
    int y, x;
    for (y = 0; y < TILE_PX; y++) {
        for (x = 0; x < TILE_PX; x++) {
            u8 b = unpacked[(size_t)tile * 128u + (size_t)y * 8u +
                            (size_t)(x / 2)];
            px[y * TILE_PX + x] = (u8)((x & 1) ? (b & 0x0Fu) : (b >> 4));
        }
    }
}

bool blit_tile(u8 comp[COMP_SIZE], int x0, int y0,
               const u8 px[TILE_PX * TILE_PX])
{
    int y, xb, b;
    if ((x0 & 7) != 0 || x0 < 0 || x0 > COMP_W - TILE_PX ||
        y0 < 0 || y0 > COMP_H - TILE_PX)
        return false;
    for (y = 0; y < TILE_PX; y++) {
        u8 *row = &comp[(size_t)(y0 + y) * COMP_STRIDE + (size_t)(x0 / 8)];
        for (xb = 0; xb < TILE_ROW_BYTES; xb++) {
            u8 v = 0;
            for (b = 0; b < 8; b++) {
                if (px[y * TILE_PX + xb * 8 + b] & 1u)
                    v |= (u8)(0x80u >> b);
            }
            row[xb] = v;
        }
    }
    return true;
}
