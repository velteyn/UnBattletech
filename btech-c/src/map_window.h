/* BattleTech CHI C recreation - 1DE9 map-window core.
 * Original: 207F:13D9 (one 8x8 block of tile-property bytes into the
 * 24x24 window), 207F:1314 (9-block rebuild around the cursor) and
 * 207F:1DF8 (map base word). Ported from the verified battle.c slice
 * (2026-12-18) and widened to a full 64K segment model for world rendering
 * (2026-12-19 audit, docs/engine/viewport.md).
 *
 * Segment model: the original addresses one 16-bit segment (1DE9).  The
 * world map's grid1 values 0x90..0x9F index the tile template at
 * 0xC1D + grid1*64, reaching offsets 0x301D..0x33DD, so a 0x3000-byte cap
 * is too small; MAP_WINDOW_SEG_BYTES is a full 64K.  All accesses use the
 * original 16-bit offset (wrapping at 0x10000) and are bounds-checked
 * against seg_len: reads past seg_len return 0 and writes past seg_len are
 * dropped (the original has no bounds check; this is the C-side guard).
 * A 16-bit store is written byte by byte, each byte guarded independently.
 *
 * Static anchors in the shipped EXE (fixture ids, corrected 2026-12-19):
 *   TABLE_1DE9_209D file 0x21B5D len 64  (8x8 block template)
 *   TABLE_1DE9_211D file 0x21BDD len 32  (block lookup table)
 *   TABLE_1DE9_213D file 0x21BFD len 32  (block lookup table)
 * Runtime-staged, NOT static anchors: the 8x8 block grids at 0x424/0x664
 * (zero in the EXE image) and the tile-template block at 0xC1D (overlaps
 * the runtime MTP buffer at 0x101D).
 *
 * Link note: the combat differential helper gates (tools/playtest) compile
 * battle.c + combat.c without this translation unit, so battle.c embeds the
 * implementation with internal linkage (MAP_WINDOW_EMBEDDED; see
 * map_window.c).  The normal build links the external definitions.
 */
#ifndef BTECH_MAP_WINDOW_H
#define BTECH_MAP_WINDOW_H

#include "types.h"
#include <stddef.h>

/* Full 16-bit segment (the original's address space). */
#define MAP_WINDOW_SEG_BYTES   0x10000u
/* 24x24 tile-property window at 1DE9:07AD (0x240 bytes). */
#define MAP_WINDOW_PROP_OFF    0x07ADu
#define MAP_WINDOW_PROP_BYTES  0x0240u
/* 1DF8 outputs: [09ED] base, [09EF] block column, [09F1] row offset. */
#define MAP_WINDOW_BASE_OFF    0x09EDu
#define MAP_WINDOW_COL_OFF     0x09EFu
#define MAP_WINDOW_ROW_OFF     0x09F1u

/* --- Block-grid derivation (207F:104E/0BFB/0D07/0D79/0DF8, 1886/11BB) ---
 * Verified from UNBTECH_207F.asm (2026-12-22).  The original keeps all of
 * this state inside the one 1DE9 render segment; this API takes that 64K
 * segment explicitly and never hides a global.
 *
 * Layout (1DE9-relative, runtime segment; Reko labels the same routine
 * 246C/207F pseudo-segments):
 *   0x0272..0x0278  scratch bytes (parity, grid1/grid2, half distances)
 *   0x0279..        LIFO subdivision list used by 0D07/0D79/0DF8
 *   0x02D3..0x0323  9x9 corner/interpolation staging (0x51 bytes, stride 9)
 *   0x0324..0x0563  shadow 3x3 block grid (0x424 is its centre)
 *   0x0564..0x07A3  primary 3x3 block grid (0x664 is its centre)
 *   0x07A4..0x07AC  9 block codes returned by 13D9
 *   0x07AD..0x09EC  24x24 tile-property window (13D9 output)
 *   0x09F9..0x09FA  dither index (word read, low byte incremented)
 *   0x09FB..0x0AFA  256-byte dither table (0800:50C8 fills it from RNG)
 *   0x0B0B..0x0E0A  static tile-type/region table (768 B; fixture
 *                   TABLE_1DE9_B0B_TILE_TYPES, EXE file 0x205CB)
 */
