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