#define MAP_WINDOW_CORNER_OFF   0x02D3u
#define MAP_WINDOW_CORNER_LEN   0x0051u
#define MAP_WINDOW_SHADOW_OFF   0x0324u
#define MAP_WINDOW_CELLS_OFF    0x0564u
#define MAP_WINDOW_CELL_BYTES   0x0040u
#define MAP_WINDOW_CELL_COUNT   9u
#define MAP_WINDOW_CODES_OFF    0x07A4u
#define MAP_WINDOW_DITHER_IDX   0x09F9u
#define MAP_WINDOW_DITHER_OFF   0x09FBu
#define MAP_WINDOW_DITHER_BYTES 0x0100u
#define MAP_WINDOW_TILE_TYPES   0x0B0Bu
#define MAP_WINDOW_TILE_TYPES_BYTES 0x0300u
/* Primary/shadow centres (3x3 index 4). */
#define MAP_WINDOW_GRID1_OFF    0x0424u
#define MAP_WINDOW_GRID2_OFF    0x0664u
/* 0800:1C12 deep-water direction table (DS:0x4A0, file 0x3A650) and the
 * 3x3 block-code table 13D9 fills at 0x7A4..0x7AC. */
#define MAP_WINDOW_DIR_TABLE   0x04A0u
#define MAP_WINDOW_DIR_TABLE_LEN 16u
/* 207F:158C/163B/16E3/17C5 refresh queue: 3 x (cell index, table index). */
#define MAP_WINDOW_QUEUE_OFF    0x09F3u
#define MAP_WINDOW_QUEUE_COUNT  3

/* 1DF8 results (also mirrored into the segment by map_window_base_1df8):
 * xt = ((cursor_x>>1)&7)+2, yt = ((cursor_y>>1)&7)+2, row = yt*24,
 * base = xt + yt*24.  Only the low byte of each cursor word is used. */
typedef struct {
    u16 xt;   /* [09EF] */
    u16 yt;   /* block row (not stored directly) */
    u16 row;  /* [09F1] = yt*24 */
    u16 base; /* [09ED] = xt + yt*24 */
} MapWindowBase;

/* Skipped for the private copy embedded by battle.c (see above). */
#ifndef MAP_WINDOW_EMBEDDED

/* 207F:13D9 - render one 8x8 block of tile-property bytes at *di_io
 * (window stride 0x18), reading the block grids 0x424/0x664, the template
 * 0xC1D+grid1*64 and tables 0x211D/0x213D/0x209D.  al/bl are the block
 * coordinates (8-bit, 0xFF/8 edge cases handled as in the original).
 * Returns grid1 | grid2 (the caller stores it at 0x7A4..0x7AC).
 * NULL seg/zero length is a no-op returning 0. */
u8 map_window_13d9(u8 *seg, size_t seg_len, u16 *di_io, u8 al, u8 bl);

/* 207F:1314 - rebuild the whole 24x24 window (9x 13D9) around the cursor:
 * stores cursor/block words at 0x2CF..0x2D2/0x2CD..0x2CE and the 9 block
 * codes at 0x7A4..0x7AC. */
void map_window_rebuild_1314(u8 *seg, size_t seg_len, u16 cursor_x, u16 cursor_y);

MapWindowBase map_window_base_calc(u16 cursor_x, u16 cursor_y);

/* 207F:1DF8 - write [09F1]=yt*24, [09EF]=xt, [09ED]=xt+yt*24 in that
 * original order. */
void map_window_base_1df8(u8 *seg, size_t seg_len, u16 cursor_x, u16 cursor_y);

/* --- M2.1 block-grid derivation (all 16-bit offsets wrap in the 64K seg) --- */

/* Copy a 256-byte dither table into the segment at 0x9FB (the table the
 * original fills with 0800:50C8).  NULL is a no-op.  The index word at
 * 0x9F9 is left untouched (edge calls rewrite it; see map_window_104e). */
void map_window_stage_dither(u8 *seg, size_t seg_len, const u8 dither[256]);

/* 207F:104E corner window: bx = w_arg - 0x11 and the 16 corner bytes are
 * seg[(0xB0B + bx + r*0x10 + c) & 0xFFFF] (r,c = 0..3).  w_arg is
 * (A44B | A44D) >> 8 on the world path.  Fills out[16] row-major
 * (out[r*4+c]) when out is non-NULL. */
void map_window_104e_corners(u8 *seg, size_t seg_len, u16 w_arg, u8 out[16]);

/* 207F:0BFB on one cell: corners are read from the staging buffer at
 * 0x2D3 ([0], [8], [0x48], [0x50]), the 0x50-byte interior is cleared to
 * 0xFF, edges/interior are subdivided with the dither table at 0x9FB, and
 * 9 rows x 8 bytes are copied to cell_off with & 0xF0F0. */
void map_window_0bfb(u8 *seg, size_t seg_len, u16 cell_off);

/* 207F:104E whole derivation: 9 overlapping 4x4 corner windows from the
 * static table at 0xB0B, one 0x40 cell each at 0x564+0x40*k (k = r*3+c
 * row-major), then 207F:1886 to rebuild the 0x324 shadow 3x3. */
void map_window_104e(u8 *seg, size_t seg_len, u16 w_arg);

/* 207F:1886 - shadow grid: 11BB(src = 0x564+0x40*k, dst = 0x324+0x40*k)
 * for k = 0..8. */
void map_window_1886(u8 *seg, size_t seg_len);

/* 207F:11BB - one 8x8 cell: values >= 0x80 become value-0x80, otherwise
 * the byte becomes connection bits N=1, E=2, S=4, W=8 (bit set when the
 * neighbour byte at [si-8]/[si+1]/[si+8]/[si-1] is equal). */
void map_window_11bb(u8 *seg, size_t seg_len, u16 src_off, u16 dst_off);

/* 0800:2DA8 block ramp: rows*cols bytes 0x90,0x91,... written row-major
 * (row*8+col within the 8x8 cell) starting at dst_off (world arg6=4 ->
 * 0x664).  The original indexes DS:0x170[arg6]; the caller passes the
 * resolved destination offset explicitly.  Returns the next ramp value. */
u8 map_window_block_ramp(u8 *seg, size_t seg_len, u16 dst_off,
                         unsigned rows, unsigned cols);

/* --- M2.4 traversal support (verified from UNBTECH_207F.asm/0800.asm) --- */

/* Property-window byte 1DE9:[07AD + idx] with the original 16-bit offset
 * wrap.  Out-of-range reads return 0 (C guard; the original segment is
 * full). */
u8 map_window_prop(const u8 *seg, size_t seg_len, u16 idx);

/* One packed cursor word step (the unit of 207F:158C/163B/16E3/17C5):
 * low byte 0..0x7F is the position inside a page, the high byte of X is
 * the X page (0..0x0F) and the high nibble of Y is the Y page
 * (0x00..0xF0).  delta is +-1.  Returns 1 when the page changed (the
 * caller must shift/rebuild the block grids), 0 on a plain in-page step
 * and -1 when the border clamp leaves the word unchanged (X page 0 on a
 * decrement / 0x0F on an increment, Y page 0 / 0xF0). */
int map_window_cursor_word_step(u16 *word, int delta, int is_y);

/* One axis of 0800:218F (is_y=1 -> 207F:158C/163B, is_y=0 ->
 * 207F:16E3/17C5).  Updates the cursor word, mirrors the cursor words into
 * the segment, and on a page change shifts the 3x3 grid / rewrites 9F3
 * refresh queue.  Returns 1 on page change, 0 on an in-page step, -1 when
 * the border clamp leaves the word unchanged. */
int map_window_scroll_step(u8 *seg, size_t seg_len, u16 *cx, u16 *cy,
                           int is_y, int delta);

/* 0800:218F movement core: exact 207F scroll semantics for (dx,dy).
 * Y is stepped first (207F:158C/163B), then X (207F:16E3/17C5), exactly
 * like the original call order.  On a page change the 3x3 block grid is
 * shifted and the three new cells rebuilt from the static tile-type table
 * (18D8 + 0BFB + 1886) and the 0x9F3 refresh queue is written.  Returns a
 * bitmask: 1 = X page changed, 2 = Y page changed (0 = no page change).
 * Callers that must drain the 0800:218F queue between the Y and X stages
 * (exact world path) use map_window_scroll_step twice instead. */
int map_window_cursor_step(u8 *seg, size_t seg_len, u16 *cx, u16 *cy,
                           int dx, int dy);

#endif /* MAP_WINDOW_EMBEDDED */

#endif /* BTECH_MAP_WINDOW_H */
